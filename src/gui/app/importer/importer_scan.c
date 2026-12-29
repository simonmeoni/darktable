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

#include "gui/app/importer/importer_scan.h"
#include "common/database.h"
#include "common/datetime.h"
#include "common/debug.h"
#include "common/exif.h"
#include "common/image.h"
#include "control/conf.h"
#include "gui/app/importer/importer_disk.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ---- cards ---- */

void dt_app_card_free(gpointer data)
{
  dt_app_card_t *card = data;
  g_free(card->name);
  g_free(card->path);
  g_free(card);
}

// the folders the system puts the disks in
static GList *_disk_folders(void)
{
  GList *folders = NULL;
  char *test = dt_conf_get_string("app/import_disks"); // for the tests
  if(test[0]) folders = g_list_append(folders, g_strdup(test));
  g_free(test);
#ifdef __APPLE__
  folders = g_list_append(folders, g_strdup("/Volumes"));
#else
  folders = g_list_append(folders, g_build_filename("/media", g_get_user_name(), NULL));
  folders = g_list_append(folders, g_build_filename("/run/media", g_get_user_name(), NULL));
#endif
  return folders;
}

static gboolean _has_photos_folder(const char *path)
{
  char *dcim = g_build_filename(path, "DCIM", NULL);
  const gboolean has = g_file_test(dcim, G_FILE_TEST_IS_DIR);
  g_free(dcim);
  return has;
}

static GList *_add_card(GList *cards,
                        const char *path)
{
  for(const GList *l = cards; l; l = g_list_next(l))
    if(!strcmp(((dt_app_card_t *)l->data)->path, path)) return cards;
  if(!_has_photos_folder(path)) return cards;
  dt_app_card_t *card = g_new0(dt_app_card_t, 1);
  card->path = g_strdup(path);
  card->name = g_path_get_basename(path);
  return g_list_append(cards, card);
}

GList *dt_app_import_cards(void)
{
  GList *cards = NULL, *folders = _disk_folders();
  for(const GList *l = folders; l; l = g_list_next(l))
  {
    GDir *dir = g_dir_open(l->data, 0, NULL);
    for(const char *name = dir ? g_dir_read_name(dir) : NULL; name; name = g_dir_read_name(dir))
    {
      char *path = g_build_filename(l->data, name, NULL);
      cards = _add_card(cards, path);
      g_free(path);
    }
    if(dir) g_dir_close(dir);
  }
  g_list_free_full(folders, g_free);
  return cards;
}

typedef struct _disk_t
{
  char *path;
  gboolean leaves; // it can be taken out
  dt_app_media_t media;
} _disk_t;

static GMutex _disks_mutex;
static GPtrArray *_disks = NULL; // _disk_t

static void _disk_free(gpointer data)
{
  _disk_t *disk = data;
  g_free(disk->path);
  g_free(disk);
}

void dt_app_import_look_at_disks(void)
{
  GPtrArray *disks = g_ptr_array_new_with_free_func(_disk_free);
  GVolumeMonitor *monitor = g_volume_monitor_get();
  GList *mounts = g_volume_monitor_get_mounts(monitor);
  for(const GList *l = mounts; l; l = g_list_next(l))
  {
    GDrive *drive = g_mount_get_drive(l->data);
    GFile *root = g_mount_get_root(l->data);
    char *path = g_file_get_path(root);
    if(path)
    {
      _disk_t *disk = g_new0(_disk_t, 1);
      disk->path = path;
      const gboolean media = drive && g_drive_is_media_removable(drive);
      disk->media = !drive ? DT_APP_MEDIA_UNKNOWN
        : media ? DT_APP_MEDIA_REMOVABLE : DT_APP_MEDIA_FIXED;
      disk->leaves = media || g_mount_can_eject(l->data)
                     || (drive && (g_drive_can_eject(drive) || g_drive_is_removable(drive)));
      g_ptr_array_add(disks, disk);
    }
    g_object_unref(root);
    if(drive) g_object_unref(drive);
  }
  g_list_free_full(mounts, g_object_unref);
  g_object_unref(monitor);
  g_mutex_lock(&_disks_mutex);
  if(_disks) g_ptr_array_free(_disks, TRUE);
  _disks = disks;
  g_mutex_unlock(&_disks_mutex);
}

// without its links. A folder that is still to be made is where its parent is
static char *_real(const char *path)
{
  char *at = g_strdup(path);
#ifndef _WIN32
  char *real;
  while(!(real = realpath(at, NULL)))
  {
    char *parent = g_path_get_dirname(at);
    const gboolean top = !strcmp(parent, at);
    g_free(at);
    at = parent;
    if(top) return at;
  }
  g_free(at);
  at = g_strdup(real);
  free(real);
#endif
  return at;
}

static gboolean _is_under(const char *path,
                          const char *folder)
{
  const size_t n = strlen(folder);
  return !strncmp(path, folder, n) && (!path[n] || path[n] == '/' || (n && folder[n - 1] == '/'));
}

// "/Volumes/CANON_EOS" for all that is on it, NULL elsewhere. real: _real()
static char *_disk_of(const char *real)
{
  char *disk = NULL;
  GList *folders = _disk_folders();
  for(const GList *l = folders; l && !disk; l = g_list_next(l))
  {
    char *folder = _real(l->data);
    const size_t n = strlen(folder);
    // it is its parent that _real() gave when there is no such folder
    if(g_file_test(l->data, G_FILE_TEST_IS_DIR) && _is_under(real, folder) && real[n] == '/')
      disk = g_strndup(real, n + 1 + strcspn(real + n + 1, "/"));
    g_free(folder);
  }
  g_list_free_full(folders, g_free);
  return disk;
}

static gboolean _is_with_home(const char *real)
{
  GStatBuf home, st;
  return g_stat(real, &st) || g_stat(g_get_home_dir(), &home) || home.st_dev == st.st_dev;
}

static gboolean _is_read_only(const char *real)
{
  GFile *file = g_file_new_for_path(real);
  GFileInfo *info = g_file_query_filesystem_info(file, G_FILE_ATTRIBUTE_FILESYSTEM_READONLY,
                                                 NULL, NULL);
  const gboolean only =
    info && g_file_info_get_attribute_boolean(info, G_FILE_ATTRIBUTE_FILESYSTEM_READONLY);
  if(info) g_object_unref(info);
  g_object_unref(file);
  return only;
}

// the top folder of the disk that real is on
static char *_top_of(const char *real)
{
  char *top = _disk_of(real);
  if(top) return top;
  top = g_strdup(real);
  GStatBuf st, above;
  while(!g_stat(top, &st))
  {
    char *parent = g_path_get_dirname(top);
    const gboolean same = strcmp(parent, top) && !g_stat(parent, &above)
                          && above.st_dev == st.st_dev;
    if(!same)
    {
      g_free(parent);
      break;
    }
    g_free(top);
    top = parent;
  }
  return top;
}

// can its media be taken out? One "yes" is enough: some readers say nothing to
// the kernel, others nothing to the desktop
static dt_app_media_t _media(const char *top)
{
  dt_app_media_t media = DT_APP_MEDIA_UNKNOWN;
  char *test = dt_conf_get_string("app/import_media"); // for the tests
  if(test[0])
  {
    char *name = g_path_get_basename(top), *block = g_build_filename(test, name, NULL);
    if(g_file_test(block, G_FILE_TEST_IS_DIR)) media = dt_app_disk_media_of_block(block);
    g_free(block);
    g_free(name);
    g_free(test);
    return media;
  }
  g_free(test);
  media = dt_app_disk_media(top);
  g_mutex_lock(&_disks_mutex);
  for(guint i = 0; _disks && i < _disks->len; i++)
  {
    const _disk_t *disk = g_ptr_array_index(_disks, i);
    if(!strcmp(disk->path, top)) media = MAX(media, disk->media);
  }
  g_mutex_unlock(&_disks_mutex);
  return media;
}

// one of a camera in real or above it, up to top
static gboolean _is_in_card(const char *real,
                            const char *top)
{
  char *at = g_strdup(real);
  gboolean card = _has_photos_folder(at);
  while(!card && strcmp(at, top) && strcmp(at, "/"))
  {
    char *parent = g_path_get_dirname(at);
    g_free(at);
    at = parent;
    card = _has_photos_folder(at);
  }
  g_free(at);
  return card;
}

dt_app_disk_t dt_app_import_disk(const char *path)
{
  char *real = _real(path), *disk = _disk_of(real);
  dt_app_disk_t kind = DT_APP_DISK_ORDINARY;
  if(disk || !_is_with_home(real))
  {
    char *top = _top_of(real);
    const dt_app_media_t media = _media(top);
    if(media == DT_APP_MEDIA_REMOVABLE || _is_read_only(real)
       // the copy of a card in a folder of an SSD is an ordinary folder
       || (media == DT_APP_MEDIA_FIXED ? _has_photos_folder(top) : _is_in_card(real, top)))
      kind = DT_APP_DISK_CARD;
    else if(disk && media == DT_APP_MEDIA_UNKNOWN)
      kind = DT_APP_DISK_UNKNOWN;
    g_free(top);
  }
  g_free(disk);
  g_free(real);
  return kind;
}

char *dt_app_import_card_names(void)
{
  GList *folders = _disk_folders(), *names = NULL;
  for(const GList *l = folders; l; l = g_list_next(l))
  {
    GDir *dir = g_dir_open(l->data, 0, NULL);
    for(const char *name = dir ? g_dir_read_name(dir) : NULL; name; name = g_dir_read_name(dir))
    {
      char *path = g_build_filename(l->data, name, NULL);
      if(dt_app_import_disk(path) == DT_APP_DISK_CARD)
        names = g_list_insert_sorted(names, path, (GCompareFunc)strcmp);
      else
        g_free(path);
    }
    if(dir) g_dir_close(dir);
  }
  g_list_free_full(folders, g_free);
  GString *text = g_string_new(NULL);
  for(const GList *l = names; l; l = g_list_next(l))
    g_string_append_printf(text, "%s\n", (const char *)l->data);
  g_list_free_full(names, g_free);
  return g_string_free(text, FALSE);
}

char *dt_app_import_top(const char *path)
{
  char *real = _real(path), *top = _top_of(real);
  g_free(real);
  return top;
}

gboolean dt_app_import_is_in(const char *path,
                             const char *folder)
{
  char *a = _real(path), *b = _real(folder);
  const gboolean in = _is_under(a, b);
  g_free(b);
  g_free(a);
  return in;
}

gboolean dt_app_import_takes_backup(const char *path)
{
  if(dt_app_import_disk(path) != DT_APP_DISK_CARD) return TRUE;
  char *real = _real(path), *top = _top_of(real);
  const gboolean takes = !_is_read_only(real) && !_is_in_card(real, top);
  g_free(top);
  g_free(real);
  return takes;
}

gboolean dt_app_import_is_removable(const char *path)
{
  char *real = _real(path), *disk = _disk_of(real);
  gboolean removable = disk != NULL;
  if(!removable && !_is_with_home(real))
  {
    removable = dt_app_import_disk(real) == DT_APP_DISK_CARD;
    g_mutex_lock(&_disks_mutex);
    for(guint i = 0; _disks && i < _disks->len && !removable; i++)
    {
      const _disk_t *known = g_ptr_array_index(_disks, i);
      removable = known->leaves && _is_under(real, known->path);
    }
    g_mutex_unlock(&_disks_mutex);
  }
  g_free(disk);
  g_free(real);
  return removable;
}

gboolean dt_app_import_same_disk(const char *path,
                                 const char *other)
{
  char *a = _real(path), *b = _real(other), *disk_a = _disk_of(a), *disk_b = _disk_of(b);
  GStatBuf sa, sb;
  const gboolean same = !g_stat(a, &sa) && !g_stat(b, &sb) && sa.st_dev == sb.st_dev
                        && !g_strcmp0(disk_a, disk_b);
  g_free(disk_b);
  g_free(disk_a);
  g_free(b);
  g_free(a);
  return same;
}

/* ---- photos ---- */

static void _found_free(gpointer data)
{
  dt_app_found_t *found = data;
  g_free(found->path);
  g_free(found->name);
  g_strfreev(found->originals);
  g_free(found);
}

void dt_app_scan_free(dt_app_scan_t *scan)
{
  if(!scan) return;
  g_ptr_array_free(scan->photos, TRUE);
  g_ptr_array_free(scan->unread, TRUE);
  g_ptr_array_free(scan->folders, TRUE);
  g_ptr_array_free(scan->cards, TRUE);
  g_ptr_array_free(scan->disks, TRUE);
  g_free(scan);
}

char *dt_app_import_mark(const char *name,
                         const int64_t mtime)
{
  // as the import of darktable writes it, to know the photos it imported too
  const time_t time = mtime;
  char date[DT_DATETIME_EXIF_LENGTH];
  dt_datetime_unix_to_exif(date, sizeof(date), &time);
  return g_strconcat(name, "-", date, NULL);
}

char *dt_app_import_key(const char *path,
                        const uint64_t size,
                        const int64_t mtime)
{
  return g_strdup_printf("%s|%" G_GUINT64_FORMAT "|%" G_GINT64_FORMAT, path,
                         (guint64)size, (gint64)mtime);
}

static GMutex _doubts_mutex;
static GHashTable *_doubts = NULL; // paths

void dt_app_import_set_doubt(const char *path,
                             const gboolean doubt)
{
  g_mutex_lock(&_doubts_mutex);
  if(!_doubts) _doubts = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
  if(doubt) g_hash_table_add(_doubts, g_strdup(path));
  else g_hash_table_remove(_doubts, path);
  g_mutex_unlock(&_doubts_mutex);
}

// a name and a date are not enough to say "already imported", that unticks the
// photo: the file must be there, and of the same size. That it is the same is
// only sure once they are compared: dt_app_copy_compare()
static void _look_in_library(dt_app_found_t *found)
{
  g_mutex_lock(&_doubts_mutex);
  found->doubt = _doubts && g_hash_table_contains(_doubts, found->path);
  g_mutex_unlock(&_doubts_mutex);
  // in the library from where it is: that is no copy
  gboolean known = dt_is_valid_imgid(dt_image_get_id_full_path(found->path));

  GPtrArray *originals = g_ptr_array_new();
  char *mark = dt_app_import_mark(found->name, found->mtime);
  sqlite3_stmt *stmt;
  // clang-format off
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT f.folder, i.filename"
                              " FROM main.meta_data AS m"
                              " JOIN main.images AS i ON i.id = m.id"
                              " JOIN main.film_rolls AS f ON f.id = i.film_id"
                              " WHERE m.value = ?1",
                              -1, &stmt, NULL);
  // clang-format on
  DT_DEBUG_SQLITE3_BIND_TEXT(stmt, 1, mark, -1, SQLITE_TRANSIENT);
  while(sqlite3_step(stmt) == SQLITE_ROW)
  {
    char *path = g_build_filename((const char *)sqlite3_column_text(stmt, 0),
                                  (const char *)sqlite3_column_text(stmt, 1), NULL);
    GStatBuf st;
    if(!g_stat(path, &st) && (uint64_t)st.st_size == found->size)
    {
      known = TRUE;
      // a file of the same card does not save the photo either
      if(!dt_app_import_same_disk(path, found->path) || !dt_app_import_is_removable(path))
      {
        g_ptr_array_add(originals, path);
        path = NULL;
      }
    }
    g_free(path);
  }
  sqlite3_finalize(stmt);
  g_free(mark);
  g_ptr_array_add(originals, NULL);
  found->originals = (char **)g_ptr_array_free(originals, FALSE);
  found->known = known && !found->doubt;
}

static gint _by_path(gconstpointer a,
                     gconstpointer b)
{
  const dt_app_found_t *fa = *(const dt_app_found_t *const *)a;
  const dt_app_found_t *fb = *(const dt_app_found_t *const *)b;
  return strcmp(fa->path, fb->path);
}

typedef struct _walk_t
{
  dt_app_scan_t *scan;
  size_t root; // letters of the folder that was chosen
  gboolean (*stop)(gpointer data);
  gpointer data;
  const char *but; // a folder that is left out, NULL: none
} _walk_t;

static void _not_read(_walk_t *walk,
                      const char *path)
{
  const char *name = path + walk->root;
  while(name[0] == '/') name++;
  g_ptr_array_add(walk->scan->unread, name[0] ? g_strdup(name) : g_path_get_basename(path));
}

static gboolean _is_with(const GPtrArray *disks,
                         const char *folder)
{
  for(guint i = 0; i < disks->len; i++)
    if(dt_app_import_same_disk(folder, g_ptr_array_index(disks, i))) return TRUE;
  return FALSE;
}

static void _note_disk(dt_app_scan_t *scan,
                       const char *folder)
{
  if(_is_with(scan->cards, folder)) return;
  const dt_app_disk_t kind = dt_app_import_disk(folder);
  if(kind == DT_APP_DISK_CARD) g_ptr_array_add(scan->cards, g_strdup(folder));
  if(kind == DT_APP_DISK_UNKNOWN) scan->unknown = TRUE;
  if(!_is_with(scan->disks, folder) && dt_app_import_is_removable(folder))
    g_ptr_array_add(scan->disks, g_strdup(folder));
}

// the photo is where the link leads, that may be a card
static void _note_disk_of_link(dt_app_scan_t *scan,
                               const char *path)
{
  char *real = realpath(path, NULL);
  if(!real) return;
  char *folder = g_path_get_dirname(real);
  _note_disk(scan, folder);
  g_free(folder);
  free(real);
}

static gboolean _can_be_read(const char *path)
{
  const int fd = g_open(path, O_RDONLY, 0);
  if(fd >= 0) close(fd);
  return fd >= 0;
}

static void _scan(_walk_t *walk,
                  const char *folder,
                  const int depth)
{
  dt_app_scan_t *scan = walk->scan;
  GDir *dir = depth < 32 ? g_dir_open(folder, 0, NULL) : NULL;
  if(!dir)
  {
    if(!depth) scan->error = TRUE;
    _not_read(walk, folder);
    return;
  }
  _note_disk(scan, folder);
  while(!(walk->stop && walk->stop(walk->data)))
  {
    errno = 0;
    const char *name = g_dir_read_name(dir);
    if(!name)
    {
      // the end, or a card that fails
      GStatBuf st;
      if(errno) _not_read(walk, folder);
      else if(!g_stat(folder, &st))
        g_ptr_array_add(scan->folders, dt_app_import_key(folder, st.st_size, st.st_mtime));
      break;
    }
    // what a Mac leaves on a card: ._IMG_0001.CR2, .Trashes
    if(name[0] == '.') continue;
    char *path = g_build_filename(folder, name, NULL);
    GStatBuf st;
    if(g_stat(path, &st))
      _not_read(walk, path);
    else if(S_ISDIR(st.st_mode))
    {
      // a link to a folder could lead back here
      if(g_file_test(path, G_FILE_TEST_IS_SYMLINK)) _not_read(walk, path);
      else if(!walk->but || !dt_app_import_is_in(path, walk->but)) _scan(walk, path, depth + 1);
    }
    else if(!S_ISREG(st.st_mode))
      ; // nothing that a camera writes
    else if(!_can_be_read(path))
      _not_read(walk, path);
    else if(dt_supported_image(name))
    {
      if(g_file_test(path, G_FILE_TEST_IS_SYMLINK)) _note_disk_of_link(scan, path);
      dt_app_found_t *found = g_new0(dt_app_found_t, 1);
      found->path = g_strdup(path);
      found->name = g_strdup(name);
      found->size = st.st_size;
      found->mtime = st.st_mtime;
      _look_in_library(found);
      g_ptr_array_add(scan->photos, found);
    }
    else
      scan->others++;
    g_free(path);
  }
  g_dir_close(dir);
}

dt_app_scan_t *dt_app_import_scan(const char *folder,
                                  gboolean (*stop)(gpointer data),
                                  gpointer data)
{
  return dt_app_import_scan_but(folder, NULL, stop, data);
}

dt_app_scan_t *dt_app_import_scan_but(const char *folder,
                                      const char *but,
                                      gboolean (*stop)(gpointer data),
                                      gpointer data)
{
  dt_app_scan_t *scan = g_new0(dt_app_scan_t, 1);
  scan->photos = g_ptr_array_new_with_free_func(_found_free);
  scan->unread = g_ptr_array_new_with_free_func(g_free);
  scan->folders = g_ptr_array_new_with_free_func(g_free);
  scan->cards = g_ptr_array_new_with_free_func(g_free);
  scan->disks = g_ptr_array_new_with_free_func(g_free);
  _walk_t walk = { scan, strlen(folder), stop, data, but };
  _scan(&walk, folder, 0);
  g_ptr_array_sort(scan->photos, _by_path);
  return scan;
}

/* ---- thumbnails ---- */

// tells the reader of jpeg files to skip most of the pixels
static void _size_known(GdkPixbufLoader *loader,
                        const int width,
                        const int height,
                        gpointer data)
{
  const double scale = GPOINTER_TO_INT(data) / (double)MAX(MAX(width, height), 1);
  if(scale < 1.0)
    gdk_pixbuf_loader_set_size(loader, MAX(1, (int)(width * scale)), MAX(1, (int)(height * scale)));
}

static GdkPixbuf *_embedded(const char *path,
                            const int size)
{
  uint8_t *buffer = NULL;
  size_t count = 0;
  char *mime = NULL;
  if(dt_exif_get_thumbnail(path, &buffer, &count, &mime)) return NULL;
  GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
  g_signal_connect(loader, "size-prepared", G_CALLBACK(_size_known), GINT_TO_POINTER(size));
  const gboolean written = gdk_pixbuf_loader_write(loader, buffer, count, NULL);
  const gboolean read = gdk_pixbuf_loader_close(loader, NULL) && written;
  GdkPixbuf *picture = read ? gdk_pixbuf_loader_get_pixbuf(loader) : NULL;
  if(picture) g_object_ref(picture);
  g_object_unref(loader);
  free(buffer);
  free(mime);
  return picture;
}

static guint32 _number(const guint8 *p,
                       const int bytes,
                       const gboolean big)
{
  guint32 n = 0;
  for(int i = 0; i < bytes; i++) n = (n << 8) | p[big ? i : bytes - 1 - i];
  return n;
}

// how the camera was held, as written at the head of most raw files, 1 to 8; 0
// if it is not there. dt_exif_read() would do, but for a file that is not in
// the library it gives its keywords to the photos chosen in the grid
static int _orientation(const char *path)
{
  int found = 0;
  guint8 head[8], entry[12];
  FILE *file = g_fopen(path, "rb");
  if(!file) return 0;
  if(fread(head, 1, 8, file) == 8 && (!memcmp(head, "II", 2) || !memcmp(head, "MM", 2)))
  {
    const gboolean big = head[0] == 'M';
    if(!fseek(file, _number(head + 4, 4, big), SEEK_SET) && fread(head, 1, 2, file) == 2)
      for(int n = _number(head, 2, big); n > 0 && !found && fread(entry, 1, 12, file) == 12; n--)
        if(_number(entry, 2, big) == 0x0112) found = _number(entry + 8, 2, big);
  }
  fclose(file);
  return found <= 8 ? found : 0;
}

GdkPixbuf *dt_app_import_thumbnail(const char *path,
                                   const int size)
{
  GdkPixbuf *picture = _embedded(path, size);
  if(!picture) picture = gdk_pixbuf_new_from_file_at_size(path, size, size, NULL);
  if(!picture) return NULL;

  // the picture inside a raw rarely says how it is to be held: the file does
  const int orientation = _orientation(path);
  if(orientation)
  {
    char text[2] = { '0' + orientation, '\0' };
    gdk_pixbuf_remove_option(picture, "orientation");
    gdk_pixbuf_set_option(picture, "orientation", text);
  }
  GdkPixbuf *upright = gdk_pixbuf_apply_embedded_orientation(picture);
  g_object_unref(picture);
  return upright;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
