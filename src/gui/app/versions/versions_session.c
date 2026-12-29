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

#include "gui/app/versions/versions_session.h"
#include "common/history.h"
#include "common/history_snapshot.h"
#include "common/undo.h"
#include "control/control.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "develop/masks.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_module.h"
#include "gui/app/masques/masques.h"
#include "gui/app/masques/masques_modules.h"
#include "gui/app/reglages/reglages_panel.h"
#include "gui/app/versions/versions_calc.h"
#include "gui/app/versions/versions_state.h"

#include <string.h>

#define MAX_STEPS 50

typedef struct _step_t
{
  char *label;
  dt_hash_t hash;
  int snapshot, history_end;
  dt_app_moment_t moment;
} _step_t;

typedef struct _photo_t
{
  dt_imgid_t imgid;
  GPtrArray *steps; // the oldest first
  int current;
} _photo_t;

static struct
{
  GHashTable *photos;
  char *next_label;
  guint look_id;
  void (*changed)(void);
} _n;

static void _step_free(_photo_t *photo,
                       const guint i)
{
  _step_t *step = g_ptr_array_index(photo->steps, i);
  dt_history_snapshot_clear(photo->imgid, step->snapshot);
  g_free(step->label);
  g_free(step);
  g_ptr_array_remove_index(photo->steps, i);
}

static _photo_t *_open_photo(void)
{
  return dt_app_in_darkroom()
    ? g_hash_table_lookup(_n.photos, GINT_TO_POINTER(darktable.develop->image_storage.id)) : NULL;
}

/* ---- what the photo is like now ---- */

static gboolean _is_one_of(const dt_iop_module_t *module,
                           const char *const *ops)
{
  for(; *ops; ops++)
    if(dt_iop_module_is(module, *ops)) return TRUE;
  return FALSE;
}

static gboolean _is_ours(const dt_iop_module_t *module)
{
  for(int part = 0; part < DT_APP_PARTS; part++)
    if(dt_app_part_module(part) == module) return TRUE;
  return FALSE;
}

static dt_app_moment_t _moment(void)
{
  static const char *const frame[] = { "crop", "ashift", "flip", "clipping", "enlargecanvas",
                                       "rotatepixels", NULL };
  static const char *const retouch[] = { "retouch", "spots", NULL };
  dt_app_moment_t m = { 0 };
  dt_app_photo_settings_t p;
  if(dt_app_photo_settings_read(&p))
  {
    m.s = p.s;
    m.camera = p.camera;
    memcpy(m.off, p.off, sizeof(m.off));
  }
  m.frame = m.retouch = m.masks = m.skin = m.others = DT_INITHASH;
  const dt_iop_module_t *skin = dt_app_skin_module();
  dt_develop_t *dev = darktable.develop;
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *module = l->data;
    if(!module->enabled) continue;
    if(dt_iop_module_is(module, "negadoctor"))
    {
      m.negative = dt_hash(DT_INITHASH, module->params, module->params_size);
      continue;
    }
    const gboolean ours = _is_ours(module);
    guint64 *hash = _is_one_of(module, frame) ? &m.frame
      : _is_one_of(module, retouch) ? &m.retouch
      : module == skin ? &m.skin
      : dt_app_masques_is_ours(module) ? &m.masks : &m.others;
    if(!ours) *hash = dt_hash(*hash, module->params, module->params_size);
    *hash = dt_hash(*hash, module->op, strlen(module->op));
    // a mask on one of ours too
    if(module->flags() & IOP_FLAGS_SUPPORTS_BLENDING)
    {
      *hash = dt_hash(*hash, module->blend_params, sizeof(dt_develop_blend_params_t));
      *hash = dt_masks_group_hash_ext(*hash, dt_masks_get_from_id(dev, module->blend_params->mask_id),
                                      dev->forms);
    }
  }
  m.spots = dt_app_module_shapes("retouch") + dt_app_module_shapes("spots");
  GList *masks = dt_app_masks_list();
  m.mask_count = g_list_length(masks);
  dt_app_masks_free(masks);
  return m;
}

// dt_app_history_hash() has the numbers of the modules too: darktable may give
// them others when it puts a state back
static dt_hash_t _hash(void)
{
  dt_develop_t *dev = darktable.develop;
  dt_hash_t hash = DT_INITHASH;
  const GList *forms = NULL;
  int i = 0;
  dt_pthread_mutex_lock(&dev->history_mutex);
  for(const GList *l = dev->history; l && i < dev->history_end; l = g_list_next(l), i++)
  {
    const dt_dev_history_item_t *item = l->data;
    hash = dt_hash(hash, item->op_name, strlen(item->op_name) + 1);
    hash = dt_hash(hash, item->multi_name, strlen(item->multi_name) + 1);
    hash = dt_hash(hash, &item->enabled, sizeof(item->enabled));
    hash = dt_hash(hash, item->params, item->module->params_size);
    hash = dt_hash(hash, item->blend_params, sizeof(dt_develop_blend_params_t));
    if(item->forms) forms = item->forms;
  }
  for(const GList *l = forms; l; l = g_list_next(l))
    hash = dt_masks_group_hash_ext(hash, l->data, (GList *)forms);
  dt_pthread_mutex_unlock(&dev->history_mutex);
  return i ? hash : 0;
}

/* ---- the steps ---- */

void dt_app_session_flush(void)
{
  if(!dt_app_in_darkroom()) return;
  dt_app_reglages_end();
  dt_dev_write_history(darktable.develop);
}

static dt_hash_t _asked_hash;

void dt_app_shell_photo_asked(void)
{
  _asked_hash = dt_app_in_darkroom() ? _hash() : 0;
}

void dt_app_shell_photo_leaves(void)
{
  if(!dt_app_shell_active() || !dt_app_in_darkroom()) return;
  dt_app_reglages_end();
  // only then: the library may have been changed meanwhile, by a paste for one
  if(_hash() != _asked_hash) dt_dev_write_history(darktable.develop);
}

static void _add_step(_photo_t *photo,
                      const dt_hash_t hash)
{
  const _step_t *before =
    photo->current >= 0 ? g_ptr_array_index(photo->steps, photo->current) : NULL;
  _step_t *step = g_new0(_step_t, 1);
  step->hash = hash;
  step->moment = _moment();
  dt_dev_write_history(darktable.develop);
  dt_history_snapshot_undo_create(photo->imgid, &step->snapshot, &step->history_end);
  step->label = _n.next_label ? _n.next_label
    : g_strdup(before ? dt_app_moment_label(&before->moment, &step->moment) : "À l’ouverture");
  _n.next_label = NULL;
  if(photo->steps->len == MAX_STEPS) _step_free(photo, 0);
  g_ptr_array_add(photo->steps, step);
  photo->current = photo->steps->len - 1;
}

static void _photo_free(gpointer data)
{
  _photo_t *photo = data;
  while(photo->steps->len) _step_free(photo, photo->steps->len - 1);
  g_ptr_array_free(photo->steps, TRUE);
  g_free(photo);
}

static gboolean _look(gpointer data)
{
  // a hand on a slider: the step is not over
  if(dt_app_editing()) return G_SOURCE_CONTINUE;
  _n.look_id = 0;
  const dt_hash_t hash = dt_app_in_darkroom() ? _hash() : 0;
  if(!hash) return G_SOURCE_REMOVE;
  _photo_t *photo = _open_photo();
  if(!photo)
  {
    photo = g_new0(_photo_t, 1);
    photo->imgid = darktable.develop->image_storage.id;
    photo->steps = g_ptr_array_new();
    photo->current = -1;
    g_hash_table_insert(_n.photos, GINT_TO_POINTER(photo->imgid), photo);
    // a name left by a step of the photo before
    g_clear_pointer(&_n.next_label, g_free);
  }
  // undo and redo come back to a state that is known
  int found = -1;
  for(int i = photo->steps->len - 1; i >= 0 && found < 0; i--)
    if(((_step_t *)g_ptr_array_index(photo->steps, i))->hash == hash) found = i;
  if(found >= 0 && found == photo->current)
  {
    g_clear_pointer(&_n.next_label, g_free);
    return G_SOURCE_REMOVE;
  }
  // a paste, or a version, that gives a state seen before is a step all the same
  if(found >= 0 && !_n.next_label)
    photo->current = found;
  else
    _add_step(photo, hash);
  if(_n.changed) _n.changed();
  return G_SOURCE_REMOVE;
}

static void _look_later(void)
{
  if(!_n.look_id) _n.look_id = g_timeout_add(60, _look, NULL);
}

static void _something_changed(gpointer instance,
                               gpointer data)
{
  if(dt_app_shell_active()) _look_later();
}

void dt_app_session_label(const char *text)
{
  g_free(_n.next_label);
  _n.next_label = g_strdup(text);
}

dt_app_session_step_t dt_app_session_step(const int number,
                                          const char **label)
{
  const _photo_t *photo = _open_photo();
  const int i = photo ? (int)photo->steps->len - 1 - number : -1;
  if(i < 0) return DT_APP_SESSION_NONE;
  *label = ((_step_t *)g_ptr_array_index(photo->steps, i))->label;
  return i == photo->current ? DT_APP_SESSION_CURRENT : DT_APP_SESSION_OTHER;
}

/* ---- going back ---- */

void dt_app_session_restore(const dt_imgid_t from,
                            const int snapshot,
                            const int history_end,
                            const char *label)
{
  if(!dt_app_in_darkroom()) return;
  dt_develop_t *dev = darktable.develop;
  const dt_imgid_t imgid = dev->image_storage.id;
  dt_app_shape_cancel();
  dt_app_reglages_end();
  // without a group, what was done half a second before is undone with it
  dt_undo_start_group(darktable.undo, DT_UNDO_HISTORY);
  dt_dev_undo_start_record(dev);
  // as an undo of darktable does it (libs/history.c, _pop_undo())
  dt_dev_pixelpipe_stop_and_lock_all(dev);
  dt_dev_write_history(dev);
  if(dt_is_valid_imgid(from))
  {
    dt_history_snapshot_restore(from, imgid, snapshot, history_end);
    dt_dev_reload_history_items(dev);
  }
  else
    // reads it again too, with the first modules of darktable
    dt_history_delete_on_image_ext(imgid, FALSE, TRUE);
  dt_dev_write_history(dev);
  dt_dev_pixelpipe_rebuild(dev);
  dt_ioppr_resync_modules_order(dev);
  dt_dev_pixelpipe_unlock_all(dev);
  dt_dev_modulegroups_set(dev, dt_dev_modulegroups_get(dev));
  if(label) dt_app_session_label(label);
  dt_dev_undo_end_record(dev);
  dt_undo_end_group(darktable.undo);
  dt_app_state_changed(imgid);
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_DEVELOP_HISTORY_INVALIDATED);
  dt_dev_invalidate_all(dev);
  dt_control_queue_redraw_center();
  dt_app_photo_changed();
}

void dt_app_session_go(const int number)
{
  _photo_t *photo = _open_photo();
  const int i = photo ? (int)photo->steps->len - 1 - number : -1;
  if(i < 0 || i == photo->current) return;
  const _step_t *step = g_ptr_array_index(photo->steps, i);
  dt_app_session_restore(photo->imgid, step->snapshot, step->history_end, NULL);
  photo->current = i;
  if(_n.changed) _n.changed();
}

static void _photo_removed(gpointer instance,
                           const dt_imgid_t imgid,
                           gpointer data)
{
  g_hash_table_remove(_n.photos, GINT_TO_POINTER(imgid));
}

void dt_app_session_register(void (*changed)(void))
{
  _n.changed = changed;
  _n.photos = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, _photo_free);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_HISTORY_CHANGE, _something_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_HISTORY_INVALIDATED, _something_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_IMAGE_CHANGED, _something_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_INITIALIZE, _something_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_IMAGE_REMOVED, _photo_removed, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
