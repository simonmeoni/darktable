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

#include "gui/app/versions/versions_store.h"
#include "common/collection.h"
#include "common/debug.h"
#include "common/dtdata.h"
#include "common/exif.h"
#include "common/grouping.h"
#include "common/history.h"
#include "common/history_snapshot.h"
#include "common/image_cache.h"
#include "common/metadata.h"
#include "common/tags.h"
#include "common/undo.h"
#include "control/signal.h"
#include "gui/app/versions/versions_files.h"

// "0": of the photo whose version is 0 in darktable. "-0": deleted
#define MARK "Xmp.darktable.app_version_of"
#define NAME "Xmp.darktable.version_name"
#define STARS 7
// DT_IMAGE_REMOVE, for a query
#define HIDDEN 256
G_STATIC_ASSERT(HIDDEN == DT_IMAGE_REMOVE);

static struct
{
  int mark, name; // their keys in the library
  void (*changed)(void);
  guint check_id;
  gboolean look; // photos came: one may have the name of the files of a version
} _v;

/* ---- the library ---- */

static sqlite3_stmt *_prepare(const char *query)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db), query, -1, &stmt, NULL);
  return stmt;
}

static void _run(sqlite3_stmt *stmt)
{
  if(sqlite3_step(stmt) != SQLITE_DONE)
    dt_print(DT_DEBUG_ALWAYS, "[app versions] %s", sqlite3_errmsg(dt_database_get(darktable.db)));
  sqlite3_finalize(stmt);
}

static int _key_of(const char *tagname)
{
  sqlite3_stmt *stmt = _prepare("SELECT key FROM data.meta_data WHERE tagname = ?1");
  DT_DEBUG_SQLITE3_BIND_TEXT(stmt, 1, tagname, -1, SQLITE_TRANSIENT);
  const int key = sqlite3_step(stmt) == SQLITE_ROW ? sqlite3_column_int(stmt, 0) : -1;
  sqlite3_finalize(stmt);
  return key;
}

static char *_get_text(const dt_imgid_t imgid,
                       const int key)
{
  sqlite3_stmt *stmt = _prepare("SELECT value FROM main.meta_data WHERE id = ?1 AND key = ?2");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, key);
  char *text = sqlite3_step(stmt) == SQLITE_ROW
    ? g_strdup((const char *)sqlite3_column_text(stmt, 0)) : NULL;
  sqlite3_finalize(stmt);
  return text;
}

static void _set_text(const dt_imgid_t imgid,
                      const int key,
                      const char *text)
{
  sqlite3_stmt *stmt = _prepare("DELETE FROM main.meta_data WHERE id = ?1 AND key = ?2");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, key);
  _run(stmt);
  stmt = _prepare("INSERT INTO main.meta_data (id, key, value) VALUES (?1, ?2, ?3)");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, key);
  DT_DEBUG_SQLITE3_BIND_TEXT(stmt, 3, text, -1, SQLITE_TRANSIENT);
  _run(stmt);
}

static GList *_ids(sqlite3_stmt *stmt)
{
  GList *ids = NULL;
  while(sqlite3_step(stmt) == SQLITE_ROW)
    ids = g_list_prepend(ids, GINT_TO_POINTER(sqlite3_column_int(stmt, 0)));
  sqlite3_finalize(stmt);
  return g_list_reverse(ids);
}

/* ---- the versions of a photo ---- */

static sqlite3_stmt *_versions_of(const char *what,
                                  const dt_imgid_t photo)
{
  // clang-format off
  char *query = g_strdup_printf
    ("SELECT %s FROM main.images AS p"
     " JOIN main.images AS i ON i.film_id = p.film_id AND i.filename = p.filename"
     " JOIN main.meta_data AS m ON m.id = i.id AND m.key = ?2 AND m.value = CAST(p.version AS TEXT)"
     " WHERE p.id = ?1 ORDER BY i.version", what);
  // clang-format on
  sqlite3_stmt *stmt = _prepare(query);
  g_free(query);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, photo);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, _v.mark);
  return stmt;
}

GList *dt_app_versions_of(const dt_imgid_t photo)
{
  GList *versions = NULL, *ids = _ids(_versions_of("i.id", photo));
  for(const GList *l = ids; l; l = g_list_next(l))
  {
    dt_app_version_t *version = g_new0(dt_app_version_t, 1);
    version->imgid = GPOINTER_TO_INT(l->data);
    version->name = _get_text(version->imgid, _v.name);
    if(!version->name) version->name = g_strdup("Version");
    versions = g_list_prepend(versions, version);
  }
  g_list_free(ids);
  return g_list_reverse(versions);
}

void dt_app_version_free(gpointer data)
{
  dt_app_version_t *version = data;
  g_free(version->name);
  g_free(version);
}

int dt_app_versions_count(const dt_imgid_t photo)
{
  sqlite3_stmt *stmt = _versions_of("COUNT(*)", photo);
  const int n = sqlite3_step(stmt) == SQLITE_ROW ? sqlite3_column_int(stmt, 0) : 0;
  sqlite3_finalize(stmt);
  return n;
}

static void _hide(const dt_imgid_t version)
{
  // an import gives it the group of the photo, that the grid shows on it
  dt_grouping_remove_from_group(version);
  sqlite3_stmt *stmt = _prepare("DELETE FROM main.tagged_images WHERE imgid = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, version);
  _run(stmt);
  stmt = _prepare("DELETE FROM main.color_labels WHERE imgid = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, version);
  _run(stmt);
  stmt = _prepare("DELETE FROM main.selected_images WHERE imgid = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, version);
  _run(stmt);
  dt_image_t *image = dt_image_cache_get(version, 'w');
  if(!image) return;
  // no stars either
  image->flags = (image->flags & ~(DT_IMAGE_REJECTED | STARS)) | DT_IMAGE_REMOVE;
  dt_image_cache_write_release_info(image, DT_IMAGE_CACHE_RELAXED, "app version");
}

/* ---- save ---- */

static char *_new_name(const dt_imgid_t photo)
{
  int n = 0, count = 0;
  GList *versions = dt_app_versions_of(photo);
  for(const GList *l = versions; l; l = g_list_next(l), count++)
  {
    int number = 0;
    if(sscanf(((dt_app_version_t *)l->data)->name, "Version %d", &number) == 1)
      n = MAX(n, number);
  }
  g_list_free_full(versions, dt_app_version_free);
  return g_strdup_printf("Version %d", MAX(n, count) + 1);
}

// _image_duplicate_with_version_ext() of common/image.c would show it at once,
// in the group and in the albums of the photo
static dt_imgid_t _new_row(const dt_imgid_t photo)
{
  const int number = dt_app_version_number_for(photo);
  // clang-format off
  sqlite3_stmt *stmt = _prepare
    ("INSERT INTO main.images"
     "  (id, group_id, film_id, width, height, filename,"
     "   maker_id, model_id, camera_id, lens_id, exposure,"
     "   aperture, iso, focal_length, focus_distance, datetime_taken, flags,"
     "   output_width, output_height, crop, raw_parameters, raw_black, raw_maximum,"
     "   orientation, longitude, latitude, altitude, color_matrix,"
     "   colorspace, version, max_version,"
     "   history_end, position, aspect_ratio, exposure_bias, import_timestamp,"
     "   whitebalance_id, flash_id, exposure_program_id, metering_mode_id, flash_tagvalue)"
     " SELECT NULL, NULL, film_id, width, height, filename,"
     "        maker_id, model_id, camera_id, lens_id,"
     "        exposure, aperture, iso, focal_length, focus_distance, datetime_taken,"
     "        (flags & ~?2) | ?3, output_width, output_height, crop, raw_parameters,"
     "        raw_black, raw_maximum, orientation,"
     "        longitude, latitude, altitude, color_matrix, colorspace,"
     "        ?4, 0, 0, position, aspect_ratio, exposure_bias, import_timestamp,"
     "        whitebalance_id, flash_id, exposure_program_id, metering_mode_id, flash_tagvalue"
     " FROM main.images AS p WHERE id = ?1");
  // clang-format on
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, photo);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, DT_IMAGE_REJECTED | STARS
                                     | DT_IMAGE_LOCAL_COPY);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 3, DT_IMAGE_REMOVE);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 4, number);
  const gboolean done = sqlite3_step(stmt) == SQLITE_DONE;
  sqlite3_finalize(stmt);
  if(!done || !sqlite3_changes(dt_database_get(darktable.db))) return NO_IMGID;

  // the last one of this file
  stmt = _prepare("SELECT MAX(i.id) FROM main.images AS i JOIN main.images AS p"
                  " ON i.film_id = p.film_id AND i.filename = p.filename WHERE p.id = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, photo);
  const dt_imgid_t version = sqlite3_step(stmt) == SQLITE_ROW ? sqlite3_column_int(stmt, 0)
                                                              : NO_IMGID;
  sqlite3_finalize(stmt);
  if(version == photo) return NO_IMGID;
  stmt = _prepare("UPDATE main.images SET group_id = id WHERE id = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, version);
  _run(stmt);
  dt_app_version_set_number(version, number);
  return version;
}

static void _copy_settings(const dt_imgid_t from,
                           const dt_imgid_t to)
{
  int snapshot = 0, history_end = 0;
  dt_history_snapshot_undo_create(from, &snapshot, &history_end);
  dt_history_snapshot_restore(from, to, snapshot, history_end);
  dt_history_snapshot_clear(from, snapshot);
}

/* ---- undo ---- */

typedef struct _change_t
{
  dt_imgid_t version;
  char *mark[2], *name[2]; // before and after
} _change_t;

static void _apply(const _change_t *change,
                   const int side)
{
  // its photo may have left the library since
  if(!dt_image_exists(change->version)) return;
  _set_text(change->version, _v.mark, change->mark[side]);
  _set_text(change->version, _v.name, change->name[side]);
  // without its .xmp a version that was deleted does not come back with an
  // import of the folder
  if(change->mark[side][0] == '-')
    dt_app_version_remove_file(change->version, ".xmp");
  else
    dt_app_version_write_xmp(change->version);
}

static void _pop(gpointer user_data,
                 const dt_undo_type_t type,
                 const dt_undo_data_t data,
                 const dt_undo_action_t action,
                 GList **imgs)
{
  _apply(data, action == DT_ACTION_UNDO ? 0 : 1);
  if(_v.changed) _v.changed();
}

static void _change_free(gpointer data)
{
  _change_t *change = data;
  for(int side = 0; side < 2; side++)
  {
    g_free(change->mark[side]);
    g_free(change->name[side]);
  }
  g_free(change);
}

// takes the four texts
static void _do(const dt_imgid_t version,
                char *mark_before,
                char *mark_after,
                char *name_before,
                char *name_after)
{
  _change_t *change = g_new0(_change_t, 1);
  change->version = version;
  change->mark[0] = mark_before;
  change->mark[1] = mark_after;
  change->name[0] = name_before;
  change->name[1] = name_after;
  _apply(change, 1);
  // forgotten when another photo is opened, as the steps of its settings are
  dt_undo_start_group(darktable.undo, DT_UNDO_DUPLICATE);
  dt_undo_record(darktable.undo, NULL, DT_UNDO_DUPLICATE, change, _pop, _change_free);
  dt_undo_end_group(darktable.undo);
}

dt_imgid_t dt_app_version_save(const dt_imgid_t photo)
{
  const dt_image_t *image = dt_image_cache_get(photo, 'r');
  const int number = image ? image->version : 0;
  dt_image_cache_read_release(image);
  char *name = _new_name(photo), *mark = g_strdup_printf("%d", number);
  // a crash in the middle would leave a hidden row that nothing tells from
  // those of darktable
  dt_database_start_transaction(darktable.db);
  const dt_imgid_t version = _new_row(photo);
  if(dt_is_valid_imgid(version))
  {
    _copy_settings(photo, version);
    _set_text(version, _v.mark, mark);
    _set_text(version, _v.name, name);
  }
  dt_database_release_transaction(darktable.db);
  if(!dt_is_valid_imgid(version))
  {
    g_free(mark);
    g_free(name);
    return NO_IMGID;
  }
  // the masks kept as pictures
  dt_dtdata_merge(photo, version);
  _do(version, g_strconcat("-", mark, NULL), mark, g_strdup(name), name);
  return version;
}

void dt_app_version_rename(const dt_imgid_t version,
                           const char *name)
{
  char *mark = _get_text(version, _v.mark), *before = _get_text(version, _v.name);
  if(!mark || !g_strcmp0(before, name))
  {
    g_free(mark);
    g_free(before);
    return;
  }
  _do(version, mark, g_strdup(mark), before ? before : g_strdup(""), g_strdup(name));
}

void dt_app_version_delete(const dt_imgid_t version)
{
  char *mark = _get_text(version, _v.mark), *name = _get_text(version, _v.name);
  if(!name) name = g_strdup("");
  if(mark && mark[0] != '-')
    _do(version, mark, g_strconcat("-", mark, NULL), name, g_strdup(name));
  else
  {
    g_free(mark);
    g_free(name);
  }
}

/* ---- in order ---- */

static GList *_marked(const char *where)
{
  // clang-format off
  char *query = g_strconcat
    ("SELECT i.id FROM main.images AS i"
     " JOIN main.meta_data AS m ON m.id = i.id AND m.key = ?1 WHERE ", where, " ORDER BY i.id",
     NULL);
  // clang-format on
  sqlite3_stmt *stmt = _prepare(query);
  g_free(query);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, _v.mark);
  return _ids(stmt);
}

// its photo is not in the library
#define ALONE "NOT EXISTS (SELECT 1 FROM main.images AS p"                                 \
              "   WHERE p.film_id = i.film_id AND p.filename = i.filename"                 \
              "     AND p.version = ABS(CAST(m.value AS INTEGER))"                         \
              "     AND p.id NOT IN (SELECT id FROM main.meta_data WHERE key = ?1))"
#define SHOWN "(i.flags & " G_STRINGIFY(HIDDEN) ") = 0"

// a photo that took the .xmp of a version for its own is as it came again
static void _clean(const dt_imgid_t photo,
                   const int number)
{
  sqlite3_stmt *stmt = _prepare("DELETE FROM main.meta_data WHERE id = ?1 AND key IN (?2, ?3)");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, photo);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, _v.mark);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 3, _v.name);
  _run(stmt);
  dt_app_version_set_number(photo, number);
  dt_history_delete_on_image_ext(photo, FALSE, TRUE);
  char path[PATH_MAX] = { 0 };
  gboolean from_cache = FALSE;
  dt_image_full_path(photo, path, sizeof(path), &from_cache);
  dt_image_t *image = dt_image_cache_get(photo, 'w');
  if(image)
  {
    // the date and the place were those of the other photo
    image->geoloc.longitude = image->geoloc.latitude = image->geoloc.elevation = NAN;
    dt_exif_read(image, path);
    dt_image_cache_write_release_info(image, DT_IMAGE_CACHE_RELAXED, "app version clean");
  }
  // or a thumbnail read meanwhile leaves it a part of the history
  dt_lock_image(photo);
  dt_image_write_sidecar_file(photo);
  dt_unlock_image(photo);
}

// a photo that has no .xmp: darktable gave it the first one of its versions,
// with its number
static void _part(const dt_imgid_t photo)
{
  sqlite3_stmt *stmt = _prepare("SELECT version FROM main.images WHERE id = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, photo);
  const int number = sqlite3_step(stmt) == SQLITE_ROW ? sqlite3_column_int(stmt, 0) : 0;
  sqlite3_finalize(stmt);
  char *mark = _get_text(photo, _v.mark), *name = _get_text(photo, _v.name);
  stmt = _prepare("SELECT 1 FROM main.images AS i JOIN main.images AS p"
                  " ON i.film_id = p.film_id AND i.filename = p.filename"
                  " WHERE p.id = ?1 AND i.id <> p.id AND i.version = p.version");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, photo);
  const gboolean known = sqlite3_step(stmt) == SQLITE_ROW;
  sqlite3_finalize(stmt);
  dt_database_start_transaction(darktable.db);
  const dt_imgid_t version = known ? NO_IMGID : _new_row(photo);
  if(dt_is_valid_imgid(version))
  {
    _copy_settings(photo, version);
    _set_text(version, _v.mark, mark);
    _set_text(version, _v.name, name ? name : "Version");
  }
  if(known || dt_is_valid_imgid(version)) _clean(photo, abs(atoi(mark)));
  // the .xmp is there already
  if(dt_is_valid_imgid(version)) dt_app_version_set_number(version, number);
  dt_database_release_transaction(darktable.db);
  g_free(mark);
  g_free(name);
}

static gboolean _check(gpointer data)
{
  _v.check_id = 0;
  // photos that read the .xmp of a version: the number of a version is never the
  // one of its photo
  GList *took = _marked("i.version = ABS(CAST(m.value AS INTEGER))");
  if(took || _v.look)
  {
    _v.look = FALSE;
    GList *versions = _marked("i.version <> ABS(CAST(m.value AS INTEGER))");
    for(const GList *l = versions; l; l = g_list_next(l))
    {
      const dt_imgid_t version = GPOINTER_TO_INT(l->data);
      if(!dt_app_version_is_crowded(version)) continue;
      dt_app_version_renumber(version);
      char *mark = _get_text(version, _v.mark);
      if(mark && mark[0] != '-') dt_app_version_write_xmp(version);
      g_free(mark);
    }
    g_list_free(versions);
  }
  for(const GList *l = took; l; l = g_list_next(l))
  {
    const dt_image_t *image = dt_image_cache_get(GPOINTER_TO_INT(l->data), 'r');
    const int number = image ? image->version : 0;
    dt_image_cache_read_release(image);
    _clean(GPOINTER_TO_INT(l->data), number);
  }

  GList *alone = _marked(SHOWN " AND " ALONE
                         " AND i.id = (SELECT MIN(f.id) FROM main.images AS f"
                         "   WHERE f.film_id = i.film_id AND f.filename = i.filename)");
  for(const GList *l = alone; l; l = g_list_next(l)) _part(GPOINTER_TO_INT(l->data));

  // a version shown again by an import, or by a .xmp that was changed elsewhere
  GList *shown = _marked(SHOWN " AND NOT " ALONE);
  for(const GList *l = shown; l; l = g_list_next(l)) _hide(GPOINTER_TO_INT(l->data));

  // those whose photo left the library: their .xmp stay for the day it comes
  // back. Nothing is removed as long as a row of that file is shown
  GList *left = _marked("NOT " SHOWN " AND " ALONE
                        " AND NOT EXISTS (SELECT 1 FROM main.images AS f"
                        "   WHERE f.film_id = i.film_id AND f.filename = i.filename"
                        "     AND (f.flags & " G_STRINGIFY(HIDDEN) ") = 0)");
  for(const GList *l = left; l; l = g_list_next(l)) dt_image_remove(GPOINTER_TO_INT(l->data));

  if(shown || took || alone)
    dt_collection_update_query(darktable.collection, DT_COLLECTION_CHANGE_RELOAD,
                               DT_COLLECTION_PROP_UNDEF, NULL);
  g_list_free(left);
  g_list_free(shown);
  g_list_free(alone);
  g_list_free(took);
  return G_SOURCE_REMOVE;
}

static void _check_later(void)
{
  if(!_v.check_id) _v.check_id = g_idle_add(_check, NULL);
}

static void _removed(gpointer instance,
                     const dt_imgid_t imgid,
                     gpointer data)
{
  _check_later();
}

static void _came(gpointer instance,
                  const int id,
                  gpointer data)
{
  _v.look = TRUE;
  _check_later();
}

static void _collected(gpointer instance,
                       const dt_collection_change_t change,
                       const dt_collection_properties_t property,
                       gpointer imgs,
                       const int next,
                       gpointer data)
{
  _check_later();
}

void dt_app_versions_store_register(void (*changed)(void))
{
  _v.changed = changed;
  _v.name = _key_of(NAME);
  _v.mark = _key_of(MARK);
  if(_v.mark < 0)
  {
    // a line in a table made for it, that darktable 5.8.0 reads too. It keeps
    // the pointer
    dt_metadata_t *mark = g_new0(dt_metadata_t, 1);
    mark->tagname = g_strdup(MARK);
    mark->name = g_strdup("app version of");
    mark->internal = TRUE;
    mark->priv = TRUE;
    mark->display_order = 1000;
    dt_pthread_mutex_lock(&darktable.metadata_threadsafe);
    if(dt_metadata_add_metadata(mark)) _v.mark = mark->key;
    dt_pthread_mutex_unlock(&darktable.metadata_threadsafe);
  }

  // those deleted in the last session: nothing can bring them back now
  GList *deleted = _marked("m.value LIKE '-%' AND NOT " SHOWN);
  for(const GList *l = deleted; l; l = g_list_next(l))
  {
    dt_app_version_remove_file(GPOINTER_TO_INT(l->data), DT_DTDATA_EXT);
    dt_image_remove(GPOINTER_TO_INT(l->data));
  }
  g_list_free(deleted);

  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_IMAGE_REMOVED, _removed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_COLLECTION_CHANGED, _collected, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_IMAGE_IMPORT, _came, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_FILMROLLS_IMPORTED, _came, NULL);
  // before the folder given at the start is read: darktable would write over the
  // settings of a version with those of a photo that came since
  _v.look = TRUE;
  _check(NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
