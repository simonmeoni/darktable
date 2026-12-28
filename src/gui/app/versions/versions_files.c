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

#include "gui/app/versions/versions_files.h"
#include "common/debug.h"
#include "common/dtdata.h"
#include "common/image_cache.h"
#include "gui/app/versions/versions_calc.h"

#include <glib/gstdio.h>

typedef struct _row_t
{
  int film, number;
  char *filename;
  char path[PATH_MAX]; // of the photo
} _row_t;

static sqlite3_stmt *_prepare(const char *query)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db), query, -1, &stmt, NULL);
  return stmt;
}

// free its filename
static gboolean _row(const dt_imgid_t imgid,
                     _row_t *row)
{
  memset(row, 0, sizeof(*row));
  sqlite3_stmt *stmt = _prepare("SELECT film_id, version, filename FROM main.images WHERE id = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  if(sqlite3_step(stmt) == SQLITE_ROW)
  {
    row->film = sqlite3_column_int(stmt, 0);
    row->number = sqlite3_column_int(stmt, 1);
    row->filename = g_strdup((const char *)sqlite3_column_text(stmt, 2));
  }
  sqlite3_finalize(stmt);
  gboolean from_cache = FALSE;
  if(row->filename) dt_image_full_path(imgid, row->path, sizeof(row->path), &from_cache);
  return row->filename != NULL;
}

static char *_path(const _row_t *row,
                   const char *extension)
{
  char path[PATH_MAX] = { 0 };
  g_strlcpy(path, row->path, sizeof(path));
  dt_image_path_append_version_no_db(row->number, path, sizeof(path));
  return g_strconcat(path, extension, NULL);
}

int dt_app_version_number_for(const dt_imgid_t photo)
{
  _row_t row;
  if(!_row(photo, &row)) return 1;
  GHashTable *taken = g_hash_table_new(g_direct_hash, g_direct_equal);
  int last = 0;
  gboolean picture = FALSE;
  sqlite3_stmt *stmt = _prepare("SELECT filename, version FROM main.images WHERE film_id = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, row.film);
  while(sqlite3_step(stmt) == SQLITE_ROW)
  {
    const char *name = (const char *)sqlite3_column_text(stmt, 0);
    if(!g_strcmp0(name, row.filename)) last = MAX(last, sqlite3_column_int(stmt, 1));
    g_hash_table_add(taken, GINT_TO_POINTER(dt_app_version_number(row.filename, name, &picture)));
  }
  sqlite3_finalize(stmt);

  char *folder = g_path_get_dirname(row.path);
  GDir *dir = g_dir_open(folder, 0, NULL);
  const char *name;
  while(dir && (name = g_dir_read_name(dir)))
    g_hash_table_add(taken, GINT_TO_POINTER(dt_app_version_number(row.filename, name, &picture)));
  if(dir) g_dir_close(dir);
  g_free(folder);

  int number = last + 1;
  while(g_hash_table_contains(taken, GINT_TO_POINTER(number))) number++;
  g_hash_table_destroy(taken);
  g_free(row.filename);
  return number;
}

// all the ways darktable reads its number
static gboolean _is_crowded(const _row_t *row)
{
  if(row->number < 1) return FALSE;
  const char *dot = strrchr(row->filename, '.');
  const int stem = dot ? dot - row->filename : strlen(row->filename);
  char *folder = g_path_get_dirname(row->path);
  gboolean found = FALSE;
  for(int digits = 1; digits <= 4 && !found; digits++)
  {
    char *name = g_strdup_printf("%.*s_%0*d%s", stem, row->filename, digits, row->number,
                                 dot ? dot : "");
    char *path = g_build_filename(folder, name, NULL);
    found = g_file_test(path, G_FILE_TEST_EXISTS);
    if(!found)
    {
      sqlite3_stmt *stmt =
        _prepare("SELECT 1 FROM main.images WHERE film_id = ?1 AND filename = ?2");
      DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, row->film);
      DT_DEBUG_SQLITE3_BIND_TEXT(stmt, 2, name, -1, SQLITE_TRANSIENT);
      found = sqlite3_step(stmt) == SQLITE_ROW;
      sqlite3_finalize(stmt);
    }
    g_free(path);
    g_free(name);
  }
  g_free(folder);
  return found;
}

gboolean dt_app_version_is_crowded(const dt_imgid_t version)
{
  _row_t row;
  if(!_row(version, &row)) return FALSE;
  const gboolean crowded = _is_crowded(&row);
  g_free(row.filename);
  return crowded;
}

static gboolean _is_ours(const _row_t *row,
                         const char *xmp)
{
  char *text = NULL;
  gsize size = 0;
  if(!g_file_get_contents(xmp, &text, &size, NULL)) return FALSE;
  char *photo = dt_app_version_xmp_of(text, size);
  const gboolean ours = !g_strcmp0(photo, row->filename);
  g_free(photo);
  g_free(text);
  return ours;
}

void dt_app_version_set_number(const dt_imgid_t imgid,
                               const int number)
{
  sqlite3_stmt *stmt = _prepare("UPDATE main.images SET version = ?2 WHERE id = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, number);
  sqlite3_step(stmt);
  sqlite3_finalize(stmt);
  stmt = _prepare("UPDATE main.images SET max_version = MAX(max_version, ?2)"
                  " WHERE film_id = (SELECT film_id FROM main.images WHERE id = ?1)"
                  "   AND filename = (SELECT filename FROM main.images WHERE id = ?1)");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, number);
  sqlite3_step(stmt);
  sqlite3_finalize(stmt);
  dt_image_t *image = dt_image_cache_get(imgid, 'w');
  if(!image) return;
  image->version = number;
  dt_image_cache_write_release_info(image, DT_IMAGE_CACHE_RELAXED, "app version number");
}

void dt_app_version_renumber(const dt_imgid_t version)
{
  _row_t row;
  if(!_row(version, &row)) return;
  const int number = dt_app_version_number_for(version);
  if(row.number > 0 && row.path[0])
  {
    char *xmp = _path(&row, ".xmp"), *data = _path(&row, DT_DTDATA_EXT);
    // or the photo that has this name now would read it as its own
    if(_is_ours(&row, xmp)) g_unlink(xmp);
    row.number = number;
    char *data_after = _path(&row, DT_DTDATA_EXT);
    // nothing tells whose this one is: it stays too
    if(g_file_test(data, G_FILE_TEST_EXISTS)) dt_dtdata_file_merge(data, data_after);
    g_free(data_after);
    g_free(data);
    g_free(xmp);
  }
  g_free(row.filename);
  dt_app_version_set_number(version, number);
}

void dt_app_version_write_xmp(const dt_imgid_t version)
{
  _row_t row;
  if(!_row(version, &row)) return;
  char *xmp = _path(&row, ".xmp");
  const gboolean taken =
    _is_crowded(&row) || (g_file_test(xmp, G_FILE_TEST_EXISTS) && !_is_ours(&row, xmp));
  g_free(xmp);
  g_free(row.filename);
  if(taken) dt_app_version_renumber(version);
  // or a thumbnail read meanwhile leaves it a part of the history
  dt_lock_image(version);
  dt_image_write_sidecar_file(version);
  dt_unlock_image(version);
}

void dt_app_version_remove_file(const dt_imgid_t version,
                                const char *extension)
{
  _row_t row;
  if(!_row(version, &row)) return;
  char *path = _path(&row, extension);
  // the number 0 is the photo itself
  if(row.number > 0 && row.path[0] && !_is_crowded(&row)
     && (g_strcmp0(extension, ".xmp") || _is_ours(&row, path)))
    g_unlink(path);
  g_free(path);
  g_free(row.filename);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
