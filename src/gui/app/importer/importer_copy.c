/*
    This file is part of darktable,
    Copyright (C) 2026 darktable developers.

    darktable is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    darktable is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with darktable.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "gui/app/importer/importer_copy.h"

#include <errno.h>
#include <fcntl.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef O_NONBLOCK
#define O_NONBLOCK 0
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

#define BLOCK ((size_t)1 << 20)
#define MAX_NUMBER 100000

// one being written. fd is -1 when the photo is already in that folder
typedef struct _target_t
{
  int fd;
  char *temporary;
  char *reserved; // the name of the photo, while an empty file holds it
} _target_t;

/* ---- names ---- */

// IMG_0001.CR2 -> "IMG_0001", ".CR2"
static char *_split(const char *name,
                    const char **extension)
{
  const char *dot = strrchr(name, '.');
  if(!dot || dot == name) dot = name + strlen(name);
  *extension = dot;
  return g_strndup(name, dot - name);
}

static char *_numbered(const char *name,
                       const int number)
{
  if(!number) return g_strdup(name);
  const char *extension;
  char *stem = _split(name, &extension);
  char *numbered = g_strdup_printf("%s_%d%s", stem, number, extension);
  g_free(stem);
  return numbered;
}

// the disk of a Mac takes "É" and "é" for the same letter, however written
static char *_key(const char *name)
{
  char *normal = g_utf8_validate(name, -1, NULL)
    ? g_utf8_normalize(name, -1, G_NORMALIZE_NFC) : NULL;
  char *key = normal ? g_utf8_casefold(normal, -1) : g_strdup(name);
  g_free(normal);
  return key;
}

static void _remember(GHashTable *names,
                      const char *name)
{
  // the name, and each of its beginnings before a dot: IMG_0001.CR2.xmp
  // belongs to the stem IMG_0001 too
  char *key = _key(name);
  for(char *dot = strrchr(key, '.'); dot && dot != key; dot = strrchr(key, '.'))
  {
    g_hash_table_add(names, g_strdup(key));
    *dot = '\0';
  }
  g_hash_table_add(names, key);
}

static gboolean _is_known(GHashTable *names,
                          const char *name)
{
  char *key = _key(name);
  const gboolean known = g_hash_table_contains(names, key);
  g_free(key);
  return known;
}

static void _read_names(dt_app_copy_t *copy,
                        const int i)
{
  if(copy->names[i]) return;
  copy->names[i] = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
  GDir *dir = g_dir_open(copy->folders[i], 0, NULL);
  for(const char *name = dir ? g_dir_read_name(dir) : NULL; name; name = g_dir_read_name(dir))
    _remember(copy->names[i], name);
  if(dir) g_dir_close(dir);
}

static gboolean _stem_is_taken(dt_app_copy_t *copy,
                               const int i,
                               const char *name)
{
  const char *extension;
  char *stem = _split(name, &extension);
  const gboolean taken = _is_known(copy->names[i], stem);
  g_free(stem);
  return taken;
}

// the first number whose name another photo does not use. together: the photo
// before was the raw of this jpeg, that has that stem now
static int _free_number(dt_app_copy_t *copy,
                        const int i,
                        const char *name,
                        const int from,
                        const gboolean together)
{
  for(int number = from; number < MAX_NUMBER; number++)
  {
    char *numbered = _numbered(name, number);
    char *path = g_build_filename(copy->folders[i], numbered, NULL);
    GStatBuf st;
    // the settings of a photo that is gone would be read for the new one
    char *sidecar = g_strconcat(path, ".xmp", NULL);
    const gboolean taken = g_lstat(path, &st) == 0 || g_lstat(sidecar, &st) == 0
      || (!(together && number == from) && _stem_is_taken(copy, i, numbered));
    g_free(sidecar);
    g_free(path);
    g_free(numbered);
    if(!taken) return number;
  }
  return -1;
}

/* ---- reading ---- */

static ssize_t _read(const int fd,
                     void *buffer,
                     const size_t count)
{
  ssize_t n;
  do
    n = read(fd, buffer, count);
  while(n < 0 && errno == EINTR);
  return n;
}

static int _open_to_read(const char *path,
                         GStatBuf *st)
{
  // not blocking: a pipe would wait for ever, and only files are read
  const int fd = g_open(path, O_RDONLY | O_CLOEXEC | O_BINARY | O_NONBLOCK, 0);
  if(fd < 0) return -1;
  if(fstat(fd, st) || !S_ISREG(st->st_mode))
  {
    close(fd);
    errno = EINVAL;
    return -1;
  }
#ifdef F_NOCACHE
  // to read what is on the disk, not what the system remembers
  fcntl(fd, F_NOCACHE, 1);
#endif
  return fd;
}

typedef gboolean (*_block_t)(const void *block,
                             const size_t count,
                             gpointer data);

// NULL with errno 0: block() answered FALSE
static char *_checksum(const int fd,
                       void *buffer,
                       _block_t block,
                       gpointer data)
{
  GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA256);
  ssize_t n;
  while((n = _read(fd, buffer, BLOCK)) > 0)
  {
    g_checksum_update(sum, buffer, n);
    if(block && !block(buffer, n, data))
    {
      n = -1;
      errno = 0;
      break;
    }
  }
  const int error = errno;
  char *text = n < 0 ? NULL : g_strdup(g_checksum_get_string(sum));
  g_checksum_free(sum);
  errno = error;
  return text;
}

char *dt_app_copy_checksum(const char *path)
{
  GStatBuf st;
  const int fd = _open_to_read(path, &st);
  if(fd < 0) return NULL;
  void *buffer = g_malloc(BLOCK);
  char *sum = _checksum(fd, buffer, NULL, NULL);
  g_free(buffer);
  close(fd);
  return sum;
}

typedef struct _compare_t
{
  gboolean (*stop)(gpointer data);
  void (*progress)(const double fraction, gpointer data);
  gpointer data;
  uint64_t done, total;
} _compare_t;

static gboolean _compared(const void *block,
                          const size_t count,
                          gpointer data)
{
  _compare_t *c = data;
  if(c->stop && c->stop(c->data)) return FALSE;
  c->done += count;
  if(c->progress && c->total) c->progress(MIN(1.0, (double)c->done / c->total), c->data);
  return TRUE;
}

dt_app_copy_status_t dt_app_copy_compare(const char *source,
                                         char **others,
                                         gboolean (*stop)(gpointer data),
                                         void (*progress)(const double fraction, gpointer data),
                                         gpointer data)
{
  GStatBuf st, other;
  const int fd = _open_to_read(source, &st);
  if(fd < 0) return DT_APP_COPY_UNREADABLE;
  _compare_t compare = { stop, progress, data, 0, 2 * (uint64_t)st.st_size };
  void *buffer = g_malloc(BLOCK);
  char *sum = _checksum(fd, buffer, _compared, &compare);
  dt_app_copy_status_t status = sum ? DT_APP_COPY_DIFFERENT
    : errno ? DT_APP_COPY_UNREADABLE : DT_APP_COPY_STOPPED;
  close(fd);
  for(int i = 0; status == DT_APP_COPY_DIFFERENT && others && others[i]; i++)
  {
    const int there = _open_to_read(others[i], &other);
    if(there < 0) continue;
    // the source under another name is not a copy of it
    const gboolean itself = other.st_dev == st.st_dev && other.st_ino == st.st_ino;
    // nor a link to anything on the same disk
    GStatBuf name;
    const gboolean link = other.st_dev == st.st_dev && !g_lstat(others[i], &name)
                          && !S_ISREG(name.st_mode);
    if(other.st_size == st.st_size && !itself && !link)
    {
      char *same = _checksum(there, buffer, _compared, &compare);
      if(same && !strcmp(same, sum)) status = DT_APP_COPY_DONE;
      else if(!same && !errno) status = DT_APP_COPY_STOPPED;
      g_free(same);
    }
    close(there);
  }
  g_free(sum);
  g_free(buffer);
  return status;
}

/* ---- leftovers ---- */

// what a run that was killed left: files under their hidden name, and an empty
// one under the name of a photo if it was just taking it. Only what the journal
// says was made here is ever erased; a hidden name holds a random number, so
// that nobody else can have made that file since

#define RESERVED "vide "

// a line of the journal. NULL if it is not one. To free.
static char *_path_of_line(const char *line,
                           gboolean *reserved)
{
  *reserved = g_str_has_prefix(line, RESERVED);
  char *path = g_filename_from_uri(line + (*reserved ? strlen(RESERVED) : 0), NULL, NULL);
  char *name = path ? g_path_get_basename(path) : NULL;
  if(name && !*reserved && !(name[0] == '.' && g_str_has_suffix(name, ".import")))
    g_clear_pointer(&path, g_free);
  g_free(name);
  return path;
}

static void _read_journal(dt_app_copy_t *copy)
{
  if(copy->left) return;
  copy->left = g_ptr_array_new_with_free_func(g_free);
  char *text = NULL;
  if(!copy->journal || !g_file_get_contents(copy->journal, &text, NULL, NULL)) return;
  char **lines = g_strsplit(text, "\n", -1);
  for(int i = 0; lines[i]; i++)
  {
    gboolean reserved;
    char *path = _path_of_line(lines[i], &reserved);
    if(path) g_ptr_array_add(copy->left, g_strdup(lines[i]));
    g_free(path);
  }
  g_strfreev(lines);
  g_free(text);
}

static void _add_line(GString *text,
                      const char *before,
                      const char *path)
{
  char *line = path ? g_filename_to_uri(path, NULL, NULL) : NULL;
  if(line) g_string_append_printf(text, "%s%s\n", before, line);
  g_free(line);
}

static void _write_journal(dt_app_copy_t *copy,
                           const _target_t *targets)
{
  if(!copy->journal) return;
  _read_journal(copy);
  GString *text = g_string_new(NULL);
  for(guint i = 0; i < copy->left->len; i++)
    g_string_append_printf(text, "%s\n", (const char *)g_ptr_array_index(copy->left, i));
  for(int i = 0; targets && i < copy->n_folders; i++)
  {
    _add_line(text, "", targets[i].temporary);
    _add_line(text, RESERVED, targets[i].reserved);
  }
  if(text->len) g_file_set_contents(copy->journal, text->str, text->len, NULL);
  else g_unlink(copy->journal);
  g_string_free(text, TRUE);
}

void dt_app_copy_clean(dt_app_copy_t *copy)
{
  if(!copy->journal) return;
  _read_journal(copy);
  for(int k = copy->left->len - 1; k >= 0; k--)
  {
    gboolean reserved;
    char *path = _path_of_line(g_ptr_array_index(copy->left, k), &reserved);
    char *folder = g_path_get_dirname(path);
    GStatBuf st;
    // a disk that is not there now may come back
    const gboolean there = g_file_test(folder, G_FILE_TEST_IS_DIR);
    const gboolean ours = !g_lstat(path, &st) && S_ISREG(st.st_mode) && !(reserved && st.st_size);
    if(there && !(ours && g_unlink(path))) g_ptr_array_remove_index(copy->left, k);
    g_free(folder);
    g_free(path);
  }
  _write_journal(copy, NULL);
}

/* ---- one photo ---- */

typedef struct _work_t
{
  dt_app_copy_t *copy;
  _target_t targets[DT_APP_COPY_FOLDERS];
  uint64_t done, total; // bytes read, for the progress
  gboolean writing;
  dt_app_copy_status_t status;
} _work_t;

static void _fail(_work_t *work,
                  const dt_app_copy_status_t status,
                  const char *path,
                  const int error)
{
  work->status = status;
  g_free(work->copy->detail);
  work->copy->detail = error ? g_strdup_printf("%s : %s", path, g_strerror(error)) : g_strdup(path);
}

static gboolean _is_full(const int error)
{
#ifdef EDQUOT
  if(error == EDQUOT) return TRUE;
#endif
  return error == ENOSPC;
}

static void _write_failed(_work_t *work,
                          const int i,
                          const int error)
{
  work->copy->failed_folder = i;
  _fail(work, _is_full(error) ? DT_APP_COPY_FULL : DT_APP_COPY_NOT_WRITTEN,
        work->copy->folders[i], error);
}

static gboolean _write_all(_work_t *work,
                           const int i,
                           const void *block,
                           size_t count)
{
  ssize_t (*put)(int, const void *, size_t) = work->copy->write ? work->copy->write : write;
  const char *p = block;
  while(count)
  {
    const ssize_t n = put(work->targets[i].fd, p, count);
    if(n < 0 && errno == EINTR) continue;
    if(n <= 0)
    {
      _write_failed(work, i, n < 0 ? errno : EIO);
      return FALSE;
    }
    p += n;
    count -= n;
  }
  return TRUE;
}

static gboolean _block(const void *block,
                       const size_t count,
                       gpointer data)
{
  _work_t *work = data;
  dt_app_copy_t *copy = work->copy;
  if(copy->stop && copy->stop(copy->data))
  {
    work->status = DT_APP_COPY_STOPPED;
    return FALSE;
  }
  if(work->writing)
    for(int i = 0; i < copy->n_folders; i++)
      if(work->targets[i].fd >= 0 && !_write_all(work, i, block, count)) return FALSE;
  work->done += count;
  // a file that grows is refused later
  if(copy->progress && work->total)
    copy->progress(MIN(1.0, (double)work->done / work->total), copy->data);
  return TRUE;
}

static gboolean _card_is_gone(const char *root)
{
  GDir *dir = root ? g_dir_open(root, 0, NULL) : NULL;
  const gboolean gone = root && (!dir || !g_dir_read_name(dir));
  if(dir) g_dir_close(dir);
  return gone;
}

static void _read_failed(_work_t *work,
                         const char *source,
                         const int error)
{
  _fail(work, _card_is_gone(work->copy->root) ? DT_APP_COPY_SOURCE_GONE : DT_APP_COPY_UNREADABLE,
        source, error);
}

// the bytes that are too many for the disk of each folder: the most of them.
// Two folders of one disk share its room
static uint64_t _missing(const dt_app_copy_t *copy)
{
  uint64_t missing = 0;
  for(int i = 0; i < copy->n_folders; i++)
  {
    GStatBuf st, other;
    if(g_stat(copy->folders[i], &st)) continue;
    uint64_t need = copy->need[i];
    for(int j = 0; j < copy->n_folders; j++)
      if(j != i && !g_stat(copy->folders[j], &other) && other.st_dev == st.st_dev)
        need += copy->need[j];
    GFile *folder = g_file_new_for_path(copy->folders[i]);
    GFileInfo *info = g_file_query_filesystem_info(folder, G_FILE_ATTRIBUTE_FILESYSTEM_FREE,
                                                   NULL, NULL);
    if(info && g_file_info_has_attribute(info, G_FILE_ATTRIBUTE_FILESYSTEM_FREE))
    {
      const uint64_t room =
        g_file_info_get_attribute_uint64(info, G_FILE_ATTRIBUTE_FILESYSTEM_FREE);
      if(need > room) missing = MAX(missing, need - room);
    }
    if(info) g_object_unref(info);
    g_object_unref(folder);
  }
  return missing;
}

// the same photo in that folder, under its name or the numbered ones that
// follow. *checksum is computed once, when a size agrees
static gboolean _find_same(_work_t *work,
                           const int i,
                           const char *source,
                           const char *name,
                           const int fd,
                           const GStatBuf *st,
                           void *buffer)
{
  dt_app_copy_t *copy = work->copy;
  for(int number = 0; number < MAX_NUMBER; number++)
  {
    char *numbered = _numbered(name, number);
    char *path = g_build_filename(copy->folders[i], numbered, NULL);
    const gboolean used = _stem_is_taken(copy, i, numbered);
    g_free(numbered);
    GStatBuf other;
    gboolean same = FALSE;
    // a link may lead to the photo of the card itself
    if(used && !g_lstat(path, &other) && S_ISREG(other.st_mode) && other.st_size == st->st_size)
    {
      if(!copy->checksum)
      {
        copy->checksum = _checksum(fd, buffer, NULL, NULL);
        if(!copy->checksum || lseek(fd, 0, SEEK_SET))
        {
          _read_failed(work, source, errno);
          g_free(path);
          return FALSE;
        }
      }
      char *sum = dt_app_copy_checksum(path);
      same = !g_strcmp0(sum, copy->checksum);
      g_free(sum);
    }
    if(same)
    {
      copy->paths[i] = path;
      copy->found[i] = TRUE;
      copy->number[i] = number;
      return TRUE;
    }
    g_free(path);
    if(!used) return FALSE;
  }
  return FALSE;
}

static gboolean _open_target(_work_t *work,
                             const int i,
                             const char *name)
{
  _target_t *t = &work->targets[i];
  for(int n = 0; n < 100; n++)
  {
    // the number would make a long name too long for the disk
    char *hidden = g_strdup_printf(".%s.%08x%08x.import", strlen(name) > 200 ? "" : name,
                                   g_random_int(), g_random_int());
    t->temporary = g_build_filename(work->copy->folders[i], hidden, NULL);
    g_free(hidden);
    _write_journal(work->copy, work->targets);
    t->fd = g_open(t->temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_BINARY, 0666);
    if(t->fd >= 0) return TRUE;
    const int error = errno;
    g_clear_pointer(&t->temporary, g_free);
    if(error != EEXIST)
    {
      _write_failed(work, i, error);
      return FALSE;
    }
  }
  return FALSE;
}

// on the disk, out of the memory of the system, and closed
static gboolean _finish_target(_work_t *work,
                               const int i,
                               const GStatBuf *st)
{
  _target_t *t = &work->targets[i];
#ifndef _WIN32
#ifdef __APPLE__
  const struct timespec times[2] = { st->st_atimespec, st->st_mtimespec };
#else
  const struct timespec times[2] = { st->st_atim, st->st_mtim };
#endif
  // some disks have no dates: not a reason to refuse the copy
  (void)futimens(t->fd, times);
#endif
  int error = 0;
#ifdef F_FULLFSYNC
  // fsync() of a Mac leaves the bytes in the memory of the disk
  if(fcntl(t->fd, F_FULLFSYNC) && fsync(t->fd)) error = errno;
#else
  if(g_fsync(t->fd)) error = errno;
#endif
#ifdef POSIX_FADV_DONTNEED
  posix_fadvise(t->fd, 0, 0, POSIX_FADV_DONTNEED);
#endif
  if(close(t->fd) && !error) error = errno;
  t->fd = -1;
  if(error) _write_failed(work, i, error);
  return !error;
}

static gboolean _verify(_work_t *work,
                        const int i,
                        const GStatBuf *st,
                        void *buffer)
{
  const char *path = work->targets[i].temporary;
  GStatBuf written;
  const int fd = _open_to_read(path, &written);
  if(fd < 0)
  {
    _write_failed(work, i, errno);
    return FALSE;
  }
  char *sum = _checksum(fd, buffer, _block, work);
  const int error = errno;
  close(fd);
  const gboolean same = sum && written.st_size == st->st_size
                        && !strcmp(sum, work->copy->checksum);
  if(!sum && error)
    _write_failed(work, i, error);
  else if(sum && !same)
  {
    work->copy->failed_folder = i;
    _fail(work, DT_APP_COPY_DIFFERENT, work->copy->folders[i], 0);
  }
  g_free(sum);
  return same;
}

// gives the verified file its name. The name is first taken with an empty
// file that nobody else can have made: renaming alone would replace a file
// that came there in the meantime
static gboolean _place(_work_t *work,
                       const int i,
                       const char *name,
                       const gboolean together)
{
  dt_app_copy_t *copy = work->copy;
  _target_t *t = &work->targets[i];
  int number = together ? copy->number[i] : 0;
  gboolean close_to = together;
  while((number = _free_number(copy, i, name, number, close_to)) >= 0)
  {
    char *numbered = _numbered(name, number);
    char *path = g_build_filename(copy->folders[i], numbered, NULL);
    t->reserved = g_strdup(path);
    _write_journal(copy, work->targets);
    const int fd = g_open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_BINARY, 0666);
    const int refused = fd < 0 ? errno : 0;
    if(refused)
    {
      // it is the file of somebody else
      g_clear_pointer(&t->reserved, g_free);
      _write_journal(copy, work->targets);
    }
    if(refused == EEXIST)
    {
      g_free(numbered);
      g_free(path);
      number++;
      close_to = FALSE;
      continue;
    }
    int error = refused;
    if(fd >= 0)
    {
      close(fd);
      if(g_rename(t->temporary, path))
      {
        error = errno;
        GStatBuf empty;
        if(!g_lstat(path, &empty) && empty.st_size == 0) g_unlink(path);
      }
      g_clear_pointer(&t->reserved, g_free);
    }
    if(error)
      _write_failed(work, i, error);
    else
    {
      g_clear_pointer(&t->temporary, g_free);
      _remember(copy->names[i], numbered);
      copy->paths[i] = path;
      copy->number[i] = number;
      path = NULL;
#ifndef _WIN32
      // the name too must be on the disk
      const int folder = g_open(copy->folders[i], O_RDONLY | O_CLOEXEC, 0);
      if(folder >= 0)
      {
        (void)fsync(folder);
        close(folder);
      }
#endif
    }
    g_free(numbered);
    g_free(path);
    return !error;
  }
  _write_failed(work, i, EEXIST);
  return FALSE;
}

static void _copy(_work_t *work,
                  const char *source,
                  const char *name,
                  const gboolean together,
                  void *buffer)
{
  dt_app_copy_t *copy = work->copy;
  GStatBuf st;
  const int fd = _open_to_read(source, &st);
  if(fd < 0)
  {
    _read_failed(work, source, errno);
    return;
  }

  int n = 0;
  for(int i = 0; i < copy->n_folders && work->status == DT_APP_COPY_DONE; i++)
  {
    _read_names(copy, i);
    if(!g_file_test(copy->folders[i], G_FILE_TEST_IS_DIR))
      _write_failed(work, i, ENOENT);
    else if(!_find_same(work, i, source, name, fd, &st, buffer))
      n++;
  }
  if(work->status == DT_APP_COPY_DONE && n)
  {
    copy->missing = _missing(copy);
    if(copy->missing) _fail(work, DT_APP_COPY_FULL, copy->folders[0], ENOSPC);
  }
  for(int i = 0; i < copy->n_folders && work->status == DT_APP_COPY_DONE; i++)
    if(!copy->paths[i]) _open_target(work, i, name);

  if(work->status == DT_APP_COPY_DONE && n)
  {
    work->total = (uint64_t)st.st_size * (1 + n);
    work->writing = TRUE;
    char *sum = _checksum(fd, buffer, _block, work);
    work->writing = FALSE;
    GStatBuf after;
    if(!sum)
    {
      if(work->status == DT_APP_COPY_DONE) _read_failed(work, source, errno);
    }
    else if(work->done != (uint64_t)st.st_size || fstat(fd, &after)
            || after.st_size != st.st_size || after.st_mtime != st.st_mtime
            || (copy->checksum && strcmp(copy->checksum, sum)))
      _read_failed(work, source, EIO);
    g_free(copy->checksum);
    copy->checksum = sum;
  }
  close(fd);

  for(int i = 0; i < copy->n_folders && work->status == DT_APP_COPY_DONE; i++)
    if(work->targets[i].fd >= 0) _finish_target(work, i, &st);
  // both are verified before the first one gets its name
  for(int i = 0; i < copy->n_folders && work->status == DT_APP_COPY_DONE; i++)
    if(work->targets[i].temporary) _verify(work, i, &st, buffer);
  for(int i = 0; i < copy->n_folders && work->status == DT_APP_COPY_DONE; i++)
    if(work->targets[i].temporary) _place(work, i, name, together);
}

static void _forget_answer(dt_app_copy_t *copy)
{
  for(int i = 0; i < DT_APP_COPY_FOLDERS; i++)
  {
    g_clear_pointer(&copy->paths[i], g_free);
    copy->found[i] = FALSE;
  }
  g_clear_pointer(&copy->checksum, g_free);
  g_clear_pointer(&copy->detail, g_free);
  copy->missing = 0;
  copy->failed_folder = -1;
}

dt_app_copy_status_t dt_app_copy_photo(dt_app_copy_t *copy,
                                       const char *source)
{
  _forget_answer(copy);
  _work_t work = { .copy = copy };
  for(int i = 0; i < DT_APP_COPY_FOLDERS; i++) work.targets[i].fd = -1;

  char *folder = g_path_get_dirname(source), *name = g_path_get_basename(source);
  const char *extension;
  char *stem = _split(name, &extension);
  char *whole = g_build_filename(folder, stem, NULL);
  const gboolean together = !g_strcmp0(whole, copy->stem);
  g_free(copy->stem);
  copy->stem = whole;

  void *buffer = g_malloc(BLOCK);
  _copy(&work, source, name, together, buffer);
  g_free(buffer);

  // only files made here, that never had the name of a photo
  for(int i = 0; i < copy->n_folders; i++)
  {
    if(work.targets[i].fd >= 0) close(work.targets[i].fd);
    if(work.targets[i].temporary) g_unlink(work.targets[i].temporary);
    g_free(work.targets[i].temporary);
  }
  // once the half of the photo is away
  if(work.status == DT_APP_COPY_FULL && !copy->missing)
    copy->missing = MAX(_missing(copy), 1);
  // the next one of the same stem must not follow a photo that is not there
  if(work.status != DT_APP_COPY_DONE) g_clear_pointer(&copy->stem, g_free);

  g_free(stem);
  g_free(name);
  g_free(folder);
  return work.status;
}

gboolean dt_app_copy_is_gone(const char *root)
{
  return _card_is_gone(root);
}

void dt_app_copy_clear(dt_app_copy_t *copy)
{
  _forget_answer(copy);
  if(copy->left)
  {
    // nothing is being written any more
    _write_journal(copy, NULL);
    g_ptr_array_free(copy->left, TRUE);
    copy->left = NULL;
  }
  g_clear_pointer(&copy->stem, g_free);
  for(int i = 0; i < DT_APP_COPY_FOLDERS; i++)
    g_clear_pointer(&copy->names[i], g_hash_table_destroy);
}

/* ---- before ---- */

uint64_t dt_app_copy_bytes(const char *source,
                           const char *folder)
{
  GStatBuf st, there;
  if(g_stat(source, &st)) return 0;
  char *name = g_path_get_basename(source);
  char *path = g_build_filename(folder, name, NULL);
  const gboolean same = !g_lstat(path, &there) && S_ISREG(there.st_mode)
                        && there.st_size == st.st_size;
  g_free(path);
  g_free(name);
  return same ? 0 : st.st_size;
}

gboolean dt_app_copy_is_inside(const char *path,
                               const char *folder)
{
  GStatBuf top, st;
  if(g_stat(folder, &top)) return FALSE;
  char *at = g_strdup(path);
#ifndef _WIN32
  // what exists of the path, without its links
  char *real = realpath(at, NULL);
  while(!real && strcmp(at, "/") && strcmp(at, "."))
  {
    char *parent = g_path_get_dirname(at);
    g_free(at);
    at = parent;
    real = realpath(at, NULL);
  }
  if(real)
  {
    g_free(at);
    at = g_strdup(real);
    free(real);
  }
#endif
  gboolean inside = FALSE, end = FALSE;
  while(!inside && !end)
  {
    inside = !g_stat(at, &st) && st.st_dev == top.st_dev && st.st_ino == top.st_ino;
    char *parent = g_path_get_dirname(at);
    end = !strcmp(parent, at);
    g_free(at);
    at = parent;
  }
  g_free(at);
  return inside;
}

char *dt_app_copy_size_text(const uint64_t bytes)
{
  const uint64_t mega = 1000 * 1000, giga = 1000 * mega;
  if(bytes < giga - mega)
    return g_strdup_printf("%d Mo", (int)MAX((bytes + mega - 1) / mega, 1));
  const uint64_t tenths = (bytes + giga / 10 - 1) / (giga / 10);
  const int whole = tenths / 10, rest = tenths % 10;
  if(whole >= 1000) return g_strdup_printf("%d %03d Go", whole / 1000, whole % 1000);
  return rest ? g_strdup_printf("%d,%d Go", whole, rest) : g_strdup_printf("%d Go", whole);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
