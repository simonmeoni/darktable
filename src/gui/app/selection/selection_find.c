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

#include "gui/app/selection/selection_find.h"
#include "common/collection.h"
#include "common/darktable.h"
#include "common/database.h"
#include "common/datetime.h"
#include "common/debug.h"
#include "common/dtdata.h"
#include "common/exif.h"
#include "common/film.h"
#include "common/image_cache.h"
#include "common/mipmap_cache.h"
#include "common/undo.h"
#include "control/control.h"
#include "gui/app/app_shell.h"
#include "gui/app/importer/importer_scan.h"

#include <gio/gio.h>
#include <string.h>

void dt_app_move_free(gpointer data)
{
  dt_app_move_t *move = data;
  g_free(move->from);
  g_free(move->to);
  g_free(move);
}

char *dt_app_missing_path(const dt_imgid_t imgid)
{
  char path[PATH_MAX] = { 0 };
  // a local copy will do
  gboolean from_cache = TRUE;
  dt_image_full_path(imgid, path, sizeof(path), &from_cache);
  if(!path[0] || g_file_test(path, G_FILE_TEST_EXISTS)) return NULL;
  return g_strdup(path);
}

static const char *_extension(const char *name)
{
  const char *dot = strrchr(name, '.');
  return dot ? dot : "";
}

gboolean dt_app_same_photo(const char *old_name,
                           const char *old_date,
                           const char *new_name,
                           const char *new_date)
{
  if(g_ascii_strcasecmp(_extension(old_name), _extension(new_name))) return FALSE;
  if(new_date[0]) return !strcmp(old_date, new_date);
  return !strcmp(old_name, new_name);
}

void dt_app_moved_roots(const char *from,
                        const char *to,
                        char **old_root,
                        char **new_root)
{
  size_t f = strlen(from), t = strlen(to);
  // the last folder of each, as long as it is the same one
  while(f && t)
  {
    size_t nf = f, nt = t;
    while(nf && from[nf - 1] != '/') nf--;
    while(nt && to[nt - 1] != '/') nt--;
    if(!nf || !nt || f - nf != t - nt || strncmp(from + nf, to + nt, f - nf)) break;
    f = nf - 1;
    t = nt - 1;
  }
  *old_root = g_strndup(from, f);
  *new_root = g_strndup(to, t);
}

static void _date_in_file(const char *path,
                          char date[DT_DATETIME_EXIF_LENGTH])
{
  dt_image_basic_exif_t exif = { { 0 } };
  GMappedFile *file = g_mapped_file_new(path, FALSE, NULL);
  if(file && g_mapped_file_get_length(file))
    dt_exif_get_basic_data((const uint8_t *)g_mapped_file_get_contents(file),
                           g_mapped_file_get_length(file), &exif);
  if(file) g_mapped_file_unref(file);
  g_strlcpy(date, exif.datetime, DT_DATETIME_EXIF_LENGTH);
}

static gboolean _is_that_photo(const dt_imgid_t imgid,
                               const char *old_name,
                               const char *path)
{
  char old_date[DT_DATETIME_EXIF_LENGTH] = { 0 }, new_date[DT_DATETIME_EXIF_LENGTH];
  const dt_image_t *image = dt_image_cache_get(imgid, 'r');
  if(!image) return FALSE;
  dt_datetime_img_to_exif(old_date, sizeof(old_date), image);
  dt_image_cache_read_release(image);
  _date_in_file(path, new_date);
  char *name = g_path_get_basename(path);
  const gboolean same = dt_app_same_photo(old_name, old_date, name, new_date);
  g_free(name);
  return same;
}

GList *dt_app_find_moves(const dt_imgid_t imgid,
                         const char *path,
                         const char **why)
{
  char *from = dt_app_missing_path(imgid);
  if(!from)
  {
    *why = "L’original de cette photo est déjà là.";
    return NULL;
  }
  char *old_folder = g_path_get_dirname(from), *old_name = g_path_get_basename(from);
  char *new_folder = g_path_get_dirname(path), *new_name = g_path_get_basename(path);
  char *old_root = NULL, *new_root = NULL;
  GList *moves = NULL;
  *why = NULL;
  // the settings of a photo are written beside it: never on a card
  if(dt_app_import_disk(path) == DT_APP_DISK_CARD)
    *why = "Ce fichier est sur une carte, une clé USB ou un disque en lecture seule. "
           "Importe d’abord la photo.";
  else if(!_is_that_photo(imgid, old_name, path))
    *why = "Ce fichier n’est pas cette photo.";
  else if(dt_is_valid_imgid(dt_image_get_id_full_path(path)))
    *why = "Ce fichier est déjà dans la bibliothèque, comme une autre photo.";
  if(*why) goto end;

  dt_app_moved_roots(old_folder, new_folder, &old_root, &new_root);
  sqlite3_stmt *stmt;
  // clang-format off
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT i.id, f.folder, i.filename"
                              " FROM main.images AS i"
                              " JOIN main.film_rolls AS f ON f.id = i.film_id"
                              " WHERE f.folder = ?1 OR SUBSTR(f.folder, 1, LENGTH(?1) + 1) = ?1 || '/'",
                              -1, &stmt, NULL);
  // clang-format on
  DT_DEBUG_SQLITE3_BIND_TEXT(stmt, 1, old_root, -1, SQLITE_TRANSIENT);
  while(sqlite3_step(stmt) == SQLITE_ROW)
  {
    const dt_imgid_t id = sqlite3_column_int(stmt, 0);
    const char *folder = (const char *)sqlite3_column_text(stmt, 1);
    const char *name = (const char *)sqlite3_column_text(stmt, 2);
    // other versions of the photo have the same file
    const gboolean itself = !strcmp(folder, old_folder) && !strcmp(name, old_name);
    char *to = itself ? g_strdup(path)
                      : g_strconcat(new_root, folder + strlen(old_root), "/", name, NULL);
    // a folder among them may be a link to a card
    char *missing = itself ? g_strdup(from)
      : g_file_test(to, G_FILE_TEST_IS_REGULAR) && dt_app_import_disk(to) != DT_APP_DISK_CARD
      ? dt_app_missing_path(id) : NULL;
    if(missing && (itself || (_is_that_photo(id, name, to)
                              && !dt_is_valid_imgid(dt_image_get_id_full_path(to)))))
    {
      dt_app_move_t *move = g_new0(dt_app_move_t, 1);
      move->imgid = id;
      move->from = missing;
      move->to = to;
      missing = to = NULL;
      moves = g_list_prepend(moves, move);
    }
    g_free(missing);
    g_free(to);
  }
  sqlite3_finalize(stmt);

end:
  g_free(old_root);
  g_free(new_root);
  g_free(old_folder);
  g_free(old_name);
  g_free(new_folder);
  g_free(new_name);
  g_free(from);
  return moves;
}

// the masks kept beside the photo are nowhere else: if they stayed behind, a
// copy follows. Never over a file that is there.
static void _bring_masks(const dt_imgid_t imgid,
                         const char *from,
                         const char *to)
{
  char old_image[PATH_MAX] = { 0 }, new_image[PATH_MAX] = { 0 };
  char old_data[PATH_MAX] = { 0 }, new_data[PATH_MAX] = { 0 };
  g_strlcpy(old_image, from, sizeof(old_image));
  g_strlcpy(new_image, to, sizeof(new_image));
  dt_image_path_append_version(imgid, old_image, sizeof(old_image));
  dt_image_path_append_version(imgid, new_image, sizeof(new_image));
  dt_dtdata_path_for_image(old_image, old_data, sizeof(old_data));
  dt_dtdata_path_for_image(new_image, new_data, sizeof(new_data));
  if(!g_file_test(old_data, G_FILE_TEST_EXISTS)) return;
  GFile *source = g_file_new_for_path(old_data), *target = g_file_new_for_path(new_data);
  g_file_copy(source, target, G_FILE_COPY_NONE, NULL, NULL, NULL, NULL);
  g_object_unref(source);
  g_object_unref(target);
}

static gboolean _set_path(const dt_imgid_t imgid,
                          const char *from,
                          const char *to)
{
  char *folder = g_path_get_dirname(to), *name = g_path_get_basename(to);
  dt_film_t film;
  dt_film_init(&film);
  const dt_filmid_t filmid = dt_film_new(&film, folder);
  dt_film_cleanup(&film);
  dt_image_t *image = dt_is_valid_filmid(filmid) ? dt_image_cache_get(imgid, 'w') : NULL;
  if(image)
  {
    _bring_masks(imgid, from, to);
    image->film_id = filmid;
    g_strlcpy(image->filename, name, sizeof(image->filename));
    // the library only: a sidecar that came with the photo stays as it is
    dt_image_cache_write_release(image, DT_IMAGE_CACHE_RELAXED);
    // a picture made without the file says that it is missing
    dt_mipmap_cache_remove(imgid);
  }
  g_free(folder);
  g_free(name);
  return image != NULL;
}

static void _refresh(void)
{
  const gboolean some = dt_collection_get_count(darktable.collection) > 0;
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_FILMROLLS_CHANGED);
  dt_collection_update_query(darktable.collection, DT_COLLECTION_CHANGE_RELOAD,
                             DT_COLLECTION_PROP_UNDEF, NULL);
  // the grid showed the folder they are not in any more
  if(some && !dt_collection_get_count(darktable.collection)) dt_app_show_all_photos();
}

static void _pop_undo(gpointer user_data,
                      const dt_undo_type_t type,
                      dt_undo_data_t data,
                      const dt_undo_action_t action,
                      GList **images)
{
  for(const GList *l = data; l; l = g_list_next(l))
  {
    const dt_app_move_t *move = l->data;
    if(action == DT_ACTION_UNDO) _set_path(move->imgid, move->to, move->from);
    else _set_path(move->imgid, move->from, move->to);
    *images = g_list_prepend(*images, GINT_TO_POINTER(move->imgid));
  }
  _refresh();
}

static void _free_undo(gpointer data)
{
  g_list_free_full(data, dt_app_move_free);
}

void dt_app_apply_moves(GList *moves)
{
  if(!moves) return;
  for(const GList *l = moves; l; l = g_list_next(l))
  {
    const dt_app_move_t *move = l->data;
    _set_path(move->imgid, move->from, move->to);
  }
  dt_undo_record(darktable.undo, NULL, DT_UNDO_METADATA, moves, _pop_undo, _free_undo);
  _refresh();
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
