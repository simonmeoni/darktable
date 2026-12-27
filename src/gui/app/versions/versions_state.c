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

#include "gui/app/versions/versions_state.h"
#include "common/debug.h"
#include "common/history_snapshot.h"
#include "common/image.h"
#include "common/image_cache.h"
#include "common/mipmap_cache.h"
#include "common/tags.h"
#include "control/signal.h"

#include <glib/gstdio.h>

static GList *_tags(const dt_imgid_t imgid)
{
  GList *tags = NULL;
  sqlite3_stmt *stmt;
  // clang-format off
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT t.id FROM main.tagged_images AS i"
                              " JOIN data.tags AS t ON t.id = i.tagid"
                              " WHERE i.imgid = ?1 AND (t.name LIKE 'darktable|style|%'"
                              "                         OR t.name = 'darktable|changed')",
                              -1, &stmt, NULL);
  // clang-format on
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  while(sqlite3_step(stmt) == SQLITE_ROW)
    tags = g_list_prepend(tags, GINT_TO_POINTER(sqlite3_column_int(stmt, 0)));
  sqlite3_finalize(stmt);
  return tags;
}

// NULL: the photo is not where it was
static char *_xmp_path(const dt_imgid_t imgid)
{
  char path[PATH_MAX] = { 0 };
  gboolean from_cache = FALSE;
  dt_image_full_path(imgid, path, sizeof(path), &from_cache);
  if(!g_file_test(path, G_FILE_TEST_EXISTS)) return NULL;
  dt_image_path_append_version(imgid, path, sizeof(path));
  return g_strconcat(path, ".xmp", NULL);
}

dt_app_state_t dt_app_state_read(const dt_imgid_t imgid)
{
  dt_app_state_t state = { 0 };
  dt_lock_image(imgid);
  state.settings = dt_app_state_hash(imgid);
  dt_history_snapshot_undo_create(imgid, &state.snapshot, &state.history_end);
  dt_history_hash_read(imgid, &state.hash);
  state.tags = _tags(imgid);
  const dt_image_t *image = dt_image_cache_get(imgid, 'r');
  if(image)
  {
    state.flags = image->flags & DT_IMAGE_AUTO_PRESETS_APPLIED;
    state.changed = image->change_timestamp;
    dt_image_cache_read_release(image);
  }
  char *path = _xmp_path(imgid);
  state.file = path != NULL;
  if(path) g_file_get_contents(path, &state.xmp, &state.xmp_size, NULL);
  dt_unlock_image(imgid);
  g_free(path);
  return state;
}

void dt_app_state_clear(const dt_imgid_t imgid,
                        dt_app_state_t *state)
{
  dt_history_snapshot_clear(imgid, state->snapshot);
  dt_history_hash_free(&state->hash);
  g_list_free(state->tags);
  g_free(state->xmp);
}

static void _run(const char *query,
                 const dt_imgid_t imgid)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db), query, -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  sqlite3_step(stmt);
  sqlite3_finalize(stmt);
}

static void _write_hash(const dt_imgid_t imgid,
                        const dt_history_hash_values_t *hash)
{
  _run("DELETE FROM main.history_hash WHERE imgid = ?1", imgid);
  // it frees what it writes
  dt_history_hash_values_t copy = *hash;
  copy.basic = g_memdup(hash->basic, hash->basic_len);
  copy.auto_apply = g_memdup(hash->auto_apply, hash->auto_apply_len);
  copy.current = g_memdup(hash->current, hash->current_len);
  dt_history_hash_write(imgid, &copy);
}

static void _show(const dt_imgid_t imgid)
{
  dt_mipmap_cache_remove(imgid);
  dt_image_update_final_size(imgid);
  dt_image_reset_aspect_ratio(imgid, TRUE);
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_DEVELOP_MIPMAP_UPDATED, imgid);
}

static void _write(const dt_imgid_t imgid,
                   const dt_app_state_t *state)
{
  // takes the tags of _tags() away too
  dt_history_snapshot_restore(imgid, imgid, state->snapshot, state->history_end);
  for(const GList *l = state->tags; l; l = g_list_next(l))
    dt_tag_attach(GPOINTER_TO_INT(l->data), imgid, FALSE, FALSE);
  _write_hash(imgid, &state->hash);
  dt_image_t *image = dt_image_cache_get(imgid, 'w');
  if(image)
  {
    // without it darktable adds its own modules when it opens the photo, as
    // it does to one that was never opened
    image->flags = (image->flags & ~DT_IMAGE_AUTO_PRESETS_APPLIED) | state->flags;
    image->change_timestamp = state->changed;
    dt_image_cache_write_release_info(image, DT_IMAGE_CACHE_RELAXED, "app state");
  }
  _show(imgid);
  if(!state->file)
  {
    dt_image_synch_xmp(imgid);
    return;
  }

  // the very same file, not one made again from the library: another darktable,
  // or an older one, may have written it
  char *path = _xmp_path(imgid);
  if(path && dt_image_get_xmp_mode() != DT_WRITE_XMP_NEVER)
  {
    if(state->xmp)
      g_file_set_contents(path, state->xmp, state->xmp_size, NULL);
    else
      g_unlink(path);
    // or darktable says at its start that it was changed by someone else
    _run("UPDATE main.images SET write_timestamp = STRFTIME('%s', 'now') WHERE id = ?1", imgid);
  }
  g_free(path);
}

void dt_app_state_write(const dt_imgid_t imgid,
                        const dt_app_state_t *state)
{
  dt_lock_image(imgid);
  _write(imgid, state);
  dt_unlock_image(imgid);
}

gboolean dt_app_state_replace(const dt_imgid_t imgid,
                              const dt_app_state_t *expected,
                              const dt_app_state_t *state)
{
  dt_lock_image(imgid);
  const gboolean same = dt_app_state_hash(imgid) == expected->settings;
  if(same) _write(imgid, state);
  dt_unlock_image(imgid);
  return same;
}

void dt_app_state_changed(const dt_imgid_t imgid)
{
  guint tag = 0;
  if(dt_tag_new("darktable|changed", &tag)) dt_tag_attach(tag, imgid, FALSE, FALSE);
  dt_image_cache_set_change_timestamp(imgid);
  _show(imgid);
  // not left to the queue: it would write over the file of a quick undo
  dt_lock_image(imgid);
  dt_image_write_sidecar_file(imgid);
  dt_unlock_image(imgid);
}

guint64 dt_app_state_hash(const dt_imgid_t imgid)
{
  static const char *const queries[] =
  {
    "SELECT module, operation, op_params, enabled, blendop_params, multi_priority, multi_name"
    " FROM main.history WHERE imgid = ?1"
    " AND num < (SELECT history_end FROM main.images WHERE id = ?1) ORDER BY num",
    // each step has a copy of all the shapes
    "SELECT formid, form, name, version, points, source FROM main.masks_history"
    " WHERE imgid = ?1 AND num = (SELECT MAX(num) FROM main.masks_history WHERE imgid = ?1)"
    " ORDER BY formid",
  };
  dt_hash_t hash = DT_INITHASH;
  dt_lock_image(imgid);
  for(int q = 0; q < G_N_ELEMENTS(queries); q++)
  {
    sqlite3_stmt *stmt;
    DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db), queries[q], -1, &stmt, NULL);
    DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
    while(sqlite3_step(stmt) == SQLITE_ROW)
      for(int c = 0; c < sqlite3_column_count(stmt); c++)
      {
        // numbers come as text
        const void *bytes = sqlite3_column_blob(stmt, c);
        const int size = sqlite3_column_bytes(stmt, c);
        hash = dt_hash(hash, &size, sizeof(size));
        if(bytes) hash = dt_hash(hash, bytes, size);
      }
    sqlite3_finalize(stmt);
  }
  dt_unlock_image(imgid);
  return hash;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
