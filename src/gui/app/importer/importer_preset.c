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


#include "gui/app/importer/importer_preset.h"
#include "gui/app/prereglages/prereglages.h"
#include "common/database.h"
#include "common/debug.h"
#include "common/history.h"
#include "common/history_snapshot.h"
#include "common/image_cache.h"
#include "common/iop_order.h"
#include "common/mipmap_cache.h"
#include "common/styles.h"
#include "common/tags.h"
#include "common/undo.h"
#include "common/utility.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_shell.h"
#include "gui/app/versions/versions_hand.h"
#include "gui/app/versions/versions_session.h"
#include "gui/app/versions/versions_state.h"

// all that a style changes in a photo
typedef struct _state_t
{
  guint64 settings; // see dt_app_state_hash()
  int snapshot, history_end;
  int32_t flags;
  GTimeSpan changed;
  GList *tags;
  dt_history_hash_values_t hash;
} _state_t;

typedef struct _photo_t
{
  dt_imgid_t imgid;
  _state_t before, after;
} _photo_t;

struct dt_app_preset_run_t
{
  GMutex mutex;
  GPtrArray *photos;
  int holders;       // the import, the step to undo
  gboolean recorded; // as a step to undo
  gboolean over;     // that was undone, or forgotten
};

/* ---- the state of a photo ---- */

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

static _state_t _read_state(const dt_imgid_t imgid)
{
  _state_t state = { .settings = dt_app_state_hash(imgid) };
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
  return state;
}

static void _clear_state(const dt_imgid_t imgid,
                         _state_t *state)
{
  dt_history_snapshot_clear(imgid, state->snapshot);
  dt_history_hash_free(&state->hash);
  g_list_free(state->tags);
}

static void _write_hash(const dt_imgid_t imgid,
                        const dt_history_hash_values_t *hash)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "DELETE FROM main.history_hash WHERE imgid = ?1", -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  sqlite3_step(stmt);
  sqlite3_finalize(stmt);
  // it frees what it writes
  dt_history_hash_values_t copy = *hash;
  copy.basic = g_memdup(hash->basic, hash->basic_len);
  copy.auto_apply = g_memdup(hash->auto_apply, hash->auto_apply_len);
  copy.current = g_memdup(hash->current, hash->current_len);
  dt_history_hash_write(imgid, &copy);
}

static void _restore(const dt_imgid_t imgid,
                     const _state_t *state)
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
    dt_image_cache_write_release_info(image, DT_IMAGE_CACHE_SAFE, "app preset");
  }
}

static void _show(const dt_imgid_t imgid)
{
  dt_mipmap_cache_remove(imgid);
  dt_image_update_final_size(imgid);
  dt_image_reset_aspect_ratio(imgid, TRUE);
  dt_image_synch_xmp(imgid);
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_DEVELOP_MIPMAP_UPDATED, imgid);
}

static void _reload_open(void)
{
  dt_dev_reload_history_items(darktable.develop);
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_DEVELOP_HISTORY_INVALIDATED);
  dt_app_photo_changed();
}

/* ---- the step to undo ---- */

static void _pop(gpointer user_data,
                 const dt_undo_type_t type,
                 const dt_undo_data_t data,
                 const dt_undo_action_t action,
                 GList **imgs)
{
  dt_app_preset_run_t *run = data;
  g_mutex_lock(&run->mutex);
  run->over = action == DT_ACTION_UNDO;
  // the photos are not added to imgs: that would date their last change to now
  for(guint i = 0; i < run->photos->len; i++)
  {
    const _photo_t *photo = g_ptr_array_index(run->photos, i);
    if(!dt_image_exists(photo->imgid)) continue;
    const _state_t *from = action == DT_ACTION_UNDO ? &photo->after : &photo->before;
    const _state_t *to = action == DT_ACTION_UNDO ? &photo->before : &photo->after;
    const gboolean open = dt_app_hand_is_open(photo->imgid);
    if(open)
    {
      // the photo view has a copy of its settings, and writes it later. The
      // preset may have been undone there already, by its own step
      dt_dev_write_history(darktable.develop);
      const guint64 now = dt_app_state_hash(photo->imgid);
      if(now != from->settings)
      {
        if(now != to->settings)
          dt_app_message("1 photo a été modifiée depuis : elle reste comme elle est", FALSE, NULL, NULL, NULL);
        continue;
      }
    }
    _restore(photo->imgid, to);
    _show(photo->imgid);
    if(open) _reload_open();
  }
  g_mutex_unlock(&run->mutex);
}

static void _photo_free(gpointer data)
{
  _photo_t *photo = data;
  _clear_state(photo->imgid, &photo->before);
  _clear_state(photo->imgid, &photo->after);
  g_free(photo);
}

static void _release(dt_app_preset_run_t *run,
                     const gboolean step)
{
  g_mutex_lock(&run->mutex);
  if(step) run->over = TRUE;
  const gboolean last = --run->holders == 0;
  g_mutex_unlock(&run->mutex);
  if(!last) return;
  g_ptr_array_free(run->photos, TRUE);
  g_mutex_clear(&run->mutex);
  g_free(run);
}

static void _step_free(gpointer data)
{
  _release(data, TRUE);
}

void dt_app_preset_forget(dt_app_preset_run_t *run)
{
  if(run) _release(run, FALSE);
}

void dt_app_preset_record(dt_app_preset_run_t *run)
{
  if(!run) return;
  g_mutex_lock(&run->mutex);
  const gboolean record = !run->recorded && run->photos->len;
  if(record)
  {
    run->recorded = TRUE;
    run->holders++;
  }
  g_mutex_unlock(&run->mutex);
  // not with the mutex: undo locks its own first
  if(record) dt_undo_record(darktable.undo, NULL, DT_UNDO_LT_HISTORY, run, _pop, _step_free);
}

/* ---- the style ---- */

static gint _by_operation(gconstpointer a,
                          gconstpointer b)
{
  const dt_style_item_t *ia = a, *ib = b;
  const int order = g_strcmp0(ia->operation, ib->operation);
  return order ? order : ia->multi_priority - ib->multi_priority;
}

// what dt_styles_apply_to_image() does, that cannot do it without its step to
// undo: common/styles.c, _styles_apply_to_image_ext()
static void _apply(const char *style,
                   const dt_imgid_t imgid)
{
  dt_develop_t dev = { 0 };
  dt_dev_init(&dev, FALSE);
  dev.iop = dt_iop_load_modules_ext(&dev, TRUE);
  dev.image_storage.id = imgid;

  // a photo that a kill leaves with a part of the style would be kept so
  dt_database_start_transaction(darktable.db);
  GList *order = dt_styles_module_order_list(style);
  if(order)
  {
    GList *own = dt_ioppr_get_iop_order_list(imgid, FALSE);
    GList *instances = dt_ioppr_extract_multi_instances_list(own);
    if(instances) order = dt_ioppr_merge_multi_instance_iop_order_list(order, instances);
    dt_ioppr_write_iop_order_list(order, imgid);
    g_list_free_full(order, g_free);
    g_list_free_full(own, g_free);
    g_list_free_full(instances, g_free);
  }
  dt_dev_read_history_ext(&dev, imgid, TRUE);
  dt_dev_pop_history_items_ext(&dev, dev.history_end);

  GList *items = g_list_sort(dt_styles_get_item_list(style, FALSE, NO_IMGID, TRUE), _by_operation);
  for(GList *l = items; l; l = g_list_next(l))
  {
    // the first instance has no name of its own, see dt_iop_get_instance_name()
    dt_style_item_t *item = l->data;
    if(item->multi_priority > 0 || item->multi_name_hand_edited) continue;
    g_free(item->multi_name);
    item->multi_name = g_strdup("");
  }
  GList *used = NULL;
  dt_ioppr_update_for_style_items(&dev, items, FALSE);
  for(GList *l = items; l; l = g_list_next(l))
    dt_styles_apply_style_item(&dev, l->data, &used, FALSE);
  g_list_free_full(items, dt_style_item_free);
  g_list_free(used);
  dt_dev_write_history_ext(&dev, imgid);

  guint tag = 0;
  char *name = dt_util_localize_segmented_name(style, FALSE);
  char *text = g_strconcat("darktable|style|", name, NULL);
  if(dt_tag_new(text, &tag)) dt_tag_attach(tag, imgid, FALSE, FALSE);
  g_free(text);
  g_free(name);
  if(dt_tag_new("darktable|changed", &tag)) dt_tag_attach(tag, imgid, FALSE, FALSE);
  dt_image_cache_set_change_timestamp(imgid);
  dt_database_release_transaction(darktable.db);
  dt_dev_cleanup(&dev);
}

static gboolean _put_style(const dt_imgid_t imgid,
                           gpointer data)
{
  _apply(data, imgid);
  return TRUE;
}

gboolean dt_app_preset_apply(dt_app_preset_run_t **run,
                             const char *style,
                             const dt_imgid_t imgid)
{
  gboolean done = TRUE;
  if(g_str_has_prefix(style, DT_APP_PRESET_OWN))
    dt_app_preset_apply_named(run, style + strlen(DT_APP_PRESET_OWN), imgid, &done);
  else if(dt_styles_exists(style))
    dt_app_preset_apply_with(run, imgid, _put_style, NULL, (gpointer)style);
  return done;
}

typedef struct _open_t
{
  _photo_t *photo;
  gboolean (*put)(const dt_imgid_t imgid,
                  gpointer data);
  gboolean (*put_open)(gpointer data);
  gpointer data;
  gboolean done;
} _open_t;

static gboolean _write_open(gpointer data)
{
  _open_t *open = data;
  const dt_imgid_t imgid = open->photo->imgid;
  dt_app_session_flush();
  open->photo->before = _read_state(imgid);
  if(open->put_open)
    open->done = open->put_open(open->data);
  else
  {
    // in the library, between two moments of the photo view
    dt_undo_start_group(darktable.undo, DT_UNDO_HISTORY);
    dt_dev_undo_start_record(darktable.develop);
    open->done = open->put(imgid, open->data);
    if(open->done) _reload_open();
    dt_dev_undo_end_record(darktable.develop);
    dt_undo_end_group(darktable.undo);
  }
  if(!open->done)
  {
    _clear_state(imgid, &open->photo->before);
    // the panel was not ready, or the photo cannot be read
    return !open->put_open;
  }
  dt_dev_write_history(darktable.develop);
  dt_app_state_changed(imgid);
  open->photo->after = _read_state(imgid);
  return TRUE;
}

static gboolean _write_given(_photo_t *photo,
                             gboolean (*put)(const dt_imgid_t imgid,
                                             gpointer data),
                             gpointer data)
{
  photo->before = _read_state(photo->imgid);
  if(!put(photo->imgid, data))
  {
    _clear_state(photo->imgid, &photo->before);
    return FALSE;
  }
  photo->after = _read_state(photo->imgid);
  _show(photo->imgid);
  return TRUE;
}

gboolean dt_app_preset_apply_with(dt_app_preset_run_t **run,
                                  const dt_imgid_t imgid,
                                  gboolean (*put)(const dt_imgid_t imgid,
                                                  gpointer data),
                                  gboolean (*put_open)(gpointer data),
                                  gpointer data)
{
  _photo_t *photo = g_new0(_photo_t, 1);
  photo->imgid = imgid;
  _open_t open = { photo, put, put_open, data, FALSE };
  if(dt_app_hand_wait(imgid, _write_open, &open) == DT_APP_HAND_GIVEN)
  {
    open.done = _write_given(photo, put, data);
    dt_app_hand_back(imgid);
  }
  if(!open.done)
  {
    g_free(photo);
    return FALSE;
  }

  if(*run)
  {
    // these photos make another step
    g_mutex_lock(&(*run)->mutex);
    const gboolean over = (*run)->over;
    g_mutex_unlock(&(*run)->mutex);
    if(over)
    {
      _release(*run, FALSE);
      *run = NULL;
    }
  }
  if(!*run)
  {
    *run = g_new0(dt_app_preset_run_t, 1);
    g_mutex_init(&(*run)->mutex);
    (*run)->photos = g_ptr_array_new_with_free_func(_photo_free);
    (*run)->holders = 1;
  }
  g_mutex_lock(&(*run)->mutex);
  g_ptr_array_add((*run)->photos, photo);
  g_mutex_unlock(&(*run)->mutex);
  return TRUE;
}

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
