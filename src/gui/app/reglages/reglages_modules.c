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

#include "gui/app/reglages/reglages_modules.h"

#include "common/colorspaces.h"
#include "common/illuminants.h"
#include "common/image.h"
#include "common/iop_order.h"
#include "develop/blend.h"
#include "control/control.h"
#include "develop/develop.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_module.h"
#include "gui/app/masques/masques.h"
#include "gui/gtk.h"

#include <math.h>
#include <string.h>

static struct
{
  gboolean editing;
  gboolean recorded;
  gboolean preview_held;
  gboolean negative; // the same for the conversion of a negative
  guint32 written; // parts whose controls in darktable are to be updated
} _m;

/* ---- parameters ---- */

static void *_place(const dt_iop_module_so_t *so,
                    const void *params,
                    const dt_app_field_t *f)
{
  float *base = so->get_p(params, f->name);
  if(!base)
  {
    dt_print(DT_DEBUG_ALWAYS, "[app] module %s has no parameter %s", so->op, f->name);
    return NULL;
  }
  // int, enum, gboolean and float all take four bytes
  return base + f->index;
}

void dt_app_part_to_params(const dt_app_part_t part,
                           const dt_app_settings_t *s,
                           const dt_app_camera_t *camera,
                           const dt_iop_module_so_t *so,
                           dt_iop_params_t *params)
{
  dt_app_field_t f[DT_APP_FIELDS];
  const int n = dt_app_part_encode(part, s, camera, f);
  for(int i = 0; i < n; i++)
  {
    void *place = _place(so, params, &f[i]);
    if(!place) continue;
    if(f[i].integer)
      *(int *)place = (int)f[i].value;
    else
      *(float *)place = (float)f[i].value;
  }
}

gboolean dt_app_part_from_params(const dt_app_part_t part,
                                 const dt_iop_module_so_t *so,
                                 const dt_iop_params_t *params,
                                 const dt_app_camera_t *camera,
                                 dt_app_settings_t *s)
{
  dt_app_field_t f[DT_APP_FIELDS];
  // only for the names
  const int n = dt_app_part_encode(part, s, camera, f);
  for(int i = 0; i < n; i++)
  {
    const void *place = _place(so, params, &f[i]);
    if(!place) return FALSE;
    f[i].value = f[i].integer ? *(const int *)place : *(const float *)place;
  }
  return dt_app_part_decode(part, f, camera, s);
}

/* ---- instances ---- */

static gboolean _is_part(const dt_iop_module_t *module,
                         const dt_app_part_t part)
{
  const dt_app_part_info_t *info = dt_app_part_info(part);
  return dt_iop_module_is(module, info->op)
         && (info->name ? !g_strcmp0(module->multi_name, info->name) : module->multi_priority == 0);
}

dt_iop_module_t *dt_app_part_module(const dt_app_part_t part)
{
  if(!dt_app_in_darkroom()) return NULL;
  for(const GList *l = darktable.develop->iop; l; l = g_list_next(l))
    if(_is_part(l->data, part)) return l->data;
  return NULL;
}

// several of ours of one module: always in the same order, whatever the one
// that was used first, so that the same settings give the same photo
static void _put_in_order(dt_iop_module_t *module,
                          dt_iop_module_t *base,
                          const dt_app_part_t part)
{
  dt_develop_t *dev = darktable.develop;
  const char *op = dt_app_part_info(part)->op;
  for(int p = part - 1; p >= 0; p--)
  {
    dt_iop_module_t *before = strcmp(dt_app_part_info(p)->op, op) ? NULL : dt_app_part_module(p);
    if(before)
    {
      dt_ioppr_move_iop_after(dev, module, before);
      return;
    }
  }
  for(int p = part + 1; p < DT_APP_PARTS; p++)
  {
    dt_iop_module_t *after = strcmp(dt_app_part_info(p)->op, op) ? NULL : dt_app_part_module(p);
    if(after)
    {
      dt_ioppr_move_iop_before(dev, module, after);
      return;
    }
  }
  dt_ioppr_move_iop_after(dev, module, base);
}

// as dt_iop_gui_duplicate() does, without giving it the focus nor opening it
static dt_iop_module_t *_make(const dt_app_part_t part)
{
  dt_develop_t *dev = darktable.develop;
  const dt_app_part_info_t *info = dt_app_part_info(part);
  dt_iop_module_t *base = dt_app_module(info->op);
  if(!base || !info->name) return NULL;

  // darktable needs the first instance in the history before another one
  dt_dev_add_history_item(dev, base, FALSE);

  DT_ENTER_GUI_UPDATE();
  dt_iop_module_t *module = dt_dev_module_duplicate_ext(dev, base, FALSE);
  DT_LEAVE_GUI_UPDATE();
  if(!module) return NULL;
  _put_in_order(module, base, part);

  g_strlcpy(module->multi_name, info->name, sizeof(module->multi_name));
  dt_app_negative_order(dev);
  // or darktable would replace the name by the one of a preset
  module->multi_name_hand_edited = TRUE;

  dt_iop_gui_init(module);
  dt_iop_gui_set_expander(module);
  dt_iop_gui_set_expanded(module, FALSE, FALSE);
  dt_iop_reload_defaults(module);
  dt_iop_gui_update_blending(module);
  module->enabled = FALSE;
  dt_dev_reorder_gui_module_list(dev);
  dt_dev_pixelpipe_rebuild(dev);
  dt_dev_modulegroups_update_visibility(dev);
  return module;
}

/* ---- white balance ---- */

// it cannot be switched off on a raw. With the eye closed, the camera's
// balance takes its place, and ours waits in three parameters of our color
// balance that do nothing there, as it is off itself: this way it stays in the
// history, in the file and in the copies
static const char *const _kept_name[3] = { "shadows_weight", "white_fulcrum",
                                           "highlights_weight" };
static const float _kept_scale[3] = { 0.25f, 1.0f, 0.25f }; // 0 to 3 for the weights

static void _keep_balance(const dt_iop_module_t *module,
                          dt_iop_params_t *params,
                          const dt_app_photo_settings_t *p,
                          const gboolean keep)
{
  double m[3];
  dt_app_wb_multipliers(&p->camera, p->s.v[DT_APP_SET_TEMPERATURE], p->s.v[DT_APP_SET_TINT], m);
  for(int c = 0; c < 3; c++)
  {
    float *place = module->so->get_p(params, _kept_name[c]);
    const float *neutral = module->so->get_p(module->default_params, _kept_name[c]);
    if(place && neutral) *place = keep ? m[c] * _kept_scale[c] : *neutral;
  }
}

static gboolean _kept_balance(const dt_iop_module_t *module,
                              double m[3])
{
  gboolean kept = FALSE;
  for(int c = 0; c < 3; c++)
  {
    const float *place = module->so->get_p(module->params, _kept_name[c]);
    const float *neutral = module->so->get_p(module->default_params, _kept_name[c]);
    if(!place || !neutral) return FALSE;
    kept |= *place != *neutral;
    m[c] = *place / _kept_scale[c];
  }
  return kept && !module->enabled;
}

static void _read_camera(dt_app_camera_t *camera)
{
  dt_develop_t *dev = darktable.develop;
  dt_image_t *img = &dev->image_storage;
  double xyz_to_cam[4][3] = { { 0.0 } }, cam_to_xyz[3][4] = { { 0.0 } };
  const gboolean known = dt_image_is_matrix_correction_supported(img)
    && dt_colorspaces_conversion_matrices_xyz(img->adobe_XYZ_to_CAM, img->d65_color_matrix,
                                              xyz_to_cam, cam_to_xyz);
  double shot[3] = { 1.0, 1.0, 1.0 };
  if(dev->chroma.as_shot[0] > 0.0 && dev->chroma.as_shot[1] > 0.0 && dev->chroma.as_shot[2] > 0.0)
    for(int c = 0; c < 3; c++) shot[c] = dev->chroma.as_shot[c];
  dt_app_camera_init(camera, known ? (const double (*)[3])xyz_to_cam : NULL, shot);
  dt_app_negative_camera(dev, camera);
}

/* ---- read ---- */

static int _times_in_history(const dt_iop_module_t *module,
                             gboolean *changed)
{
  int times = 0, i = 0;
  const dt_dev_history_item_t *first = NULL;
  const dt_develop_t *dev = darktable.develop;
  *changed = FALSE;
  for(const GList *l = dev->history; l && i < dev->history_end; l = g_list_next(l), i++)
  {
    const dt_dev_history_item_t *item = l->data;
    if(item->module != module) continue;
    if(!first) first = item;
    *changed = memcmp(first->params, item->params, module->params_size) != 0;
    times++;
  }
  return times;
}

static gboolean _is_changed(const dt_iop_module_t *module,
                            const char *name)
{
  const float *value = module->so->get_p(module->params, name);
  const float *usual = module->so->get_p(module->default_params, name);
  return value && usual && fabsf(*value - *usual) > 1e-3f * MAX(1.0f, fabsf(*usual));
}

// a tone mapper has a contrast of its own, not zero as it comes: only other
// values than its defaults count
static gboolean _tone_mapped_by_hand(void)
{
  static const char *const curves[][2] =
  {
    { "sigmoid", "middle_grey_contrast" },
    { "sigmoid", "contrast_skewness" },
    { "filmicrgb", "contrast" },
    { "filmicrgb", "black_point_source" },
    { "filmicrgb", "white_point_source" },
    { "filmicrgb", "latitude" },
    { "filmicrgb", "balance" },
    { "agx", "curve_contrast_around_pivot" },
  };
  for(const GList *l = darktable.develop->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *module = l->data;
    if(!module->enabled) continue;
    if(dt_iop_module_is(module, "basecurve")
       && memcmp(module->params, module->default_params, module->params_size))
      return TRUE;
    for(int i = 0; i < G_N_ELEMENTS(curves); i++)
      if(dt_iop_module_is(module, curves[i][0]) && _is_changed(module, curves[i][1])) return TRUE;
  }
  return FALSE;
}

// the color calibration takes the light of the photo as the camera saw it,
// until another one is chosen there
static gboolean _balanced_by_hand(void)
{
  for(const GList *l = darktable.develop->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *module = l->data;
    if(!module->enabled || !dt_iop_module_is(module, "channelmixerrgb")) continue;
    const int *light = module->so->get_p(module->params, "illuminant");
    const int *usual = module->so->get_p(module->default_params, "illuminant");
    if(!light || !usual) continue;
    // a second one that only mixes colors leaves the light alone
    if(module->multi_priority > 0 && *light == DT_ILLUMINANT_PIPE) continue;
    if(*light != *usual) return TRUE;
    // of these two, x and y are found again by the module itself
    if(*light == DT_ILLUMINANT_PIPE || *light == DT_ILLUMINANT_CAMERA) continue;
    if(_is_changed(module, "x") || _is_changed(module, "y")) return TRUE;
  }
  return FALSE;
}

// does an instance that is not ours do what this part does?
static gboolean _done_elsewhere(const dt_app_part_t part,
                                const dt_app_camera_t *camera)
{
  const dt_app_part_info_t *info = dt_app_part_info(part);
  if(part == DT_APP_PART_WHITE_BALANCE && _balanced_by_hand()) return TRUE;
  // the color calibration of darktable does more than this one: see above
  if(!info->name || part == DT_APP_PART_WARMTH) return FALSE;
  if(part == DT_APP_PART_CONTRAST && _tone_mapped_by_hand()) return TRUE;
  dt_app_settings_t neutral;
  dt_app_settings_neutral(&neutral, camera);
  for(const GList *l = darktable.develop->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *module = l->data;
    if(!module->enabled || !dt_iop_module_is(module, info->op)) continue;
    if(dt_app_masques_is_ours(module)) continue;
    gboolean ours = FALSE;
    for(int p = 0; p < DT_APP_PARTS && !ours; p++) ours = _is_part(module, p);
    if(ours) continue;
    if(part == DT_APP_PART_EXPOSURE && module->multi_priority == 0)
    {
      // darktable gives every raw some exposure: only a later change counts
      gboolean changed;
      _times_in_history(module, &changed);
      if(changed) return TRUE;
      continue;
    }
    dt_app_field_t f[DT_APP_FIELDS];
    const int n = dt_app_part_encode(part, &neutral, camera, f);
    for(int i = 0; i < n; i++)
    {
      const void *place = _place(module->so, module->params, &f[i]);
      if(place && fabs((f[i].integer ? *(const int *)place : *(const float *)place) - f[i].value)
                  > 1e-4)
        return TRUE;
    }
  }
  return FALSE;
}

/* ---- the preview waits ---- */

// these take a measure of the photo from the preview, the full image waits for
// it (dt_dev_sync_pixelpipe_hash())
static gboolean _preview_is_needed(const dt_develop_t *dev)
{
  static const char *const waiting[] = { "hazeremoval", "colorreconstruct", "globaltonemap",
                                         "levels" };
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *module = l->data;
    if(!module->enabled) continue;
    for(int i = 0; i < G_N_ELEMENTS(waiting); i++)
      if(dt_iop_module_is(module, waiting[i])) return TRUE;
  }
  return FALSE;
}

void dt_app_preview_hold(void)
{
  dt_develop_t *dev = darktable.develop;
  if(!dt_app_in_darkroom() || _preview_is_needed(dev)) return;
  dt_dev_pixelpipe_t *pipe = dev->preview_pipe;
  // a busy one ends its run, and is not started again by us
  if(!pipe || pipe->loading || dt_pthread_mutex_trylock(&pipe->mutex)) return;
  if(pipe->status == DT_DEV_PIXELPIPE_DIRTY)
  {
    // what changed stays noted in pipe->changed for its next run
    pipe->status = DT_DEV_PIXELPIPE_VALID;
    pipe->input_timestamp = dev->timestamp;
    _m.preview_held = TRUE;
  }
  dt_pthread_mutex_unlock(&pipe->mutex);
}

void dt_app_preview_release(void)
{
  if(!_m.preview_held) return;
  _m.preview_held = FALSE;
  if(!dt_app_in_darkroom()) return;
  dt_dev_invalidate_preview(darktable.develop);
  dt_control_queue_redraw_center();
}

gboolean dt_app_photo_settings_read(dt_app_photo_settings_t *p)
{
  if(!dt_app_in_darkroom()) return FALSE;
  memset(p, 0, sizeof(*p));
  p->imgid = darktable.develop->image_storage.id;
  _read_camera(&p->camera);
  dt_app_settings_neutral(&p->s, &p->camera);
  dt_app_negative_read(darktable.develop, &p->negative);

  gboolean on[DT_APP_GROUPS] = { FALSE }, off_part[DT_APP_PARTS] = { FALSE };
  for(int part = 0; part < DT_APP_PARTS; part++)
  {
    const dt_app_group_t group = dt_app_part_info(part)->group;
    p->elsewhere[part] = _done_elsewhere(part, &p->camera);
    const dt_iop_module_t *module = dt_app_part_module(part);
    if(!module) continue;
    if(part == DT_APP_PART_LENS && !module->enabled)
    {
      // never used: its parameters say all the same what it would do
      gboolean changed;
      if(!_times_in_history(module, &changed)) continue;
    }
    if(part == DT_APP_PART_WHITE_BALANCE && !module->enabled) continue;

    if(!dt_app_part_from_params(part, module->so, module->params, &p->camera, &p->s))
      p->elsewhere[part] = TRUE;
    double kept[3];
    if(part == DT_APP_PART_COLOR && !p->camera.positive && _kept_balance(module, kept))
    {
      dt_app_wb_sliders(&p->camera, kept, &p->s.v[DT_APP_SET_TEMPERATURE],
                        &p->s.v[DT_APP_SET_TINT]);
      for(int i = DT_APP_SET_TEMPERATURE; i <= DT_APP_SET_TINT; i++)
      {
        const dt_app_setting_info_t *info = dt_app_setting_info(i);
        const double near = round(p->s.v[i] / info->step) * info->step;
        if(fabs(p->s.v[i] - near) < 0.01 * info->step) p->s.v[i] = near;
        p->s.v[i] = CLAMP(p->s.v[i], info->min, info->max);
      }
      off_part[part] = TRUE;
    }
    if(dt_app_part_is_neutral(part, &p->s, &p->camera)) continue;
    if(module->enabled)
      on[group] = TRUE;
    else
      off_part[part] = TRUE;
  }
  for(int part = 0; part < DT_APP_PARTS; part++)
  {
    if(!off_part[part]) continue;
    const dt_app_group_t group = dt_app_part_info(part)->group;
    // one module of a section switched off by hand in darktable
    if(on[group] || group == DT_APP_GROUP_PROFILE)
      p->elsewhere[part] = TRUE;
    else
      p->off[group] = TRUE;
  }
  // they show on the same two sliders
  if(p->elsewhere[DT_APP_PART_WARMTH]) p->elsewhere[DT_APP_PART_WHITE_BALANCE] = TRUE;
  return TRUE;
}

/* ---- write ---- */

guint32 dt_app_group_parts(const dt_app_group_t group)
{
  guint32 parts = 0;
  for(int part = 0; part < DT_APP_PARTS; part++)
    if(dt_app_part_info(part)->group == group) parts |= DT_APP_PART_BIT(part);
  return parts;
}

// only before a real change: an undo step that does nothing looks broken
static void _record(void)
{
  if(!_m.recorded) dt_dev_undo_start_record(darktable.develop);
  _m.recorded = TRUE;
}

static gboolean _write_part(const dt_app_photo_settings_t *p,
                            const dt_app_part_t part)
{
  const gboolean neutral = dt_app_part_is_neutral(part, &p->s, &p->camera);
  const gboolean off = p->off[dt_app_part_info(part)->group];
  const gboolean keep = part == DT_APP_PART_COLOR && off
    && !dt_app_part_is_neutral(DT_APP_PART_WHITE_BALANCE, &p->s, &p->camera);

  dt_iop_module_t *module = dt_app_part_module(part);
  if(!module)
  {
    // the hues of a grading without strength are worth keeping too
    dt_app_settings_t untouched;
    dt_app_settings_neutral(&untouched, &p->camera);
    const gboolean hues = part == DT_APP_PART_GRADING
      && memcmp(&untouched.v[DT_APP_SET_GRADE_HUE], &p->s.v[DT_APP_SET_GRADE_HUE],
                3 * sizeof(double));
    if(neutral && !keep && !hues) return FALSE;
    _record();
    module = _make(part);
    if(!module) return FALSE;
  }

  dt_iop_params_t *params = malloc(module->params_size);
  memcpy(params, module->params, module->params_size);
  gboolean enabled = !neutral && !off;
  if(part == DT_APP_PART_WHITE_BALANCE && !enabled)
  {
    memcpy(params, module->default_params, module->params_size);
    enabled = module->default_enabled;
  }
  else
  {
    if(part == DT_APP_PART_LENS)
    {
      // until this is said, the module takes its own defaults for ours
      gboolean *set = module->so->get_p(params, "has_been_set");
      if(!*set) memcpy(params, module->default_params, module->params_size);
      *set = TRUE;
    }
    dt_app_part_to_params(part, &p->s, &p->camera, module->so, params);
  }
  if(part == DT_APP_PART_COLOR) _keep_balance(module, params, p, keep);

  const gboolean changed = enabled != module->enabled
    || memcmp(params, module->params, module->params_size);
  if(changed)
  {
    _record();
    memcpy(module->params, params, module->params_size);
    if(enabled != module->enabled)
    {
      module->enabled = enabled;
      DT_ENTER_GUI_UPDATE();
      dt_iop_gui_set_enable_button(module);
      DT_LEAVE_GUI_UPDATE();
    }
    dt_dev_add_history_item(darktable.develop, module, FALSE);
    _m.written |= DT_APP_PART_BIT(part);
  }
  free(params);
  return changed;
}

static gboolean _write_negative(const dt_app_photo_settings_t *p)
{
  dt_develop_t *dev = darktable.develop;
  if(!dt_app_negative_differs(dev, &p->negative)) return FALSE;
  _record();
  if(dt_app_negative_needs_place(dev, &p->negative)) _make(DT_APP_PART_WARMTH);
  dt_app_negative_write(dev, &p->negative);
  _m.negative = TRUE;
  // a balance goes aside, or comes back
  _m.written |= DT_APP_PART_BIT(DT_APP_PART_WHITE_BALANCE) | DT_APP_PART_BIT(DT_APP_PART_WARMTH)
                | DT_APP_PART_BIT(DT_APP_PART_COLOR);
  return TRUE;
}

gboolean dt_app_photo_settings_write(const dt_app_photo_settings_t *p,
                                     guint32 parts)
{
  if(!dt_app_in_darkroom() || p->imgid != darktable.develop->image_storage.id) return FALSE;
  const gboolean alone = !_m.editing;
  if(alone) dt_app_edit_begin();
  gboolean changed = parts & DT_APP_NEGATIVE_BIT && _write_negative(p);
  if(parts & DT_APP_PART_BIT(DT_APP_PART_WHITE_BALANCE))
    parts |= DT_APP_PART_BIT(DT_APP_PART_WARMTH);
  for(int part = 0; part < DT_APP_PARTS; part++)
    if(parts & DT_APP_PART_BIT(part)) changed |= _write_part(p, part);
  // the photo was converted in darktable: ours were made before that
  if(changed && !dt_app_negative_in_order(darktable.develop))
  {
    _record();
    dt_app_negative_order(darktable.develop);
  }
  if(alone) dt_app_edit_end();
  return changed;
}

void dt_app_edit_begin(void)
{
  if(_m.editing || !darktable.develop) return;
  _m.editing = TRUE;
  _m.recorded = FALSE;
  _m.written = 0;
  _m.negative = FALSE;
}

void dt_app_edit_end(void)
{
  if(!_m.editing) return;
  // the controls of darktable follow once, not at every move of the hand
  for(int part = 0; part < DT_APP_PARTS; part++)
  {
    dt_iop_module_t *module =
      _m.written & DT_APP_PART_BIT(part) ? dt_app_part_module(part) : NULL;
    if(module) dt_iop_gui_update(module);
  }
  dt_iop_module_t *converter = _m.negative ? dt_app_module("negadoctor") : NULL;
  if(converter) dt_iop_gui_update(converter);
  _m.editing = FALSE;
  if(_m.recorded) dt_dev_undo_end_record(darktable.develop);
}

gboolean dt_app_editing(void)
{
  return _m.editing;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
