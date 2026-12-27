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

#include "gui/app/export/export_file.h"

#include <errno.h>
#include <fcntl.h>
#include <glib/gstdio.h>
#include <gio/gio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef O_BINARY
#define O_BINARY 0
#endif
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif

#define HIDDEN ".export-"

/* ---- journal ---- */

// changes one line of it; the whole file is replaced at once
static void _note(const char *journal,
                  const char *hidden,
                  const gboolean there)
{
  if(!journal) return;
  char *uri = g_filename_to_uri(hidden, NULL, NULL);
  char *old = NULL;
  g_file_get_contents(journal, &old, NULL, NULL);
  char **lines = g_strsplit(old ? old : "", "\n", -1);
  g_free(old);
  GString *text = g_string_new(NULL);
  for(int i = 0; lines[i]; i++)
    if(lines[i][0] && g_strcmp0(lines[i], uri)) g_string_append_printf(text, "%s\n", lines[i]);
  if(there && uri) g_string_append_printf(text, "%s\n", uri);
  if(text->len) g_file_set_contents(journal, text->str, text->len, NULL);
  else g_unlink(journal);
  g_string_free(text, TRUE);
  g_strfreev(lines);
  g_free(uri);
}

static gboolean _is_ours(const char *path)
{
  char *name = g_path_get_basename(path);
  const gboolean ours = g_str_has_prefix(name, HIDDEN)
                        && strlen(name) == strlen(HIDDEN) + 16
                        && strspn(name + strlen(HIDDEN), "0123456789abcdef") == 16;
  g_free(name);
  return ours;
}

void dt_app_export_hidden_end(const char *hidden,
                              const char *journal)
{
  GStatBuf st;
  if(!_is_ours(hidden)) return;
  if(!g_lstat(hidden, &st) && S_ISDIR(st.st_mode))
  {
    GDir *dir = g_dir_open(hidden, 0, NULL);
    const char *name;
    while(dir && (name = g_dir_read_name(dir)))
    {
      char *path = g_build_filename(hidden, name, NULL);
      g_unlink(path);
      g_free(path);
    }
    if(dir) g_dir_close(dir);
    if(g_rmdir(hidden)) return;
  }
  _note(journal, hidden, FALSE);
}

void dt_app_export_clean(const char *journal)
{
  char *text = NULL;
  if(!g_file_get_contents(journal, &text, NULL, NULL)) return;
  char **lines = g_strsplit(text, "\n", -1);
  g_free(text);
  for(int i = 0; lines[i]; i++)
  {
    char *hidden = g_filename_from_uri(lines[i], NULL, NULL);
    char *folder = hidden ? g_path_get_dirname(hidden) : NULL;
    // a disk that is not there now may come back
    if(folder && g_file_test(folder, G_FILE_TEST_IS_DIR)) dt_app_export_hidden_end(hidden, journal);
    g_free(folder);
    g_free(hidden);
  }
  g_strfreev(lines);
}

char *dt_app_export_hidden_new(const char *folder,
                               const char *journal,
                               int *error)
{
  *error = 0;
  if(g_mkdir_with_parents(folder, 0777))
  {
    *error = errno;
    return NULL;
  }
  for(int i = 0; i < 100; i++)
  {
    char *name = g_strdup_printf(HIDDEN "%08x%08x", g_random_int(), g_random_int());
    char *hidden = g_build_filename(folder, name, NULL);
    g_free(name);
    _note(journal, hidden, TRUE);
    if(!g_mkdir(hidden, 0777)) return hidden;
    *error = errno;
    _note(journal, hidden, FALSE);
    g_free(hidden);
    if(*error != EEXIST) return NULL;
  }
  return NULL;
}

/* ---- names ---- */

// out of the memory of the system, and on the disk. errno, or 0
static int _sync(const char *path)
{
#ifdef _WIN32
  return 0;
#else
  const int fd = g_open(path, O_RDONLY | O_CLOEXEC, 0);
  if(fd < 0) return errno;
  int error = 0;
#ifdef F_FULLFSYNC
  // fsync() of a Mac leaves the bytes in the memory of the disk
  if(fcntl(fd, F_FULLFSYNC) && fsync(fd)) error = errno;
#else
  if(fsync(fd)) error = errno;
#endif
  close(fd);
  // a network disk may not know how: the file was read again from it
  return error == EINVAL || error == ENOTSUP ? 0 : error;
#endif
}

// errno, or 0. Neither way can replace a file, even one that comes just now
static int _take(const char *file,
                 const char *path)
{
#ifndef _WIN32
  if(!link(file, path)) return 0;
  // USB sticks have no links
  if(errno != EPERM && errno != ENOTSUP && errno != EOPNOTSUPP && errno != ENOSYS && errno != EMLINK)
    return errno;
#endif
  const int fd = g_open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_BINARY, 0666);
  if(fd < 0) return errno;
  close(fd);
  if(!g_rename(file, path)) return 0;
  const int error = errno;
  g_unlink(path);
  return error;
}

char *dt_app_export_publish(const char *const *files,
                            const char *folder,
                            const char *name,
                            const char *const *endings,
                            int *error)
{
  const guint n = g_strv_length((char **)files);
  *error = 0;
  for(guint i = 0; i < n && !*error; i++) *error = _sync(files[i]);
  char *photo = NULL;
  for(int number = 0; !photo && !*error; number++)
  {
    char *numbered = number ? g_strdup_printf("%s_%d", name, number) : g_strdup(name);
    char **paths = g_new0(char *, n + 1);
    guint taken = 0;
    int refused = 0;
    for(guint i = 0; i < n; i++)
    {
      char *file = g_strconcat(numbered, endings[i], NULL);
      paths[i] = g_build_filename(folder, file, NULL);
      g_free(file);
      GStatBuf st;
      // looked at first for all of them: without links a file that gave way
      // would have to come back
      if(!refused && !g_lstat(paths[i], &st)) refused = EEXIST;
    }
    while(taken < n && !refused)
    {
      refused = _take(files[taken], paths[taken]);
      if(!refused) taken++;
    }
    if(!refused) photo = g_strdup(paths[n - 1]);
    // back to its hidden place, for the next number
    while(refused && taken-- > 0)
      if(g_file_test(files[taken], G_FILE_TEST_EXISTS)) g_unlink(paths[taken]);
      else g_rename(paths[taken], files[taken]);
    if(refused && refused != EEXIST) *error = refused;
    g_strfreev(paths);
    g_free(numbered);
  }
  if(photo)
  {
    for(guint i = 0; i < n; i++) g_unlink(files[i]);
    // the names too must be on the disk
    (void)_sync(folder);
  }
  return photo;
}

uint64_t dt_app_export_space(const char *folder)
{
  char *path = g_strdup(folder);
  while(!g_file_test(path, G_FILE_TEST_IS_DIR))
  {
    char *up = g_path_get_dirname(path);
    const gboolean top = !strcmp(up, path);
    g_free(path);
    path = up;
    if(top) break;
  }
  GFile *file = g_file_new_for_path(path);
  GFileInfo *info = g_file_query_filesystem_info(file, G_FILE_ATTRIBUTE_FILESYSTEM_FREE, NULL, NULL);
  const uint64_t space = info && g_file_info_has_attribute(info, G_FILE_ATTRIBUTE_FILESYSTEM_FREE)
    ? g_file_info_get_attribute_uint64(info, G_FILE_ATTRIBUTE_FILESYSTEM_FREE) : G_MAXUINT64;
  g_clear_object(&info);
  g_object_unref(file);
  g_free(path);
  return space;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
