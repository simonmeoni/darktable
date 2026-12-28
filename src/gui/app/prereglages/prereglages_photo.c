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

#include "gui/app/prereglages/prereglages_photo.h"

#include "common/image.h"
#include "common/iop_order.h"
#include "common/undo.h"
#include "control/control.h"
#include "control/jobs.h"
#include "control/signal.h"
#include "develop/frame.h"
#include "develop/masks.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_shell.h"
#include "gui/app/prereglages/prereglages_apply.h"
#include "gui/app/reglages/reglages_modules.h"
#include "gui/app/reglages/reglages_panel.h"
#include "views/view.h"

#include <math.h>
#include <string.h>

// a photo that takes longer to show than this does not hold the slider back
#define PATIENCE_MS 400

/* ---- what is on a photo ---- */

// a module as it was before the preset: to the last bit, whatever our sliders
// can say of it
typedef struct _saved_t
{
  gboolean there, enabled;
  dt_iop_params_t *params;
} _saved_t;

// never changed once made: the steps to undo share it
typedef struct _applied_t
{
  int holders;
  dt_app_preset_t *preset;
  double amount;
  dt_app_settings_t base;
  struct _before_t *before;
} _applied_t;

typedef struct _before_t
{
  int holders;
  guint32 parts;
  _saved_t saved[DT_APP_PARTS];
} _before_t;

static struct
{
  GHashTable *applied; // imgid -> _applied_t
  GHashTable *left;    // imgid -> the history it was left with, uint64_t
  gboolean moving;
  double wanted;       // the intensity asked for, not written yet
  gboolean late;
  gint64 asked;        // when the photo now computed was asked for, 0: none
} _p;

/* under the pointer, see the end of this file */

typedef struct _look_t
{
  int number;
  gint64 start;
  dt_app_preset_t *preset;
  dt_develop_t *dev;
  dt_frame_t *frame;
  dt_view_context_t context;
} _look_t;

static struct
{
  int number;        // of the last one asked for
  dt_app_preset_t *preset;
  _look_t *running;  // one at a time
  _look_t *shown;
  gboolean kept;     // it was chosen: until the photo itself has it
  double ms;
  GMutex mutex;      // the develop of the one that runs, that is freed elsewhere
} _l;

static void _look_away(void)
{
  _l.kept = FALSE;
  dt_app_photo_preset_preview(NULL);
}

static void _before_unref(_before_t *before)
{
  if(!before || --before->holders) return;
  for(int i = 0; i < DT_APP_PARTS; i++) free(before->saved[i].params);
  g_free(before);
}

static _applied_t *_ref(_applied_t *applied)
{
  if(applied) applied->holders++;
  return applied;
}

static void _unref(gpointer data)
{
  _applied_t *applied = data;
  if(!applied || --applied->holders) return;
  dt_app_preset_unref(applied->preset);
  _before_unref(applied->before);
  g_free(applied);
}

static _applied_t *_get(const dt_imgid_t imgid)
{
  return g_hash_table_lookup(_p.applied, GINT_TO_POINTER(imgid));
}

// takes applied
static void _put(const dt_imgid_t imgid,
                 _applied_t *applied)
{
  if(applied)
    g_hash_table_replace(_p.applied, GINT_TO_POINTER(imgid), applied);
  else
    g_hash_table_remove(_p.applied, GINT_TO_POINTER(imgid));
}

const dt_app_preset_t *dt_app_photo_preset(double *amount)
{
  if(!dt_app_in_darkroom()) return NULL;
  const _applied_t *applied = _get(darktable.develop->image_storage.id);
  if(applied && amount) *amount = _p.late ? _p.wanted : applied->amount;
  return applied ? applied->preset : NULL;
}

/* ---- the step to undo ----

   the history is recorded by darktable; the name in the panel goes with it, in
   the same group. Its kind is one that darktable never looks into. */

typedef struct _step_t
{
  dt_imgid_t imgid;
  _applied_t *other; // what the panel has after an undo, then after a redo...
} _step_t;

static void _step_pop(gpointer user_data,
                      const dt_undo_type_t type,
                      const dt_undo_data_t data,
                      const dt_undo_action_t action,
                      GList **imgs)
{
  _step_t *step = data;
  _applied_t *now = _ref(_get(step->imgid));
  _put(step->imgid, step->other);
  step->other = now;
}

static void _step_free(gpointer data)
{
  _step_t *step = data;
  _unref(step->other);
  g_free(step);
}

static void _begin(void)
{
  dt_app_reglages_end();
  const dt_imgid_t imgid = darktable.develop->image_storage.id;
  dt_undo_start_group(darktable.undo, DT_UNDO_HISTORY);
  dt_dev_undo_start_record(darktable.develop);
  _step_t *step = g_new0(_step_t, 1);
  step->imgid = imgid;
  step->other = _ref(_get(imgid));
  dt_undo_record(darktable.undo, NULL, DT_UNDO_MASK, step, _step_pop, _step_free);
  dt_app_edit_begin();
}

static void _end(void)
{
  dt_app_edit_end();
  dt_dev_undo_end_record(darktable.develop);
  dt_undo_end_group(darktable.undo);
  dt_app_refresh();
}

/* ---- write ---- */

// temperature and tint are in two parts, by turns
static guint32 _parts_of(const dt_app_translation_t *t)
{
  const guint32 parts = dt_app_translation_parts(t);
  return parts & DT_APP_PART_BIT(DT_APP_PART_WHITE_BALANCE)
    ? parts | DT_APP_PART_BIT(DT_APP_PART_WARMTH) : parts;
}

static _before_t *_save(const guint32 parts)
{
  _before_t *before = g_new0(_before_t, 1);
  before->holders = 1;
  before->parts = parts;
  for(int part = 0; part < DT_APP_PARTS; part++)
  {
    const dt_iop_module_t *module =
      parts & DT_APP_PART_BIT(part) ? dt_app_part_module(part) : NULL;
    if(!module) continue;
    _saved_t *saved = &before->saved[part];
    saved->there = TRUE;
    saved->enabled = module->enabled;
    saved->params = malloc(module->params_size);
    memcpy(saved->params, module->params, module->params_size);
  }
  return before;
}

static void _restore_part(const dt_app_part_t part,
                          const _saved_t *saved)
{
  dt_iop_module_t *module = dt_app_part_module(part);
  if(!module) return;
  // a module made for the preset stays in the history, switched off
  const dt_iop_params_t *params = saved->there ? saved->params : module->default_params;
  const gboolean enabled = saved->there && saved->enabled;
  if(enabled == module->enabled && !memcmp(params, module->params, module->params_size)) return;
  memcpy(module->params, params, module->params_size);
  if(enabled != module->enabled)
  {
    module->enabled = enabled;
    DT_ENTER_GUI_UPDATE();
    dt_iop_gui_set_enable_button(module);
    DT_LEAVE_GUI_UPDATE();
  }
  dt_dev_add_history_item(darktable.develop, module, FALSE);
  dt_iop_gui_update(module);
}

static gboolean _has(const dt_app_translation_t *t,
                     const dt_app_setting_t setting)
{
  return t->has[setting];
}

// did a person move, since, a slider that shares a module with the preset?
static gboolean _others_moved(const dt_app_translation_t *t,
                              const dt_app_part_t part,
                              const dt_app_settings_t *base,
                              const dt_app_settings_t *now)
{
  for(int i = 0; i < DT_APP_SETTINGS; i++)
    if(dt_app_setting_part(i) == part && !_has(t, i) && fabs(base->v[i] - now->v[i]) > 1e-3)
      return TRUE;
  for(int i = 0; i < DT_APP_CURVES; i++)
    if(dt_app_curve_part(i) == part && !t->has_curve[i]
       && memcmp(&base->curve[i], &now->curve[i], sizeof(dt_app_curve_t)))
      return TRUE;
  return FALSE;
}

static void _write(const _applied_t *applied,
                   const double amount)
{
  dt_app_photo_settings_t p;
  if(!dt_app_photo_settings_read(&p)) return;
  const dt_app_translation_t *t = applied->preset->t;
  guint32 parts = _parts_of(t);
  // at 0 the modules are put back as they were, those of a section that the
  // preset had to show again too
  guint32 back = 0;
  if(amount <= 0.0)
    for(int part = 0; part < DT_APP_PARTS; part++)
      if((applied->before->parts & DT_APP_PART_BIT(part))
         && !_others_moved(t, part, &applied->base, &p.s))
        back |= DT_APP_PART_BIT(part);
  parts &= ~back;

  dt_app_settings_t mixed;
  dt_app_translation_mix(t, amount, &applied->base, &p.camera, &mixed);
  // only what the preset holds: the rest may have changed since
  for(int i = 0; i < DT_APP_SETTINGS; i++)
    if(t->has[i]) p.s.v[i] = mixed.v[i];
  for(int i = 0; i < DT_APP_CURVES; i++)
    if(t->has_curve[i]) p.s.curve[i] = mixed.curve[i];
  for(int g = 0; g < DT_APP_GROUPS; g++)
  {
    const guint32 all = dt_app_group_parts(g);
    if(!p.off[g] || !(parts & all)) continue;
    p.off[g] = FALSE;
    parts |= all & ~back;
  }
  dt_app_photo_settings_write(&p, parts);
  for(int part = 0; part < DT_APP_PARTS; part++)
    if(back & DT_APP_PART_BIT(part)) _restore_part(part, &applied->before->saved[part]);
}

static _applied_t *_with_amount(const _applied_t *applied,
                                const double amount)
{
  _applied_t *other = g_new0(_applied_t, 1);
  *other = *applied;
  other->holders = 1;
  other->amount = amount;
  other->before->holders++;
  dt_app_preset_ref(other->preset);
  return other;
}

gboolean dt_app_photo_preset_apply(dt_app_preset_t *preset)
{
  dt_app_photo_preset_end();
  _l.kept = FALSE;
  if(preset != _l.preset) _look_away();
  dt_app_photo_settings_t p;
  if(!dt_app_photo_settings_read(&p)) return FALSE;
  const uint64_t before = dt_app_history_hash();
  _begin();
  _applied_t *old = _get(p.imgid);
  if(old)
  {
    _write(old, 0.0);
    dt_app_photo_settings_read(&p);
  }
  guint32 parts = _parts_of(preset->t);
  for(int g = 0; g < DT_APP_GROUPS; g++)
  {
    const guint32 all = dt_app_group_parts(g);
    if(p.off[g] && (parts & all)) parts |= all;
  }
  _applied_t *applied = g_new0(_applied_t, 1);
  applied->holders = 1;
  applied->preset = dt_app_preset_ref(preset);
  applied->amount = 100.0;
  applied->base = p.s;
  applied->before = _save(parts);
  _write(applied, 100.0);
  _put(p.imgid, applied);
  _end();
  // what is drawn is the result: no way back to the photo as it was between
  if(_l.shown && before != dt_app_history_hash()) _l.kept = TRUE;
  else _look_away();
  return TRUE;
}

void dt_app_photo_preset_remove(void)
{
  dt_app_photo_preset_end();
  if(!dt_app_in_darkroom()) return;
  const dt_imgid_t imgid = darktable.develop->image_storage.id;
  _applied_t *applied = _get(imgid);
  if(!applied) return;
  _begin();
  _write(applied, 0.0);
  _put(imgid, NULL);
  _end();
}

/* ---- the intensity ---- */

static void _write_wanted(void)
{
  const dt_imgid_t imgid = darktable.develop->image_storage.id;
  const _applied_t *applied = _get(imgid);
  _p.late = FALSE;
  if(!applied || applied->amount == _p.wanted) return;
  _applied_t *other = _with_amount(applied, _p.wanted);
  const uint64_t before = dt_app_history_hash();
  _write(other, _p.wanted);
  _put(imgid, other);
  if(before == dt_app_history_hash()) return;
  _p.asked = g_get_monotonic_time();
  dt_app_preview_hold();
}

void dt_app_photo_preset_move(const double amount)
{
  if(!dt_app_photo_preset(NULL)) return;
  _look_away();
  if(!_p.moving) _begin();
  _p.moving = TRUE;
  _p.wanted = amount;
  _p.late = TRUE;
  // as the sliders of the settings: one photo at a time, or none would be seen
  if(!_p.asked || g_get_monotonic_time() - _p.asked > PATIENCE_MS * 1000) _write_wanted();
}

void dt_app_photo_preset_end(void)
{
  if(!_p.moving) return;
  if(_p.late) _write_wanted();
  _p.moving = FALSE;
  _p.asked = 0;
  _end();
  dt_app_preview_release();
}

static void _shown(gpointer instance,
                   gpointer data)
{
  if(_l.kept) _look_away();
  if(!_p.asked) return;
  _p.asked = 0;
  if(_p.moving && _p.late) _write_wanted();
}

/* ---- the photo comes and goes ---- */

void dt_app_photo_preset_leave(void)
{
  dt_app_photo_preset_end();
  _look_away();
}

// the history a photo has when another one is asked for is not known in time:
// it is noted at each change
static void _note_history(gpointer instance,
                          gpointer data)
{
  if(!dt_app_in_darkroom()) return;
  const dt_imgid_t imgid = darktable.develop->image_storage.id;
  if(!_get(imgid)) return;
  uint64_t *hash = g_new(uint64_t, 1);
  *hash = dt_app_history_hash();
  g_hash_table_replace(_p.left, GINT_TO_POINTER(imgid), hash);
}

void dt_app_photo_preset_photo_changed(void)
{
  static dt_imgid_t shown = NO_IMGID;
  if(!dt_app_in_darkroom()) return;
  const dt_imgid_t imgid = darktable.develop->image_storage.id;
  if(imgid == shown) return;
  shown = imgid;
  _look_away();
  _p.asked = 0;
  // the app forgets the history of the last photo, the names go with it
  dt_undo_clear(darktable.undo, DT_UNDO_MASK);
  // changed from the grid since: what was before the preset is not known now
  const uint64_t *hash = g_hash_table_lookup(_p.left, GINT_TO_POINTER(imgid));
  if(_get(imgid) && (!hash || *hash != dt_app_history_hash())) _put(imgid, NULL);
}

void dt_app_photo_preset_init(void)
{
  _p.applied = g_hash_table_new_full(NULL, NULL, NULL, _unref);
  _p.left = g_hash_table_new_full(NULL, NULL, NULL, g_free);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_UI_PIPE_FINISHED, _shown, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_HISTORY_CHANGE, _note_history, NULL);
}

/* ---- under the pointer ----

   the photo is developed a second time, in a develop of its own that is copied
   from the one in memory: the library is not read and nothing goes back. */

static void _dev_free(dt_develop_t *dev)
{
  if(!dev) return;
  dt_dev_cleanup(dev);
  free(dev);
}

static void _look_free(gpointer data)
{
  _look_t *look = data;
  if(!look) return;
  dt_frame_unref(look->frame);
  _dev_free(look->dev);
  dt_app_preset_unref(look->preset);
  g_free(look);
}

static dt_iop_module_t *_twin(const dt_develop_t *dev,
                              const dt_iop_module_t *module)
{
  for(const GList *l = module ? dev->iop : NULL; l; l = g_list_next(l))
  {
    dt_iop_module_t *other = l->data;
    if(other->so == module->so && other->instance == module->instance
       && other->multi_priority == module->multi_priority)
      return other;
  }
  return NULL;
}

// the look has no preview pipe to take the light of the haze from: that module
// then says so on screen, for a pipe of this type only. Nothing else in it
// reads the type
static dt_dev_pixelpipe_type_t _begin_quiet(dt_dev_pixelpipe_iop_t *piece)
{
  const dt_dev_pixelpipe_type_t type = piece->pipe->type;
  piece->pipe->type &= ~DT_DEV_PIXELPIPE_IMAGE;
  return type;
}

static void _process_quiet(dt_iop_module_t *self,
                           dt_dev_pixelpipe_iop_t *piece,
                           const void *const in,
                           void *const out,
                           const dt_iop_roi_t *const roi_in,
                           const dt_iop_roi_t *const roi_out)
{
  const dt_dev_pixelpipe_type_t type = _begin_quiet(piece);
  self->so->process(self, piece, in, out, roi_in, roi_out);
  piece->pipe->type = type;
}

#ifdef HAVE_OPENCL
static int _process_cl_quiet(dt_iop_module_t *self,
                             dt_dev_pixelpipe_iop_t *piece,
                             cl_mem in,
                             cl_mem out,
                             const dt_iop_roi_t *const roi_in,
                             const dt_iop_roi_t *const roi_out)
{
  const dt_dev_pixelpipe_type_t type = _begin_quiet(piece);
  const int error = self->so->process_cl(self, piece, in, out, roi_in, roi_out);
  piece->pipe->type = type;
  return error;
}
#endif

// as develop.c does for a pinned photo
static dt_develop_t *_copy_develop(void)
{
  dt_develop_t *from = darktable.develop;
  dt_develop_t *dev = malloc(sizeof(dt_develop_t));
  // it wants its pipes, not the widgets
  dt_dev_init(dev, TRUE);
  dev->gui_attached = FALSE;
  dev->image_storage = from->image_storage;
  dev->requested_id = from->image_storage.id;

  dt_pthread_mutex_lock(&from->history_mutex);
  for(const GList *l = from->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *module = l->data;
    dt_iop_module_t *copy = calloc(1, sizeof(dt_iop_module_t));
    if(dt_iop_load_module_by_so(copy, module->so, dev))
    {
      free(copy);
      continue;
    }
    if(dt_iop_module_is(copy, "hazeremoval"))
    {
      copy->process = _process_quiet;
#ifdef HAVE_OPENCL
      if(copy->process_cl) copy->process_cl = _process_cl_quiet;
#endif
    }
    copy->instance = module->instance;
    copy->enabled = module->enabled;
    copy->iop_order = module->iop_order;
    copy->multi_priority = module->multi_priority;
    copy->multi_name_hand_edited = module->multi_name_hand_edited;
    g_strlcpy(copy->multi_name, module->multi_name, sizeof(copy->multi_name));
    copy->hide_enable_button = module->hide_enable_button;
    // what a module takes from the photo when it opens
    copy->default_enabled = module->default_enabled;
    memcpy(copy->default_params, module->default_params, module->params_size);
    memcpy(copy->params, module->params, module->params_size);
    memcpy(copy->blend_params, module->blend_params, sizeof(dt_develop_blend_params_t));
    dev->iop = g_list_append(dev->iop, copy);
  }
  dev->iop_instance = from->iop_instance;
  dev->iop_order_version = from->iop_order_version;
  dev->iop_order_list = dt_ioppr_iop_order_copy_deep(from->iop_order_list);
  dev->forms = dt_masks_dup_forms_deep(from->forms, NULL);
  dev->history = dt_history_duplicate(from->history);
  dev->history_end = from->history_end;
  for(GList *l = dev->history; l; l = g_list_next(l))
  {
    dt_dev_history_item_t *item = l->data;
    item->module = _twin(dev, item->module);
  }
  dev->chroma = from->chroma;
  dev->chroma.temperature = _twin(dev, from->chroma.temperature);
  dev->chroma.adaptation = _twin(dev, from->chroma.adaptation);
  dt_pthread_mutex_unlock(&from->history_mutex);

  dt_dev_pixelpipe_t *pipe = dev->full.pipe;
  dev->full = from->full;
  dev->full.dev = dev;
  dev->full.pipe = pipe;
  pipe->type |= DT_DEV_PIXELPIPE_IMAGE;
  dt_colorspaces_get_display_output(DT_COLORSPACE_DISPLAY, &pipe->output);
  pipe->loading = TRUE;
  pipe->status = DT_DEV_PIXELPIPE_DIRTY;
  return dev;
}

static void _start_look(void);

static gboolean _looked(gpointer data)
{
  _look_t *look = data;
  _l.running = NULL;
  if(look->number == _l.number && look->frame)
  {
    _l.shown = look;
    _l.ms = (g_get_monotonic_time() - look->start) / 1000.0;
    dt_app_canvas_redraw();
  }
  else _look_free(look);
  _start_look();
  return G_SOURCE_REMOVE;
}

static int32_t _look_run(dt_job_t *job)
{
  _look_t *look = *(_look_t **)dt_control_job_get_params(job);
  if(look->number == g_atomic_int_get(&_l.number))
  {
    dt_app_translation_put(look->dev, look->preset->t, 100.0);
    dt_dev_process_image_job(look->dev, &look->dev->full, look->dev->full.pipe, -1,
                             DT_DEVICE_NONE);
    look->frame = dt_dev_pixelpipe_frame(look->dev->full.pipe);
  }
  g_mutex_lock(&_l.mutex);
  dt_develop_t *dev = look->dev;
  look->dev = NULL;
  g_mutex_unlock(&_l.mutex);
  _dev_free(dev);
  g_idle_add(_looked, look);
  return 0;
}

static void _start_look(void)
{
  if(!_l.preset || _l.running || _l.shown || !dt_app_in_darkroom()) return;
  const dt_develop_t *dev = darktable.develop;
  if(!dev->full.pipe || dev->full.pipe->loading) return;
  _look_t *look = g_new0(_look_t, 1);
  look->number = _l.number;
  look->start = g_get_monotonic_time();
  look->preset = dt_app_preset_ref(_l.preset);
  look->context = dt_view_get_context_hash();
  look->dev = _copy_develop();
  _l.running = look;
  dt_job_t *job = dt_control_job_create(&_look_run, "app preset preview");
  _look_t **params = g_new(_look_t *, 1);
  *params = look;
  dt_control_job_set_params(job, params, g_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_FG, job);
}

void dt_app_photo_preset_preview(dt_app_preset_t *preset)
{
  if(preset == _l.preset || (_l.kept && !preset)) return;
  _l.kept = FALSE;
  g_atomic_int_inc(&_l.number);
  if(_l.running)
  {
    // it is of no use any more: let it end soon
    g_mutex_lock(&_l.mutex);
    dt_develop_t *dev = _l.running->dev;
    if(dev)
    {
      dev->gui_leaving = TRUE;
      dt_dev_pixelpipe_set_shutdown(dev->full.pipe, DT_DEV_PIXELPIPE_STOP_NODES);
    }
    g_mutex_unlock(&_l.mutex);
  }
  if(_l.shown) dt_app_canvas_redraw();
  _look_free(_l.shown);
  _l.shown = NULL;
  dt_app_preset_unref(_l.preset);
  _l.preset = dt_app_preset_ref(preset);
  _start_look();
}

void dt_app_photo_preset_draw(cairo_t *cr,
                              const int width,
                              const int height)
{
  if(!_l.shown || !_l.shown->frame || _l.shown->context != dt_view_get_context_hash()) return;
  cairo_save(cr);
  dt_gui_gtk_set_source_rgb(cr, DT_GUI_COLOR_DARKROOM_BG);
  cairo_paint(cr);
  dt_view_paint_surface(cr, width, height, &darktable.develop->full, DT_WINDOW_MAIN,
                        _l.shown->frame);
  cairo_restore(cr);
}

gboolean dt_app_photo_preset_is_kept(void)
{
  return _l.kept;
}

const char *dt_app_photo_preset_drawn(double *ms)
{
  if(ms) *ms = _l.ms;
  return _l.shown ? _l.shown->preset->name : NULL;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
