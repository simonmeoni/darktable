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

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <string.h>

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

gboolean dt_app_import_on_card(const char *path)
{
  // the copy of a card on the disk of the computer is an ordinary folder
  GStatBuf home, st;
  char *at = g_strdup(path);
  // a folder that is still to be made is where its parent is
  while(g_stat(at, &st))
  {
    char *parent = g_path_get_dirname(at);
    const gboolean end = !strcmp(parent, at);
    g_free(at);
    at = parent;
    if(!end) continue;
    g_free(at);
    return FALSE;
  }
  gboolean other_disk = !g_stat(g_get_home_dir(), &home) && home.st_dev != st.st_dev;
  GList *folders = _disk_folders();
  for(const GList *l = folders; l && !other_disk; l = g_list_next(l))
    other_disk = g_str_has_prefix(path, l->data) && path[strlen(l->data)] == '/';
  g_list_free_full(folders, g_free);

  gboolean card = FALSE, top = !other_disk;
  while(!card && !top)
  {
    card = _has_photos_folder(at);
    char *parent = g_path_get_dirname(at);
    top = !strcmp(parent, at);
    g_free(at);
    at = parent;
  }
  g_free(at);
  return card;
}

/* ---- photos ---- */

static void _found_free(gpointer data)
{
  dt_app_found_t *found = data;
  g_free(found->path);
  g_free(found->name);
  g_free(found);
}

void dt_app_scan_free(dt_app_scan_t *scan)
{
  if(!scan) return;
  g_ptr_array_free(scan->photos, TRUE);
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

// a name and a date are not enough to say "already imported", that keeps the
// photo from being copied: the file must be there, and of the same size
static gboolean _is_known(const dt_app_found_t *found)
{
  if(dt_is_valid_imgid(dt_image_get_id_full_path(found->path))) return TRUE;

  gboolean known = FALSE;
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
  while(!known && sqlite3_step(stmt) == SQLITE_ROW)
  {
    char *path = g_build_filename((const char *)sqlite3_column_text(stmt, 0),
                                  (const char *)sqlite3_column_text(stmt, 1), NULL);
    GStatBuf st;
    known = !g_stat(path, &st) && (uint64_t)st.st_size == found->size;
    g_free(path);
  }
  sqlite3_finalize(stmt);
  g_free(mark);
  return known;
}

static gint _by_path(gconstpointer a,
                     gconstpointer b)
{
  const dt_app_found_t *fa = *(const dt_app_found_t *const *)a;
  const dt_app_found_t *fb = *(const dt_app_found_t *const *)b;
  return strcmp(fa->path, fb->path);
}

static void _scan(dt_app_scan_t *scan,
                  const char *folder,
                  const int depth,
                  gboolean (*stop)(gpointer data),
                  gpointer data)
{
  GDir *dir = g_dir_open(folder, 0, NULL);
  if(!dir)
  {
    if(!depth) scan->error = TRUE;
    return;
  }
  for(const char *name = g_dir_read_name(dir); name && !(stop && stop(data));
      name = g_dir_read_name(dir))
  {
    // what a Mac leaves on a card: ._IMG_0001.CR2, .Trashes
    if(name[0] == '.') continue;
    char *path = g_build_filename(folder, name, NULL);
    GStatBuf st;
    if(g_stat(path, &st))
      ; // a link to nowhere
    else if(S_ISDIR(st.st_mode))
    {
      // a link to a folder could lead back here
      if(depth < 32 && !g_file_test(path, G_FILE_TEST_IS_SYMLINK))
      {
        // the card may be under the folder that was chosen
        if(!scan->card && !strcmp(name, "DCIM")) scan->card = dt_app_import_on_card(path);
        _scan(scan, path, depth + 1, stop, data);
      }
    }
    else if(S_ISREG(st.st_mode) && dt_supported_image(name))
    {
      dt_app_found_t *found = g_new0(dt_app_found_t, 1);
      found->path = g_strdup(path);
      found->name = g_strdup(name);
      found->size = st.st_size;
      found->mtime = st.st_mtime;
      found->known = _is_known(found);
      g_ptr_array_add(scan->photos, found);
    }
    else if(S_ISREG(st.st_mode))
      scan->others++;
    g_free(path);
  }
  g_dir_close(dir);
}

dt_app_scan_t *dt_app_import_scan(const char *folder,
                                  gboolean (*stop)(gpointer data),
                                  gpointer data)
{
  dt_app_scan_t *scan = g_new0(dt_app_scan_t, 1);
  scan->photos = g_ptr_array_new_with_free_func(_found_free);
  scan->card = dt_app_import_on_card(folder);
  _scan(scan, folder, 0, stop, data);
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
