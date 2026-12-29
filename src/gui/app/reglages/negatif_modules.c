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

#include "gui/app/reglages/negatif_modules.h"

#include "common/image_cache.h"
#include "common/iop_profile.h"
#include "common/mipmap_cache.h"
#include "control/control.h"
#include "develop/imageop.h"
#include "develop/pixelpipe_hb.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_module.h"
#include "gui/app/masques/masques.h"
#include "gui/app/reglages/reglages_modules.h"
#include "gui/gtk.h"

#include <math.h>
#include <string.h>

/* ---- what is there ---- */

static dt_iop_module_t *_converter(const dt_develop_t *dev)
{
  dt_iop_module_t *module = dt_iop_get_module_by_op_priority(dev->iop, "negadoctor", 0);
  // params are read and written whole
  return module && module->version() == 2
         && module->params_size == sizeof(dt_app_negative_params_t) ? module : NULL;
}

static dt_iop_module_t *_of_part(const dt_develop_t *dev,
                                 const dt_app_part_t part)
{
  const dt_app_part_info_t *info = dt_app_part_info(part);
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    dt_iop_module_t *module = l->data;
    if(dt_iop_module_is(module, info->op) && !g_strcmp0(module->multi_name, info->name))
      return module;
  }
  return NULL;
}

void dt_app_negative_read(const dt_develop_t *dev,
                          dt_app_negative_state_t *state)
{
  memset(state, 0, sizeof(*state));
  const dt_iop_module_t *module = _converter(dev);
  if(!module) return;
  // a pipe that reads the history sets the modules to their defaults meanwhile
  dt_pthread_mutex_lock((dt_pthread_mutex_t *)&dev->history_mutex);
  state->elsewhere = !dt_app_negative_decode((dt_app_negative_params_t *)module->params, &state->n);
  // going back to the negative takes the parameters away too
  state->converted = module->enabled
    || memcmp(module->params, module->default_params, module->params_size);
  state->off = state->converted && !module->enabled;
  state->elsewhere = state->elsewhere && state->converted;
  dt_pthread_mutex_unlock((dt_pthread_mutex_t *)&dev->history_mutex);
}

gboolean dt_app_negative_is_on(const dt_develop_t *dev)
{
  dt_app_negative_state_t state;
  dt_app_negative_read(dev, &state);
  return state.converted && !state.off;
}

gboolean dt_app_negative_params(const dt_develop_t *dev,
                                dt_app_negative_params_t *params)
{
  if(!dt_app_negative_is_on(dev)) return FALSE;
  const dt_iop_module_t *module = _converter(dev);
  dt_pthread_mutex_lock((dt_pthread_mutex_t *)&dev->history_mutex);
  memcpy(params, module->params, sizeof(*params));
  dt_pthread_mutex_unlock((dt_pthread_mutex_t *)&dev->history_mutex);
  return TRUE;
}

void dt_app_negative_camera(const dt_develop_t *dev,
                            dt_app_camera_t *camera)
{
  if(dt_app_negative_is_on(dev)) dt_app_camera_positive(camera);
}

static gboolean _same(const dt_app_negative_t *a,
                      const dt_app_negative_t *b)
{
  if(a->film.color != b->film.color) return FALSE;
  for(int c = 0; c < 3; c++)
    if(a->film.base[c] != b->film.base[c] || a->film.slope[c] != b->film.slope[c]
       || a->film.foot[c] != b->film.foot[c])
      return FALSE;
  for(int k = 0; k < DT_APP_NEGATIVE_SLIDERS; k++)
    if(a->v[k] != b->v[k]) return FALSE;
  return TRUE;
}

gboolean dt_app_negative_differs(const dt_develop_t *dev,
                                 const dt_app_negative_state_t *state)
{
  if(!_converter(dev)) return FALSE;
  dt_app_negative_state_t now;
  dt_app_negative_read(dev, &now);
  return state->converted != now.converted || state->off != now.off
         || (state->converted && !_same(&state->n, &now.n));
}

/* ---- the order of the modules ---- */

// those of the app that come before negadoctor by themselves and act on the
// light or on the colors. In this order, the usual one: the modules of a mask
// come after the exposure, that carries it. Noise and optics stay before: they
// know the camera
static const char *const _moved[] =
  { "hazeremoval", "exposure", "toneequal", "channelmixerrgb", "diffuse" };

static int _rank(const dt_iop_module_t *module)
{
  if(module->iop_order == INT_MAX) return -1;
  int rank = -1;
  for(int i = 0; i < G_N_ELEMENTS(_moved); i++)
    if(dt_iop_module_is(module, _moved[i])) rank = i;
  if(rank < 0) return -1;
  if(g_str_has_prefix(module->multi_name, DT_APP_MASK_PREFIX)) return rank;
  for(int part = 0; part < DT_APP_PARTS; part++)
  {
    const dt_app_part_info_t *info = dt_app_part_info(part);
    if(info->name && dt_iop_module_is(module, info->op) && !strcmp(module->multi_name, info->name))
      return rank;
  }
  return -1;
}

// ours, in the order they should have; to be freed
static GList *_ours(const dt_develop_t *dev)
{
  GList *ours = NULL;
  for(int rank = 0; rank < G_N_ELEMENTS(_moved); rank++)
    for(GList *l = dev->iop; l; l = g_list_next(l))
      if(_rank(l->data) == rank) ours = g_list_append(ours, l->data);
  return ours;
}

gboolean dt_app_negative_in_order(const dt_develop_t *dev)
{
  const dt_iop_module_t *before = _converter(dev);
  if(!before || !before->enabled) return TRUE;
  GList *ours = _ours(dev);
  gboolean good = TRUE;
  for(const GList *l = ours; l && good; l = g_list_next(l))
  {
    good = ((dt_iop_module_t *)l->data)->iop_order > before->iop_order;
    before = l->data;
  }
  g_list_free(ours);
  return good;
}

static void _show_order(dt_develop_t *dev)
{
  if(!dev->gui_attached) return;
  dt_dev_reorder_gui_module_list(dev);
  dt_dev_pixelpipe_rebuild(dev);
}

gboolean dt_app_negative_order(dt_develop_t *dev)
{
  if(dt_app_negative_in_order(dev)) return FALSE;
  dt_iop_module_t *before = _converter(dev);
  GList *ours = _ours(dev);
  for(const GList *l = ours; l; l = g_list_next(l))
  {
    dt_ioppr_move_iop_after(dev, l->data, before);
    before = l->data;
  }
  g_list_free(ours);
  _show_order(dev);
  return TRUE;
}

// each one goes back after the others of its module that stayed before
static void _order_back(dt_develop_t *dev)
{
  const dt_iop_module_t *converter = _converter(dev);
  GList *ours = _ours(dev);
  for(const GList *l = ours; l; l = g_list_next(l))
  {
    dt_iop_module_t *module = l->data, *last = NULL;
    if(module->iop_order < converter->iop_order) continue;
    for(const GList *k = dev->iop; k; k = g_list_next(k))
    {
      dt_iop_module_t *other = k->data;
      if(other->so == module->so && other->iop_order < converter->iop_order) last = other;
    }
    if(last) dt_ioppr_move_iop_after(dev, module, last);
  }
  g_list_free(ours);
  _show_order(dev);
}

/* ---- write ---- */

static void _set(dt_develop_t *dev,
                 dt_iop_module_t *module,
                 const void *params,
                 const gboolean enabled)
{
  if(module->enabled == enabled && !memcmp(module->params, params, module->params_size)) return;
  if(params != module->params) memcpy(module->params, params, module->params_size);
  const gboolean turned = module->enabled != enabled;
  module->enabled = enabled;
  if(!dev->gui_attached)
  {
    dt_dev_add_history_item_ext(dev, module, FALSE, TRUE);
    return;
  }
  if(turned && module->off)
  {
    DT_ENTER_GUI_UPDATE();
    dt_iop_gui_set_enable_button(module);
    DT_LEAVE_GUI_UPDATE();
  }
  dt_dev_add_history_item(dev, module, FALSE);
}

static const char *const _tone_mappers[] = { "sigmoid", "filmicrgb", "agx", "basecurve" };

static int _mute(dt_develop_t *dev)
{
  int muted = 0;
  for(int i = 0; i < G_N_ELEMENTS(_tone_mappers); i++)
    for(const GList *l = dev->iop; l; l = g_list_next(l))
    {
      dt_iop_module_t *module = l->data;
      if(!module->enabled || !dt_iop_module_is(module, _tone_mappers[i])) continue;
      _set(dev, module, module->params, FALSE);
      if(!module->multi_priority) muted |= 1 << i;
    }
  return muted;
}

static void _unmute(dt_develop_t *dev,
                    const int muted)
{
  for(int i = 0; i < G_N_ELEMENTS(_tone_mappers); i++)
  {
    dt_iop_module_t *module = muted & 1 << i
      ? dt_iop_get_module_by_op_priority(dev->iop, _tone_mappers[i], 0) : NULL;
    if(module) _set(dev, module, module->params, TRUE);
  }
}

/* The balance of the negative says nothing on the positive, and must come back
   with the negative. It waits in the corners of the color checker of our color
   calibration: darktable reads them only if checker_box_set is on, and only to
   draw them. */
typedef enum _place_t
{
  _RED = 0, _GREEN, _BLUE, _VARIOUS, _PRESET, _LATE, _ENABLED,
  _KIND,
  _PLACES
} _place_t;

typedef enum _kind_t
{
  _NOTHING = 0,
  _BALANCE,    // the parameters of temperature
  _CLOSED      // what waited behind the closed eye of the section, below
} _kind_t;

// added to the kind: that color calibration was on before the conversion
#define _WAS_ON 4

// see _keep_balance() in reglages_modules.c
static const char *const _closed_name[3] = { "shadows_weight", "white_fulcrum",
                                             "highlights_weight" };
static const float _closed_scale[3] = { 0.25f, 1.0f, 0.25f };

static const char *const _balance_name[_KIND] =
  { "red", "green", "blue", "various", "preset", "late_correction", NULL };

static dt_iop_module_t *_white(const dt_develop_t *dev)
{
  return dt_iop_get_module_by_op_priority(dev->iop, "temperature", 0);
}

static gboolean _is_closed(const dt_iop_module_t *color)
{
  if(!color || color->enabled) return FALSE;
  for(int c = 0; c < 3; c++)
  {
    const float *here = color->so->get_p(color->params, _closed_name[c]);
    const float *usual = color->so->get_p(color->default_params, _closed_name[c]);
    if(here && usual && *here != *usual) return TRUE;
  }
  return FALSE;
}

static gboolean _is_set(const dt_iop_module_t *white)
{
  return white && (white->enabled != white->default_enabled
                   || memcmp(white->params, white->default_params, white->params_size));
}

gboolean dt_app_negative_needs_place(const dt_develop_t *dev,
                                     const dt_app_negative_state_t *state)
{
  return state->converted && !state->off && _converter(dev) && !dt_app_negative_is_on(dev)
         && !_of_part(dev, DT_APP_PART_WARMTH)
         && (_is_set(_white(dev)) || _is_closed(_of_part(dev, DT_APP_PART_COLOR)));
}

// the usual balance takes the place of that of the negative
static void _put_aside(dt_develop_t *dev, float *place)
{
  dt_iop_module_t *white = _white(dev), *color = _of_part(dev, DT_APP_PART_COLOR);
  if(_is_closed(color))
  {
    void *params = g_memdup(color->params, color->params_size);
    for(int c = 0; c < 3; c++)
    {
      float *here = color->so->get_p(params, _closed_name[c]);
      if(place) place[c] = *here;
      *here = *(float *)color->so->get_p(color->default_params, _closed_name[c]);
    }
    if(place) place[_KIND] = _CLOSED;
    _set(dev, color, params, FALSE);
    g_free(params);
  }
  else if(place && _is_set(white))
  {
    // the enum and the boolean are small enough to be exact in a float
    for(int i = 0; i < _ENABLED; i++)
    {
      const void *here = white->so->get_p(white->params, _balance_name[i]);
      place[i] = !here ? 0.0f : i < _PRESET ? *(float *)here : (float)*(int *)here;
    }
    place[_ENABLED] = white->enabled;
    place[_KIND] = _BALANCE;
  }
  if(white) _set(dev, white, white->default_params, white->default_enabled);
}

static void _bring_back(dt_develop_t *dev, const float *place)
{
  dt_iop_module_t *white = _white(dev), *color = _of_part(dev, DT_APP_PART_COLOR);
  const gboolean closed = place[_KIND] == _CLOSED;
  dt_iop_module_t *module = closed && color && !color->enabled ? color : white;
  if(!module) return;
  void *params = g_memdup(module->params, module->params_size);
  gboolean enabled = module->enabled;
  if(module == color)
    for(int c = 0; c < 3; c++)
      *(float *)color->so->get_p(params, _closed_name[c]) = place[c];
  else
  {
    memcpy(params, white->default_params, white->params_size);
    for(int i = 0; i < _ENABLED; i++)
    {
      void *here = white->so->get_p(params, _balance_name[i]);
      if(!here || (closed && i > _BLUE && i != _PRESET)) continue;
      if(i == _PRESET)
        // the eye was opened meanwhile: as a temperature moved by hand
        *(int *)here = closed ? DT_APP_WB_USER : (int)place[i];
      else if(i < _PRESET)
        *(float *)here = closed ? place[i] / _closed_scale[i] : place[i];
      else
        *(int *)here = place[i];
    }
    enabled = closed || place[_ENABLED];
  }
  _set(dev, module, params, enabled);
  g_free(params);
}

static void _set_balance(dt_develop_t *dev,
                         const gboolean on,
                         const gboolean anew)
{
  dt_iop_module_t *warmth = _of_part(dev, DT_APP_PART_WARMTH);
  if(!warmth)
  {
    if(on) _put_aside(dev, NULL);
    return;
  }
  void *params = g_memdup(warmth->params, warmth->params_size);
  dt_app_camera_t camera;
  dt_app_camera_positive(&camera);
  dt_app_settings_t s;
  dt_app_settings_neutral(&s, &camera);
  // made only to keep a balance, it still adapts to the usual light of darktable
  const gboolean made = !memcmp(params, warmth->default_params, warmth->params_size);
  if(anew && made) dt_app_part_to_params(DT_APP_PART_WARMTH, &s, &camera, warmth->so, params);
  gboolean neutral = TRUE;
  static const char *const cones[3] = { "red", "green", "blue" };
  for(int c = 0; c < 3; c++)
  {
    float *row = warmth->so->get_p(params, cones[c]);
    // of one that was there before, the rest is not ours
    if(anew && row) row[c] = 1.0f;
    neutral = neutral && (!row || fabsf(row[c] - 1.0f) < 1e-4f);
  }
  float *place = warmth->so->get_p(params, "checker_box");
  gboolean *drawn = warmth->so->get_p(params, "checker_box_set");
  gboolean was_on = FALSE;
  if(place && drawn)
  {
    float kept[_PLACES] = { 0.0f };
    if(!*drawn) memcpy(kept, place, sizeof(kept));
    was_on = anew && on ? warmth->enabled : kept[_KIND] >= _WAS_ON;
    if(kept[_KIND] >= _WAS_ON) kept[_KIND] -= _WAS_ON;
    if(on)
      _put_aside(dev, kept);
    else if(kept[_KIND] != _NOTHING)
    {
      _bring_back(dev, kept);
      memset(kept, 0, sizeof(kept));
    }
    if(was_on && (on || !anew)) kept[_KIND] += _WAS_ON;
    // a checker that was drawn there stays, if nothing needs its place
    if(!*drawn || kept[_KIND] != _NOTHING)
    {
      memcpy(place, kept, sizeof(kept));
      *drawn = FALSE;
    }
  }
  _set(dev, warmth, params, on ? !neutral : anew && was_on);
  g_free(params);
}

void dt_app_negative_write(dt_develop_t *dev,
                           const dt_app_negative_state_t *state)
{
  dt_iop_module_t *module = _converter(dev);
  if(!module) return;
  dt_app_negative_state_t now, to = *state;
  dt_app_negative_read(dev, &now);
  const gboolean on = to.converted && !to.off, was_on = now.converted && !now.off;
  to.n.muted = now.n.muted;
  if(on && !was_on)
    to.n.muted = _mute(dev);
  else if(!on && was_on)
    _unmute(dev, now.n.muted);

  dt_app_negative_params_t params;
  if(!to.converted)
    memcpy(&params, module->default_params, sizeof(params));
  else if(now.converted && _same(&to.n, &now.n))
  {
    // what darktable wrote there is kept as it is
    memcpy(&params, module->params, sizeof(params));
    params.Dmin[3] = 1.0f + to.n.muted;
  }
  else
    dt_app_negative_encode(&to.n, &params);
  _set(dev, module, &params, on);

  if(on == was_on && now.converted == to.converted) return;
  _set_balance(dev, on, !now.converted || !to.converted);
  if(on)
    dt_app_negative_order(dev);
  else if(was_on)
    _order_back(dev);
}

/* ---- looking at the scan ---- */

// side of the square looked at around a click, as a part of the smallest side
#define SAMPLE 0.008

static gboolean _sample(const float *rgba,
                        const int width,
                        const int height,
                        const float at[2],
                        float rgb[3])
{
  const int half = MAX(2, (int)(0.5 * SAMPLE * MIN(width, height)));
  const int cx = at[0], cy = at[1];
  if(!(at[0] >= 0.0f && at[1] >= 0.0f && at[0] < width && at[1] < height)) return FALSE;
  double sum[3] = { 0.0 };
  int count = 0;
  for(int y = MAX(0, cy - half); y <= MIN(height - 1, cy + half); y++)
    for(int x = MAX(0, cx - half); x <= MIN(width - 1, cx + half); x++)
    {
      const float *p = rgba + 4 * ((size_t)y * width + x);
      if(!isfinite(p[0]) || !isfinite(p[1]) || !isfinite(p[2])) continue;
      for(int c = 0; c < 3; c++) sum[c] += p[c];
      count++;
    }
  for(int c = 0; c < 3; c++) rgb[c] = count ? sum[c] / count : 0.0;
  return count > 0;
}

static void _positive_xyz(const dt_develop_t *dev,
                          const dt_iop_order_iccprofile_info_t *profile,
                          const float rgb[3],
                          double XYZ[3])
{
  dt_aligned_pixel_t print = { 0.0f }, xyz = { 0.0f };
  const dt_iop_module_t *module = _converter(dev);
  dt_app_negative_print((dt_app_negative_params_t *)module->params, rgb, print);
  if(profile)
    dt_ioppr_rgb_matrix_to_xyz(print, xyz, profile->matrix_in_transposed, profile->lut_in,
                               profile->unbounded_coeffs_in, profile->lutsize,
                               profile->nonlinearlut);
  for(int c = 0; c < 3; c++) XYZ[c] = xyz[c];
}

void dt_app_negative_look(dt_develop_t *dev,
                          const dt_app_negative_look_t *look,
                          dt_app_negative_seen_t *seen)
{
  memset(seen, 0, sizeof(*seen));
  seen->doubt = DT_APP_NEGATIVE_EMPTY;
  const dt_iop_module_t *converter = _converter(dev);
  if(!converter) return;
  dt_app_negative_state_t state;
  dt_app_negative_read(dev, &state);
  if(!state.converted || state.off)
  {
    // everything takes the place it has on a positive
    state.converted = TRUE;
    state.off = FALSE;
    dt_app_negative_write(dev, &state);
  }

  dt_mipmap_buffer_t small;
  dt_mipmap_cache_get(&small, dev->image_storage.id, DT_MIPMAP_F, DT_MIPMAP_BLOCKING, 'r');
  dt_dev_pixelpipe_t pipe;
  if(!small.buf || !small.width || !small.height
     || !dt_dev_pixelpipe_init_thumbnail(&pipe, small.width, small.height))
  {
    dt_mipmap_cache_release(&small);
    return;
  }
  dt_ioppr_resync_modules_order(dev);
  dt_dev_pixelpipe_set_input(&pipe, dev, (float *)small.buf, small.width, small.height, small.iscale);
  dt_dev_pixelpipe_create_nodes(&pipe, dev);
  dt_dev_pixelpipe_synch_all(&pipe, dev);
  dt_app_negative_ask_t ask = { .film = look->film };
  for(GList *l = pipe.nodes; l; l = g_list_next(l))
  {
    dt_dev_pixelpipe_iop_t *piece = l->data;
    const dt_iop_module_t *module = piece->module;
    if(piece->enabled && dt_iop_module_is(module, "crop"))
      for(int i = 0; i < 4; i++)
      {
        static const char *const sides[4] = { "cx", "cy", "cw", "ch" };
        const float *side = module->so->get_p(module->params, sides[i]);
        if(side) ask.frame[i] = *side;
      }
    // the bare film may be in what the crop cuts
    if(module->iop_order >= converter->iop_order || dt_iop_module_is(module, "crop")
       || dt_iop_module_is(module, "retouch") || dt_iop_module_is(module, "spots")
       || dt_iop_module_is(module, "enlargecanvas"))
      piece->enabled = FALSE;
  }
  dt_dev_pixelpipe_get_dimensions(&pipe, dev, small.width, small.height, &pipe.processed_width,
                                  &pipe.processed_height);
  dt_dev_pixelpipe_process_no_gamma(&pipe, dev, 0, 0, pipe.processed_width, pipe.processed_height,
                                    1.0f);
  const float *rgba = (const float *)pipe.backbuf;
  const int width = pipe.backbuf_width, height = pipe.backbuf_height;
  if(rgba && width > 0 && height > 0)
  {
    if(look->pick || look->sample)
    {
      float at[2] = { look->at[0] * pipe.iwidth, look->at[1] * pipe.iheight };
      dt_dev_distort_transform_plus(dev, &pipe, converter->iop_order,
                                    DT_DEV_TRANSFORM_DIR_BACK_EXCL, at, 1);
      seen->sampled = _sample(rgba, width, height, at, seen->rgb);
      if(seen->sampled)
        _positive_xyz(dev, dt_ioppr_get_pipe_work_profile_info(&pipe), seen->rgb, seen->XYZ);
    }
    if(!look->sample && (seen->sampled || !look->pick))
    {
      if(look->has_base) ask.base = look->base;
      if(look->pick) ask.base = seen->rgb;
      if(look->shared)
      {
        // the scanner may have been set for each photo: its base is then the
        // same one, lighter or darker
        const dt_app_negative_ask_t own = { .film = look->film,
                                            .frame = { ask.frame[0], ask.frame[1],
                                                       ask.frame[2], ask.frame[3] } };
        dt_app_negative_film_t film;
        ask.balance = look->slope;
        const dt_app_negative_doubt_t doubt =
          dt_app_negative_analyse(rgba, width, height, &own, &film);
        seen->positive = doubt == DT_APP_NEGATIVE_POSITIVE;
        if(doubt == DT_APP_NEGATIVE_SURE && dt_app_negative_same_film(look->base, film.base))
          ask.base = film.base;
        seen->doubt = dt_app_negative_analyse(rgba, width, height, &ask, &seen->film);
      }
      else
        seen->doubt = dt_app_negative_analyse(rgba, width, height, &ask, &seen->film);
      if(!look->film)
      {
        dt_app_negative_film_t film;
        ask.film = -1;
        seen->colors = dt_app_negative_analyse(rgba, width, height, &ask, &film)
                         != DT_APP_NEGATIVE_EMPTY && film.color;
      }
    }
  }
  dt_dev_pixelpipe_cleanup(&pipe);
  dt_mipmap_cache_release(&small);
}

dt_app_negative_look_t dt_app_negative_roll(const dt_app_negative_state_t *from)
{
  dt_app_negative_look_t look = { .film = from->n.film.color, .shared = TRUE, .has_base = TRUE };
  memcpy(look.base, from->n.film.base, sizeof(look.base));
  memcpy(look.slope, from->n.film.slope, sizeof(look.slope));
  return look;
}

dt_app_negative_t dt_app_negative_for_roll(const dt_app_negative_state_t *from,
                                           const dt_app_negative_seen_t *seen)
{
  dt_app_negative_t n = from->n;
  // nothing to read there: as the other one is
  if(seen->doubt != DT_APP_NEGATIVE_EMPTY) n.film = seen->film;
  return n;
}

gboolean dt_app_negative_apply(dt_app_negative_state_t *state,
                               const dt_app_negative_reason_t reason,
                               const dt_app_negative_seen_t *seen)
{
  if(reason != DT_APP_NEGATIVE_CONVERT && !state->converted) return FALSE;
  if(reason == DT_APP_NEGATIVE_GRAY)
  {
    double temperature, tint;
    if(!seen->sampled || !dt_app_negative_gray(&state->n, seen->rgb, &temperature, &tint)) return FALSE;
    state->n.v[DT_APP_NEGATIVE_TEMPERATURE] = temperature;
    state->n.v[DT_APP_NEGATIVE_TINT] = tint;
  }
  else
  {
    if(seen->doubt == DT_APP_NEGATIVE_EMPTY) return FALSE;
    state->n.film = seen->film;
    if(reason == DT_APP_NEGATIVE_CONVERT) memset(state->n.v, 0, sizeof(state->n.v));
  }
  state->converted = TRUE;
  state->off = FALSE;
  return TRUE;
}

/* ---- in a job ---- */

typedef struct _work_t
{
  dt_imgid_t imgid;
  dt_app_negative_look_t look;
  dt_app_negative_seen_t seen;
  dt_app_negative_done_t done;
  gpointer data;
} _work_t;

// one at a time, the first of the list is running
static GList *_asked = NULL;

gboolean dt_app_negative_looking(void)
{
  return _asked != NULL;
}

static void _next(void);

static gboolean _finished(gpointer data)
{
  _work_t *w = data;
  _asked = g_list_remove(_asked, w);
  w->done(w->imgid, &w->seen, w->data);
  g_free(w);
  if(_asked) _next();
  return G_SOURCE_REMOVE;
}

static int32_t _work(dt_job_t *job)
{
  _work_t *w = dt_control_job_get_params(job);
  if(dt_image_exists(w->imgid))
  {
    dt_develop_t dev;
    dt_dev_init(&dev, FALSE);
    dt_dev_load_image(&dev, w->imgid);
    dt_dev_pop_history_items_ext(&dev, dev.history_end);
    dt_app_negative_look(&dev, &w->look, &w->seen);
    dt_dev_cleanup(&dev);
  }
  g_idle_add(_finished, w);
  return 0;
}

static void _next(void)
{
  dt_job_t *job = dt_control_job_create(_work, "app negative");
  dt_control_job_set_params(job, _asked->data, NULL);
  dt_control_add_job(DT_JOB_QUEUE_USER_FG, job);
}

gboolean dt_app_negative_look_start(const dt_app_negative_look_t *look,
                                    dt_app_negative_done_t done,
                                    gpointer data)
{
  if(!dt_app_in_darkroom()) return FALSE;
  const dt_imgid_t imgid = darktable.develop->image_storage.id;
  for(const GList *l = _asked; l; l = g_list_next(l))
    if(((_work_t *)l->data)->imgid == imgid)
    {
      dt_app_toast("Attends la fin de la lecture du négatif");
      return FALSE;
    }
  // the job reads the photo in the library
  dt_dev_write_history(darktable.develop);
  _work_t *w = g_new0(_work_t, 1);
  w->imgid = imgid;
  w->look = *look;
  w->seen.doubt = DT_APP_NEGATIVE_EMPTY;
  w->done = done;
  w->data = data;
  const gboolean first = !_asked;
  _asked = g_list_append(_asked, w);
  if(first) _next();
  return TRUE;
}

/* ---- is it a negative ---- */

typedef struct _guess_t
{
  dt_imgid_t imgid;
  gboolean linear, likely;
  dt_app_negative_guessed_t done;
} _guess_t;

static gboolean _guessed(gpointer data)
{
  const _guess_t *g = data;
  g->done(g->imgid, g->likely);
  return G_SOURCE_REMOVE;
}

static int32_t _guess(dt_job_t *job)
{
  const _guess_t *asked = dt_control_job_get_params(job);
  _guess_t *g = g_new(_guess_t, 1);
  *g = *asked;
  dt_mipmap_buffer_t small;
  dt_mipmap_cache_get(&small, g->imgid, DT_MIPMAP_F, DT_MIPMAP_BLOCKING, 'r');
  const size_t values = small.buf ? (size_t)4 * small.width * small.height : 0;
  float *rgba = values ? dt_alloc_align_float(values) : NULL;
  if(rgba)
  {
    // the profile of the file is not worth its reading here: nearly all of them
    // are close to sRGB in their tones
    const float *in = (const float *)small.buf;
    for(size_t k = 0; k < values; k++)
      rgba[k] = g->linear ? in[k]
                : in[k] <= 0.04045f ? in[k] / 12.92f
                                    : powf((in[k] + 0.055f) / 1.055f, 2.4f);
    const dt_app_negative_ask_t ask = { .film = -1 };
    dt_app_negative_film_t film;
    const dt_app_negative_doubt_t doubt =
      dt_app_negative_analyse(rgba, small.width, small.height, &ask, &film);
    g->likely = dt_app_negative_is_likely(doubt, &film);
    dt_free_align(rgba);
  }
  dt_mipmap_cache_release(&small);
  g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, _guessed, g, g_free);
  return 0;
}

void dt_app_negative_guess(const dt_imgid_t imgid,
                           dt_app_negative_guessed_t done)
{
  const dt_image_t *image = dt_image_cache_get(imgid, 'r');
  const gboolean raw = !image || (image->flags & DT_IMAGE_RAW);
  const gboolean linear = image && dt_image_is_hdr(image);
  dt_image_cache_read_release(image);
  // the small image of a raw has no colors yet
  if(raw) return;
  _guess_t *g = g_new0(_guess_t, 1);
  g->imgid = imgid;
  g->linear = linear;
  g->done = done;
  dt_job_t *job = dt_control_job_create(_guess, "app is it a negative");
  dt_control_job_set_params(job, g, g_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_FG, job);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
