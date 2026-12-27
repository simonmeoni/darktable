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

#include "gui/app/recadrer/recadrer_modules.h"

#include "common/image.h"
#include "develop/develop.h"
#include "develop/imageop.h"
#include "develop/pixelpipe_hb.h"
#include "gui/app/app_module.h"
#include "gui/app/app_shell.h"

#include <math.h>
#include <string.h>

static struct
{
  gboolean recorded;
  guint32 written;
  // darktable's crop while its own frame is asleep
  dt_iop_module_t *crop;
  __typeof__(((dt_iop_module_t *)0)->gui_focus) gui_focus;
  __typeof__(((dt_iop_module_t *)0)->gui_post_expose) gui_post_expose;
  __typeof__(((dt_iop_module_t *)0)->mouse_moved) mouse_moved;
  __typeof__(((dt_iop_module_t *)0)->button_pressed) button_pressed;
  __typeof__(((dt_iop_module_t *)0)->button_released) button_released;

  dt_imgid_t chosen_imgid;
  dt_app_frame_t chosen, fitted; // by the person, and the last one made from it
  double chosen_aspect;
} _m;

static const char *const _ops[] = { "ashift", "flip", "crop" };

/* ---- parameters by their names: their structures are private ---- */

static float _get_float(const dt_iop_module_t *module,
                        const void *params,
                        const char *name)
{
  const float *value = module->so->get_p(params, name);
  return value ? *value : 0.0f;
}

static int _get_int(const dt_iop_module_t *module,
                    const void *params,
                    const char *name)
{
  const int *value = module->so->get_p(params, name);
  return value ? *value : 0;
}

static void _set_float(const dt_iop_module_t *module,
                       void *params,
                       const char *name,
                       const double value)
{
  float *p = module->so->get_p(params, name);
  if(p) *p = value;
}

static void _set_int(const dt_iop_module_t *module,
                     void *params,
                     const char *name,
                     const int value)
{
  int *p = module->so->get_p(params, name);
  if(p) *p = value;
}

static dt_app_warp_t _warp(const dt_iop_module_t *ashift,
                           const void *p)
{
  const gboolean model = _get_int(ashift, p, "mode") != 0;
  return (dt_app_warp_t)
  {
    .rotation = _get_float(ashift, p, "rotation"),
    .vertical = _get_float(ashift, p, "lensshift_v"),
    .horizontal = _get_float(ashift, p, "lensshift_h"),
    .shear = _get_float(ashift, p, "shear"),
    // iop/ashift.c, commit_params()
    .focal = model ? _get_float(ashift, p, "f_length") * _get_float(ashift, p, "crop_factor")
                   : 28.0f,
    .compression = model ? _get_float(ashift, p, "orthocorr") : 0.0f,
    .aspect = model ? _get_float(ashift, p, "aspect") : 1.0f,
    .cut = _get_int(ashift, p, "cropmode"),
  };
}

/* ---- sizes ---- */

// what enters and leaves a module in a pipe, FALSE when it is not there. The
// nodes are freed by the thread of the pipe when a module is added or removed
// (dt_dev_pixelpipe_change()): they are read under the same lock, and copied
static gboolean _sizes(dt_dev_pixelpipe_t *pipe,
                       dt_iop_module_t *module,
                       dt_iop_roi_t *in,
                       dt_iop_roi_t *out)
{
  dt_develop_t *dev = darktable.develop;
  if(!pipe || !module) return FALSE;
  dt_pthread_mutex_lock(&dev->history_mutex);
  const dt_dev_pixelpipe_iop_t *piece = dt_dev_distort_get_iop_pipe(dev, pipe, module);
  if(piece)
  {
    *in = piece->buf_in;
    *out = piece->buf_out;
  }
  dt_pthread_mutex_unlock(&dev->history_mutex);
  return piece != NULL;
}

// of the photo that enters a module, in the full size of the file
static void _size_before(dt_iop_module_t *module,
                         double *width,
                         double *height)
{
  dt_develop_t *dev = darktable.develop;
  dt_iop_roi_t in, out;
  if(_sizes(dev->full.pipe, module, &in, &out) && in.width > 0 && in.height > 0)
  {
    *width = in.width;
    *height = in.height;
    return;
  }
  *width = MAX(1, dev->image_storage.p_width);
  *height = MAX(1, dev->image_storage.p_height);
}

// of what the frame is cut in. From the parameters: the pipe of a photo that
// has just come knows no size yet
static double _aspect(const dt_app_geometry_t *g)
{
  dt_iop_module_t *ashift = dt_app_module("ashift");
  double width, height;
  _size_before(ashift, &width, &height);
  double aspect = width / height;
  if(g->warped)
  {
    const void *p = ashift->params;
    dt_app_warp_t w = _warp(ashift, p);
    w.cut = DT_APP_CUT_NONE;
    double box[4];
    aspect = dt_app_warp_box(width, height, &w, box);
    // the box in place, that may be of another tool
    const double across = _get_float(ashift, p, "cr") - _get_float(ashift, p, "cl");
    const double down = _get_float(ashift, p, "cb") - _get_float(ashift, p, "ct");
    if(across > 0.0 && down > 0.0) aspect *= across / down;
  }
  return g->orientation & ORIENTATION_SWAP_XY ? 1.0 / aspect : aspect;
}

void dt_app_geometry_measure(dt_app_geometry_t *g)
{
  if(dt_app_module("ashift") && g->imgid == darktable.develop->image_storage.id)
    g->aspect = _aspect(g);
}

/* ---- read ---- */

gboolean dt_app_geometry_read(dt_app_geometry_t *g)
{
  dt_iop_module_t *ashift = dt_app_module("ashift"), *flip = dt_app_module("flip");
  dt_iop_module_t *crop = dt_app_module("crop");
  if(!ashift || !flip || !crop) return FALSE;
  memset(g, 0, sizeof(*g));
  g->imgid = darktable.develop->image_storage.id;
  g->straight = dt_image_orientation(&darktable.develop->image_storage);
  const int orientation = _get_int(flip, flip->params, "orientation");
  g->orientation = !flip->enabled ? ORIENTATION_NONE
                   : orientation == ORIENTATION_NULL ? g->straight : orientation;

  if(ashift->enabled)
  {
    const void *p = ashift->params;
    const dt_app_warp_t w = _warp(ashift, p);
    dt_app_tilt_from_module(w.rotation, w.vertical, w.horizontal, g->orientation, &g->tilt);
    g->warped = TRUE;
    g->elsewhere = _get_int(ashift, p, "mode") != 0 || w.shear != 0.0f
      || w.cut != DT_APP_CUT_PROPORTIONS || fabs(g->tilt.angle) > 15.0
      || fabs(g->tilt.vertical) > 100.0 || fabs(g->tilt.horizontal) > 100.0;
  }
  g->aspect = _aspect(g);

  g->frame = dt_app_frame_biggest(0.0);
  if(crop->enabled)
  {
    const double x0 = CLAMP(_get_float(crop, crop->params, "cx"), 0.0f, 1.0f);
    const double y0 = CLAMP(_get_float(crop, crop->params, "cy"), 0.0f, 1.0f);
    const double x1 = CLAMP(_get_float(crop, crop->params, "cw"), x0, 1.0);
    const double y1 = CLAMP(_get_float(crop, crop->params, "ch"), y0, 1.0);
    g->frame = (dt_app_frame_t){ x0, y0, x1 - x0, y1 - y0 };
    dt_app_format_from_module(_get_int(crop, crop->params, "ratio_d"),
                              _get_int(crop, crop->params, "ratio_n"), g->aspect, &g->format,
                              &g->turned);
  }
  return TRUE;
}

gboolean dt_app_geometry_is_mirrored(const dt_app_geometry_t *g)
{
  int turns = 0;
  for(int bits = g->orientation ^ g->straight; bits; bits >>= 1) turns += bits & 1;
  return turns & 1;
}

void dt_app_geometry_reset(dt_app_geometry_t *g)
{
  memset(&g->tilt, 0, sizeof(g->tilt));
  g->orientation = g->straight;
  g->frame = dt_app_frame_biggest(0.0);
  g->format = DT_APP_FORMAT_FREE;
  g->turned = g->warped = g->elsewhere = FALSE;
  g->aspect = _aspect(g);
}

/* ---- write ---- */

static gboolean _write(dt_iop_module_t *module,
                       void *params,
                       const gboolean enabled,
                       const int index)
{
  const gboolean changed = enabled != module->enabled
    || (enabled && memcmp(params, module->params, module->params_size));
  if(changed)
  {
    if(!_m.recorded) dt_dev_undo_start_record(darktable.develop);
    _m.recorded = TRUE;
    memcpy(module->params, params, module->params_size);
    if(enabled != module->enabled)
    {
      module->enabled = enabled;
      DT_ENTER_GUI_UPDATE();
      dt_iop_gui_set_enable_button(module);
      DT_LEAVE_GUI_UPDATE();
    }
    dt_dev_add_history_item(darktable.develop, module, FALSE);
    _m.written |= 1u << index;
  }
  free(params);
  return changed;
}

static void *_defaults(const dt_iop_module_t *module)
{
  void *params = malloc(module->params_size);
  memcpy(params, module->default_params, module->params_size);
  return params;
}

static gboolean _write_tilt(dt_app_geometry_t *g)
{
  dt_iop_module_t *module = dt_app_module("ashift");
  void *params = _defaults(module);
  if(g->warped)
    memcpy(params, module->params, module->params_size);
  else
    _set_int(module, params, "cropmode", DT_APP_CUT_PROPORTIONS);

  // only what has moved: the values of darktable are finer than ours
  dt_app_warp_t w = _warp(module, params);
  dt_app_tilt_t tilt;
  dt_app_tilt_from_module(w.rotation, w.vertical, w.horizontal, g->orientation, &tilt);
  float before[3], after[3];
  dt_app_tilt_to_module(&tilt, g->orientation, &before[0], &before[1], &before[2]);
  dt_app_tilt_to_module(&g->tilt, g->orientation, &after[0], &after[1], &after[2]);
  static const char *const names[3] = { "rotation", "lensshift_v", "lensshift_h" };
  gboolean moved = FALSE;
  for(int i = 0; i < 3; i++)
  {
    if(after[i] == before[i]) continue;
    _set_float(module, params, names[i], after[i]);
    moved = TRUE;
  }
  if(!moved && g->warped)
  {
    free(params);
    return FALSE;
  }

  w = _warp(module, params);
  double width, height, box[4];
  _size_before(module, &width, &height);
  const double aspect = dt_app_warp_box(width, height, &w, box);
  static const char *const sides[4] = { "cl", "ct", "cr", "cb" };
  for(int i = 0; i < 4; i++) _set_float(module, params, sides[i], box[i]);
  g->aspect = g->orientation & ORIENTATION_SWAP_XY ? 1.0 / aspect : aspect;
  return _write(module, params, !dt_app_warp_is_neutral(&w), 0);
}

static gboolean _write_mirror(const dt_app_geometry_t *g)
{
  dt_iop_module_t *module = dt_app_module("flip");
  void *params = _defaults(module);
  if(g->orientation != g->straight) _set_int(module, params, "orientation", g->orientation);
  return _write(module, params, TRUE, 1);
}

static gboolean _write_frame(const dt_app_geometry_t *g)
{
  dt_iop_module_t *module = dt_app_module("crop");
  int ratio_d, ratio_n;
  dt_app_format_to_module(g->format, g->turned, g->aspect, &ratio_d, &ratio_n);
  void *params = _defaults(module);
  _set_float(module, params, "cx", g->frame.x);
  _set_float(module, params, "cy", g->frame.y);
  _set_float(module, params, "cw", MIN(g->frame.x + g->frame.w, 1.0));
  _set_float(module, params, "ch", MIN(g->frame.y + g->frame.h, 1.0));
  _set_int(module, params, "ratio_d", ratio_d);
  _set_int(module, params, "ratio_n", ratio_n);
  return _write(module, params,
                g->format != DT_APP_FORMAT_FREE || !dt_app_frame_is_whole(&g->frame), 2);
}

static gboolean _same_frame(const dt_app_frame_t *a,
                            const dt_app_frame_t *b)
{
  // the module keeps them in floats
  return fabs(a->x - b->x) < 1e-5 && fabs(a->y - b->y) < 1e-5 && fabs(a->w - b->w) < 1e-5
         && fabs(a->h - b->h) < 1e-5;
}

// always from the frame that the person chose: from the last one, a tilt that
// goes and comes back would not give it again
static gboolean _fit_frame(dt_app_geometry_t *g,
                           const double aspect)
{
  if(g->imgid != _m.chosen_imgid || !_same_frame(&g->frame, &_m.fitted))
  {
    _m.chosen_imgid = g->imgid;
    _m.chosen = g->frame;
    _m.chosen_aspect = aspect;
  }
  const double ratio = dt_app_format_ratio(g->format, g->turned, g->aspect);
  _m.fitted = fabs(g->aspect - _m.chosen_aspect) < 1e-3 * g->aspect
                ? _m.chosen : dt_app_frame_fitted(&_m.chosen, ratio);
  if(_same_frame(&g->frame, &_m.fitted)) return FALSE;
  g->frame = _m.fitted;
  return TRUE;
}

gboolean dt_app_geometry_write(dt_app_geometry_t *g,
                               guint32 what)
{
  if(!dt_app_module("ashift") || !dt_app_module("flip") || !dt_app_module("crop")
     || g->imgid != darktable.develop->image_storage.id)
    return FALSE;
  gboolean changed = FALSE;
  if(what & DT_APP_GEOMETRY_MIRROR) changed |= _write_mirror(g);
  if(what & DT_APP_GEOMETRY_TILT)
  {
    const double aspect = g->aspect;
    changed |= _write_tilt(g);
    if(g->format != DT_APP_FORMAT_FREE && _fit_frame(g, aspect)) what |= DT_APP_GEOMETRY_FRAME;
  }
  if(what & DT_APP_GEOMETRY_FRAME) changed |= _write_frame(g);
  return changed;
}

void dt_app_geometry_end(void)
{
  if(!_m.recorded) return;
  // the controls of darktable follow once, not at every move of the hand
  for(int i = 0; i < G_N_ELEMENTS(_ops); i++)
  {
    dt_iop_module_t *module = _m.written & (1u << i) ? dt_app_module(_ops[i]) : NULL;
    if(module) dt_iop_gui_update(module);
  }
  _m.written = 0;
  _m.recorded = FALSE;
  dt_dev_undo_end_record(darktable.develop);
}

/* ---- the whole photo ---- */

static void _no_focus(dt_iop_module_t *self,
                      const gboolean in)
{
}

// darktable shows the whole photo to its crop module when that one has the
// focus, but then draws its frame over it, and writes it again when the focus
// goes (iop/crop.c, gui_focus()): both sleep while ours is there
void dt_app_geometry_show_whole(const gboolean whole)
{
  dt_iop_module_t *crop = dt_app_module("crop");
  if(_m.crop && (!whole || crop != _m.crop))
  {
    // another photo keeps the module, leaving the photo view does not
    if(crop == _m.crop)
    {
      if(darktable.develop->gui_module == crop) dt_app_module_focus(NULL);
      crop->gui_focus = _m.gui_focus;
      crop->gui_post_expose = _m.gui_post_expose;
      crop->mouse_moved = _m.mouse_moved;
      crop->button_pressed = _m.button_pressed;
      crop->button_released = _m.button_released;
      dt_iop_gui_update(crop);
    }
    _m.crop = NULL;
  }
  if(!whole || !crop) return;
  if(!_m.crop)
  {
    _m.crop = crop;
    _m.gui_focus = crop->gui_focus;
    _m.gui_post_expose = crop->gui_post_expose;
    _m.mouse_moved = crop->mouse_moved;
    _m.button_pressed = crop->button_pressed;
    _m.button_released = crop->button_released;
    // the one it had before must leave as it always does
    dt_app_module_focus(NULL);
    crop->gui_focus = _no_focus;
    crop->gui_post_expose = NULL;
    crop->mouse_moved = NULL;
    crop->button_pressed = NULL;
    crop->button_released = NULL;
  }
  if(darktable.develop->gui_module != crop) dt_app_module_focus(crop);
}

gboolean dt_app_geometry_whole_is_shown(void)
{
  dt_iop_module_t *crop = dt_app_module("crop");
  dt_develop_t *dev = darktable.develop;
  dt_iop_roi_t in, out;
  return _sizes(dev->preview_pipe, crop, &in, &out) && in.width == out.width
         && in.height == out.height;
}

gboolean dt_app_geometry_place(double *x,
                               double *y,
                               double *width,
                               double *height)
{
  dt_iop_module_t *crop = dt_app_module("crop");
  dt_develop_t *dev = darktable.develop;
  dt_dev_pixelpipe_t *pipe = crop ? dev->preview_pipe : NULL;
  dt_iop_roi_t in, out;
  if(!_sizes(pipe, crop, &in, &out) || pipe->iwidth < 1 || pipe->iheight < 1 || in.width < 1
     || in.height < 1)
    return FALSE;

  // two points of the original, seen by the crop and seen in the view: between
  // the two there is only a scale and a shift
  float view[4] = { 0.3f, 0.3f, 0.7f, 0.7f };
  float before[4] = { 0.3f * pipe->iwidth, 0.3f * pipe->iheight,
                      0.7f * pipe->iwidth, 0.7f * pipe->iheight };
  if(!dt_app_photo_to_view(view, 2)
     || !dt_dev_distort_transform_plus(dev, pipe, crop->iop_order,
                                       DT_DEV_TRANSFORM_DIR_BACK_EXCL, before, 2))
    return FALSE;
  const double sx = (view[2] - view[0]) / (before[2] - before[0]);
  const double sy = (view[3] - view[1]) / (before[3] - before[1]);
  if(!(sx > 0.0) || !(sy > 0.0) || !isfinite(sx) || !isfinite(sy)) return FALSE;
  *x = view[0] - before[0] * sx;
  *y = view[1] - before[1] * sy;
  *width = in.width * sx;
  *height = in.height * sy;
  return TRUE;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
