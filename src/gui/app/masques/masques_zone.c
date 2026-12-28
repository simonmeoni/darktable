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
#include "gui/app/masques/masques_zone.h"
#include "gui/app/reglages/reglages_calc.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// the groups by their names, that darktable shows and does not change: a name
// given there to a group goes elsewhere (dt_masks_point_group_t.name)
#define GROUP_BRUSH "pinceau"
#define GROUP_ADDED "ajouts"
#define GROUP_TAKEN "ajouts moins retraits"

/* ---- areas ---- */

static void _area_free(gpointer data)
{
  dt_app_area_t *a = data;
  if(a->form) dt_masks_free_form(a->form);
  if(a->strokes) g_ptr_array_free(a->strokes, TRUE);
  g_free(a);
}

static GPtrArray *_areas_new(void)
{
  return g_ptr_array_new_with_free_func(_area_free);
}

static GPtrArray *_areas_copy(const GPtrArray *from)
{
  GPtrArray *to = _areas_new();
  for(guint i = 0; i < from->len; i++)
  {
    dt_app_area_t *a = g_new(dt_app_area_t, 1);
    *a = *(const dt_app_area_t *)g_ptr_array_index(from, i);
    if(a->form) a->form = dt_masks_dup_masks_form(a->form);
    if(a->strokes) a->strokes = _areas_copy(a->strokes);
    g_ptr_array_add(to, a);
  }
  return to;
}

dt_app_zone_t *dt_app_zone_new(void)
{
  dt_app_zone_t *zone = g_new0(dt_app_zone_t, 1);
  zone->areas = _areas_new();
  return zone;
}

dt_app_zone_t *dt_app_zone_copy(const dt_app_zone_t *zone)
{
  dt_app_zone_t *copy = g_new0(dt_app_zone_t, 1);
  copy->inverted = zone->inverted;
  copy->areas = _areas_copy(zone->areas);
  return copy;
}

void dt_app_zone_free(dt_app_zone_t *zone)
{
  if(!zone) return;
  g_ptr_array_free(zone->areas, TRUE);
  g_free(zone);
}

static dt_app_area_t *_append(GPtrArray *areas,
                              const dt_app_area_kind_t kind)
{
  dt_app_area_t *a = g_new0(dt_app_area_t, 1);
  a->kind = kind;
  a->opacity = 1.0f;
  g_ptr_array_add(areas, a);
  return a;
}

static dt_app_area_t *_combined(dt_app_zone_t *zone,
                                const dt_app_area_kind_t kind,
                                const dt_app_combine_t combine)
{
  dt_app_area_t *a = _append(zone->areas, kind);
  if(zone->areas->len == 1) return a;
  a->factor = combine != DT_APP_COMBINE_ADD;
  a->inverse = combine == DT_APP_COMBINE_SUBTRACT;
  if(zone->inverted)
  {
    // the list is inverted after it: what is added to the one is taken from
    // the other
    a->factor = !a->factor;
    a->inverse = !a->inverse;
  }
  return a;
}

/* ---- light and color ---- */

static double _light_to_linear(const double percent)
{
  const double f = (percent + 16.0) / 116.0;
  return percent > 8.0 ? f * f * f : percent / 903.2963;
}

static double _linear_to_light(const double y)
{
  return y > 0.008856452 ? 116.0 * cbrt(y) - 16.0 : 903.2963 * y;
}

// how much of the light the edge of a range takes to fade
#define LIGHT_EDGE 7.0

// a range that is open at its end has its limits at 0 or at 1 and beyond, as
// darktable has it. Not all of them at exactly 0 and 1: it would take that for
// a mask that is not set yet, and for a hole in a group
#define OPEN 2.0f

// its place in the list of that color space, for darktable's panel, that also
// looks there whether anything is set
static void _set_channel(dt_masks_point_parametric_t *p,
                         const int wanted)
{
  const dt_iop_gui_blendif_channel_t *c =
    dt_develop_blendif_channels_for_csp(DEVELOP_BLEND_CS_RGB_SCENE);
  for(int i = 0; c && c[i].label; i++)
    if(c[i].param_channels[0] == wanted) p->channel = i;
}

static void _light_set(dt_masks_point_parametric_t *p,
                       const float numbers[DT_APP_AREA_NUMBERS])
{
  const double from = CLAMP(MIN(numbers[0], numbers[1]), 0.0, 100.0);
  const double to = CLAMP(MAX(numbers[0], numbers[1]), 0.0, 100.0);
  float *r = p->blendif_parameters + 4 * DEVELOP_BLENDIF_GRAY_in;
  p->blendif = 1u << DEVELOP_BLENDIF_GRAY_in;
  _set_channel(p, DEVELOP_BLENDIF_GRAY_in);
  p->blendif_boost_factors[DEVELOP_BLENDIF_GRAY_in] = 0.0f;
  r[0] = from > 0.0 ? _light_to_linear(MAX(0.0, from - LIGHT_EDGE)) : 0.0f;
  r[1] = from > 0.0 ? _light_to_linear(from) : 0.0f;
  r[2] = to < 100.0 ? _light_to_linear(to) : 1.0f;
  r[3] = to < 100.0 ? _light_to_linear(MIN(100.0, to + LIGHT_EDGE)) : OPEN;
}

static void _light_get(const dt_masks_point_parametric_t *p,
                       float numbers[DT_APP_AREA_NUMBERS])
{
  const float *r = p->blendif_parameters + 4 * DEVELOP_BLENDIF_GRAY_in;
  for(int i = 0; i < 2; i++)
    numbers[i] = roundf(CLAMP(_linear_to_light(r[1 + i]), 0.0, 100.0) * 100.0f) / 100.0f;
}

// a gray has no hue that means anything
#define GRAY 0.12f
#define EDGE 0.6f    // of the width of the hues
#define HUES_MIN 0.01f
#define HUES_MAX 0.13f

static float _hues(const float reach)
{
  return HUES_MIN + (HUES_MAX - HUES_MIN) * CLAMP(reach, 1.0f, 100.0f) / 100.0f;
}

// colors paler than the one that was clicked, down to that part of it
static float _paler(const float reach)
{
  return 0.75f - 0.6f * CLAMP(reach, 1.0f, 100.0f) / 100.0f;
}

static void _color_set(dt_masks_point_parametric_t *p,
                       const float numbers[DT_APP_AREA_NUMBERS])
{
  const float hue = numbers[DT_APP_COLOR_HUE], chroma = numbers[DT_APP_COLOR_CHROMA];
  const float reach = numbers[DT_APP_COLOR_REACH];
  float *c = p->blendif_parameters + 4 * DEVELOP_BLENDIF_Cz_in;
  float *h = p->blendif_parameters + 4 * DEVELOP_BLENDIF_hz_in;
  // the default of the module: 0.01 for 1
  p->blendif_boost_factors[DEVELOP_BLENDIF_Cz_in] = -6.64385619f;
  p->blendif = 1u << DEVELOP_BLENDIF_Cz_in;
  _set_channel(p, chroma < GRAY ? DEVELOP_BLENDIF_Cz_in : DEVELOP_BLENDIF_hz_in);
  if(chroma < GRAY)
  {
    c[0] = c[1] = 0.0f;
    c[2] = GRAY * (0.5f + CLAMP(reach, 1.0f, 100.0f) / 100.0f);
    c[3] = 1.5f * c[2];
    h[0] = h[1] = 0.0f;
    h[2] = h[3] = 1.0f;
    return;
  }
  c[1] = chroma * _paler(reach);
  c[0] = 0.5f * c[1];
  c[2] = 1.0f;
  c[3] = OPEN;
  p->blendif |= 1u << DEVELOP_BLENDIF_hz_in;
  const float inner = _hues(reach), outer = inner * (1.0f + EDGE);
  if(hue - outer >= 0.0f && hue + outer <= 1.0f)
  {
    h[0] = hue - outer;
    h[1] = hue - inner;
    h[2] = hue + inner;
    h[3] = hue + outer;
  }
  else
  {
    // red is on both sides of the end of the hues: all but the others
    p->blendif |= 1u << (16 + DEVELOP_BLENDIF_hz_in);
    const float middle = hue >= 0.5f ? hue - 1.0f : hue;
    h[0] = middle + inner;
    h[1] = middle + outer;
    h[2] = middle + 1.0f - outer;
    h[3] = middle + 1.0f - inner;
  }
}

static void _color_get(const dt_masks_point_parametric_t *p,
                       float numbers[DT_APP_AREA_NUMBERS])
{
  const float *c = p->blendif_parameters + 4 * DEVELOP_BLENDIF_Cz_in;
  const float *h = p->blendif_parameters + 4 * DEVELOP_BLENDIF_hz_in;
  if(!(p->blendif & (1u << DEVELOP_BLENDIF_hz_in)))
  {
    numbers[DT_APP_COLOR_HUE] = 0.0f;
    numbers[DT_APP_COLOR_CHROMA] = 0.0f;
    numbers[DT_APP_COLOR_REACH] = roundf(100.0f * (c[2] / GRAY - 0.5f));
    return;
  }
  const gboolean around = p->blendif & (1u << (16 + DEVELOP_BLENDIF_hz_in));
  const float inner = around ? 0.5f * (1.0f - (h[3] - h[0])) : 0.5f * (h[2] - h[1]);
  float hue = around ? 0.5f * (h[0] + h[3]) - 0.5f : 0.5f * (h[0] + h[3]);
  if(hue < 0.0f) hue += 1.0f;
  const float reach = roundf(100.0f * (inner - HUES_MIN) / (HUES_MAX - HUES_MIN));
  numbers[DT_APP_COLOR_HUE] = hue;
  numbers[DT_APP_COLOR_CHROMA] = c[1] / _paler(reach);
  numbers[DT_APP_COLOR_REACH] = reach;
}

/* ---- shapes ---- */

static void _linear_set(dt_masks_point_gradient_t *g,
                        const float n[DT_APP_AREA_NUMBERS],
                        const float size[2])
{
  // the module: 0.5 at the anchor, more on the side where the angle points,
  // over a length that is a part of the diagonal (gradient.c)
  float dx = (n[DT_APP_LINEAR_U0] - n[DT_APP_LINEAR_U1]) * size[0];
  float dy = (n[DT_APP_LINEAR_V0] - n[DT_APP_LINEAR_V1]) * size[1];
  const float length = hypotf(dx, dy);
  if(length < 1e-6f) dy = 1.0f, dx = 0.0f;
  g->anchor[0] = 0.5f * (n[DT_APP_LINEAR_U0] + n[DT_APP_LINEAR_U1]);
  g->anchor[1] = 0.5f * (n[DT_APP_LINEAR_V0] + n[DT_APP_LINEAR_V1]);
  g->rotation = -atan2f(dx, -dy) * 180.0f / M_PI_F;
  g->compression = CLAMP(0.5f * length / hypotf(size[0], size[1]), 0.001f, 1.0f);
  g->steepness = 0.0f;
  g->curvature = 0.0f;
  g->state = DT_MASKS_GRADIENT_STATE_LINEAR;
}

static void _linear_get(const dt_masks_point_gradient_t *g,
                        const float size[2],
                        float n[DT_APP_AREA_NUMBERS])
{
  const float v = -g->rotation * M_PI_F / 180.0f;
  const float half = g->compression * hypotf(size[0], size[1]);
  const float du = sinf(v) * half / size[0], dv = -cosf(v) * half / size[1];
  n[DT_APP_LINEAR_U0] = g->anchor[0] + du;
  n[DT_APP_LINEAR_V0] = g->anchor[1] + dv;
  n[DT_APP_LINEAR_U1] = g->anchor[0] - du;
  n[DT_APP_LINEAR_V1] = g->anchor[1] - dv;
}

// even a hard edge keeps a little, and a soft one a full center
#define SOFT_MIN 0.01f
#define SOFT_MAX 0.98f

static void _radial_set(dt_masks_point_ellipse_t *e,
                        const float n[DT_APP_AREA_NUMBERS])
{
  // the outline is where the effect ends
  const float full = 1.0f - CLAMP(n[DT_APP_RADIAL_SOFT] / 100.0f, SOFT_MIN, SOFT_MAX);
  e->center[0] = n[DT_APP_RADIAL_U];
  e->center[1] = n[DT_APP_RADIAL_V];
  e->radius[0] = MAX(n[DT_APP_RADIAL_RX], 0.002f) * full;
  e->radius[1] = MAX(n[DT_APP_RADIAL_RY], 0.002f) * full;
  e->rotation = n[DT_APP_RADIAL_ANGLE];
  e->border = 1.0f / full - 1.0f;
  e->flags = DT_MASKS_ELLIPSE_PROPORTIONAL;
}

static void _radial_get(const dt_masks_point_ellipse_t *e,
                        float n[DT_APP_AREA_NUMBERS])
{
  const gboolean part = e->flags & DT_MASKS_ELLIPSE_PROPORTIONAL;
  n[DT_APP_RADIAL_U] = e->center[0];
  n[DT_APP_RADIAL_V] = e->center[1];
  n[DT_APP_RADIAL_RX] = part ? e->radius[0] * (1.0f + e->border) : e->radius[0] + e->border;
  n[DT_APP_RADIAL_RY] = part ? e->radius[1] * (1.0f + e->border) : e->radius[1] + e->border;
  n[DT_APP_RADIAL_SOFT] = roundf(100.0f * (1.0f - e->radius[0] / MAX(n[DT_APP_RADIAL_RX], 1e-6f)));
  n[DT_APP_RADIAL_ANGLE] = e->rotation;
}

gboolean dt_app_area_get(const dt_app_area_t *area,
                         const float size[2],
                         float numbers[DT_APP_AREA_NUMBERS])
{
  memset(numbers, 0, DT_APP_AREA_NUMBERS * sizeof(float));
  const void *point = area->form && area->form->points ? area->form->points->data : NULL;
  if(!point) return FALSE;
  switch(area->kind)
  {
    case DT_APP_AREA_LINEAR: _linear_get(point, size, numbers); return TRUE;
    case DT_APP_AREA_RADIAL: _radial_get(point, numbers); return TRUE;
    case DT_APP_AREA_LIGHT: _light_get(point, numbers); return TRUE;
    case DT_APP_AREA_COLOR: _color_get(point, numbers); return TRUE;
    default: return FALSE;
  }
}

void dt_app_area_set(dt_app_area_t *area,
                     const float numbers[DT_APP_AREA_NUMBERS],
                     const float size[2])
{
  void *point = area->form && area->form->points ? area->form->points->data : NULL;
  if(!point) return;
  switch(area->kind)
  {
    case DT_APP_AREA_LINEAR: _linear_set(point, numbers, size); break;
    case DT_APP_AREA_RADIAL: _radial_set(point, numbers); break;
    case DT_APP_AREA_LIGHT: _light_set(point, numbers); break;
    case DT_APP_AREA_COLOR: _color_set(point, numbers); break;
    default: break;
  }
}

dt_app_area_t *dt_app_zone_add(dt_app_zone_t *zone,
                               const dt_app_area_kind_t kind,
                               const dt_app_combine_t combine,
                               const float numbers[DT_APP_AREA_NUMBERS],
                               const float size[2])
{
  static const struct { dt_masks_type_t type; size_t size; const char *name; } shapes[] =
  {
    [DT_APP_AREA_LINEAR] = { DT_MASKS_GRADIENT, sizeof(dt_masks_point_gradient_t),
                             "dégradé droit" },
    [DT_APP_AREA_RADIAL] = { DT_MASKS_ELLIPSE, sizeof(dt_masks_point_ellipse_t), "dégradé rond" },
    [DT_APP_AREA_LIGHT] = { DT_MASKS_PARAMETRIC, sizeof(dt_masks_point_parametric_t),
                            "plage de lumière" },
    [DT_APP_AREA_COLOR] = { DT_MASKS_PARAMETRIC, sizeof(dt_masks_point_parametric_t),
                            "plage de couleur" },
  };
  if(kind < DT_APP_AREA_LINEAR || kind > DT_APP_AREA_COLOR) return NULL;
  dt_app_area_t *a = _combined(zone, kind, combine);
  a->form = dt_masks_create(shapes[kind].type);
  a->form->formid = NO_MASKID; // given by dt_app_zone_write()
  g_strlcpy(a->form->name, shapes[kind].name, sizeof(a->form->name));
  void *point = calloc(1, shapes[kind].size);
  a->form->points = g_list_append(NULL, point);
  if(shapes[kind].type == DT_MASKS_PARAMETRIC)
  {
    dt_masks_point_parametric_t *p = point;
    dt_develop_blend_params_t usual;
    dt_develop_blend_init_blend_parameters(&usual, DEVELOP_BLEND_CS_RGB_SCENE);
    memcpy(p->blendif_parameters, usual.blendif_parameters, sizeof(p->blendif_parameters));
    memcpy(p->blendif_boost_factors, usual.blendif_boost_factors,
           sizeof(p->blendif_boost_factors));
    p->colorspace = DEVELOP_BLEND_CS_RGB_SCENE;
  }
  dt_app_area_set(a, numbers, size);
  return a;
}

dt_app_area_t *dt_app_zone_add_brush(dt_app_zone_t *zone,
                                     const dt_app_combine_t combine)
{
  dt_app_area_t *a = _combined(zone, DT_APP_AREA_BRUSH, combine);
  a->strokes = _areas_new();
  return a;
}

static dt_app_area_kind_t _kind(const dt_masks_form_t *form)
{
  if(form->type & DT_MASKS_GRADIENT) return DT_APP_AREA_LINEAR;
  if(form->type & DT_MASKS_ELLIPSE) return DT_APP_AREA_RADIAL;
  if(form->type & DT_MASKS_PIXEL_FORMS) return DT_APP_AREA_PIXELS;
  if((form->type & DT_MASKS_PARAMETRIC) && form->points)
  {
    const uint32_t channels = ((dt_masks_point_parametric_t *)form->points->data)->blendif & 0xffff;
    if(channels == 1u << DEVELOP_BLENDIF_GRAY_in) return DT_APP_AREA_LIGHT;
    if((channels | 1u << DEVELOP_BLENDIF_hz_in)
       == (1u << DEVELOP_BLENDIF_Cz_in | 1u << DEVELOP_BLENDIF_hz_in))
      return DT_APP_AREA_COLOR;
  }
  return DT_APP_AREA_OTHER;
}

dt_app_area_t *dt_app_zone_add_form(dt_app_zone_t *zone,
                                    const dt_app_combine_t combine,
                                    dt_masks_form_t *form)
{
  dt_app_area_t *a = _combined(zone, _kind(form), combine);
  a->form = form;
  return a;
}

void dt_app_area_set_form(dt_app_area_t *area,
                          dt_masks_form_t *form)
{
  if(area->form) dt_masks_free_form(area->form);
  area->form = form;
}

void dt_app_area_add_stroke(dt_app_area_t *brush,
                            const float *points,
                            const int count,
                            const float radius,
                            const float soft,
                            const gboolean erase)
{
  if(!brush->strokes || count < 1 || (erase && !brush->strokes->len)) return;
  dt_app_area_t *stroke = _append(brush->strokes, DT_APP_AREA_OTHER);
  stroke->factor = stroke->inverse = erase;
  const float r = MAX(radius, 1e-4f), around = MAX(soft, 0.0f);
  dt_masks_form_t *form = dt_masks_create(count == 1 ? DT_MASKS_CIRCLE : DT_MASKS_BRUSH);
  form->formid = NO_MASKID;
  g_strlcpy(form->name, erase ? "gomme" : "trait", sizeof(form->name));
  stroke->form = form;
  if(count == 1)
  {
    dt_masks_point_circle_t *p = calloc(1, sizeof(dt_masks_point_circle_t));
    p->center[0] = points[0];
    p->center[1] = points[1];
    p->radius = r;
    p->border = r * around;
    form->points = g_list_append(NULL, p);
    return;
  }
  // a curve through the points, as develop/lightroom.c makes it
  for(int i = count - 1; i >= 0; i--)
  {
    dt_masks_point_brush_t *p = calloc(1, sizeof(dt_masks_point_brush_t));
    const float *at = points + 2 * i;
    for(int k = 0; k < 2; k++)
    {
      const float before = i > 0 ? at[k - 2] : 2.0f * at[k] - at[k + 2];
      const float after = i < count - 1 ? at[k + 2] : 2.0f * at[k] - at[k - 2];
      p->corner[k] = at[k];
      p->ctrl1[k] = at[k] - (after - before) / 6.0f;
      p->ctrl2[k] = at[k] + (after - before) / 6.0f;
      p->border[k] = r * (1.0f + around);
    }
    p->density = 1.0f;
    p->hardness = CLAMP(1.0f / (1.0f + around), 0.05f, 1.0f);
    p->state = DT_MASKS_POINT_STATE_NORMAL;
    form->points = g_list_prepend(form->points, p);
  }
}

/* ---- to the groups of darktable ---- */

typedef struct _writer_t
{
  GList *made;  // the last one first
  GList *there; // the forms of the photo
} _writer_t;

static dt_mask_id_t _new_id(const _writer_t *w)
{
  dt_mask_id_t id = dt_masks_new_marker_id(w->there);
  while(dt_masks_get_from_id_ext(w->made, id)) id = dt_masks_new_marker_id(w->there);
  return id;
}

static dt_masks_form_t *_new_group(_writer_t *w,
                                   const dt_mask_id_t id,
                                   const char *name,
                                   const dt_masks_state_t operator)
{
  dt_masks_form_t *group = dt_masks_create(DT_MASKS_GROUP);
  group->formid = dt_is_valid_maskid(id) ? id : _new_id(w);
  g_strlcpy(group->name, name, sizeof(group->name));
  group->points = g_list_append(NULL, dt_masks_marker_new(w->there, group, operator));
  w->made = g_list_prepend(w->made, group);
  return group;
}

static void _put(dt_masks_form_t *group,
                 const dt_mask_id_t id,
                 const dt_app_area_t *a)
{
  dt_masks_point_group_t *m = calloc(1, sizeof(dt_masks_point_group_t));
  m->formid = id;
  m->parentid = group->formid;
  m->state = DT_MASKS_STATE_SHOW | DT_MASKS_STATE_USE
    | (a && a->inverse ? DT_MASKS_STATE_INVERSE : 0);
  m->opacity = a ? a->opacity : 1.0f;
  m->group_opacity = 1.0f;
  group->points = g_list_append(group->points, m);
}

static void _compose(_writer_t *w,
                     dt_masks_form_t *group,
                     const GPtrArray *areas);

static dt_mask_id_t _write_area(_writer_t *w,
                                const dt_app_area_t *a)
{
  if(a->strokes)
  {
    dt_masks_form_t *group = _new_group(w, NO_MASKID, GROUP_BRUSH, 0);
    const dt_mask_id_t id = group->formid;
    _compose(w, group, a->strokes);
    return id;
  }
  dt_masks_form_t *form = dt_masks_dup_masks_form(a->form);
  if(!dt_is_valid_maskid(form->formid) || dt_masks_get_from_id_ext(w->made, form->formid))
    form->formid = _new_id(w);
  w->made = g_list_prepend(w->made, form);
  return form->formid;
}

static gboolean _is_empty(const dt_app_area_t *a)
{
  return a->strokes && !a->strokes->len;
}

static void _compose(_writer_t *w,
                     dt_masks_form_t *group,
                     const GPtrArray *areas)
{
  // each area once, even when several products read it
  GArray *ids = g_array_new(FALSE, FALSE, sizeof(dt_mask_id_t));
  GPtrArray *used = g_ptr_array_new();
  for(guint i = 0; i < areas->len; i++)
  {
    dt_app_area_t *a = g_ptr_array_index(areas, i);
    if(_is_empty(a)) continue;
    const dt_mask_id_t id = _write_area(w, a);
    g_array_append_val(ids, id);
    g_ptr_array_add(used, a);
  }
#define AREA(i) ((const dt_app_area_t *)g_ptr_array_index(used, i))
#define ID(i) g_array_index(ids, dt_mask_id_t, i)
  guint i = 0;
  while(i < used->len)
  {
    guint end = i + 1;
    while(end < used->len && !AREA(end)->factor) end++;
    if(end == used->len)
    {
      for(guint k = i; k < end; k++) _put(group, ID(k), AREA(k));
      break;
    }
    dt_masks_form_t *product =
      _new_group(w, NO_MASKID, GROUP_TAKEN, DT_MASKS_STATE_FLEXI_PRODUCT);
    _put(group, product->formid, NULL);
    if(end == i + 1)
      _put(product, ID(i), AREA(i));
    else
    {
      dt_masks_form_t *added = _new_group(w, NO_MASKID, GROUP_ADDED, 0);
      _put(product, added->formid, NULL);
      for(guint k = i; k < end; k++) _put(added, ID(k), AREA(k));
    }
    for(guint k = end; k < used->len; k++)
      if(AREA(k)->factor) _put(product, ID(k), AREA(k));
    i = end;
    while(i < used->len && AREA(i)->factor) i++;
  }
#undef AREA
#undef ID
  g_array_free(ids, TRUE);
  g_ptr_array_free(used, TRUE);
}

GList *dt_app_zone_write(const dt_app_zone_t *zone,
                         GList *forms,
                         const dt_mask_id_t root,
                         const char *name)
{
  gboolean empty = TRUE;
  for(guint i = 0; i < zone->areas->len; i++)
    empty = empty && _is_empty(g_ptr_array_index(zone->areas, i));
  if(empty) return NULL;
  _writer_t w = { NULL, forms };
  dt_masks_form_t *group = _new_group(&w, root, name, 0);
  if(zone->inverted) dt_masks_group_marker(group)->state |= DT_MASKS_STATE_OP_INVERT;
  _compose(&w, group, zone->areas);
  return g_list_reverse(w.made);
}

GList *dt_app_zone_write_link(GList *forms,
                              const char *op,
                              const int multi_priority,
                              const dt_mask_id_t root,
                              const char *name)
{
  _writer_t w = { NULL, forms };
  dt_masks_form_t *group = _new_group(&w, root, name, 0);
  dt_masks_form_t *link = dt_masks_create(DT_MASKS_RASTER);
  link->formid = _new_id(&w);
  g_strlcpy(link->name, "zone du masque", sizeof(link->name));
  dt_masks_point_raster_t *p = calloc(1, sizeof(dt_masks_point_raster_t));
  g_strlcpy(p->source, op, sizeof(p->source));
  p->instance = multi_priority;
  p->id = BLEND_RASTER_ID;
  link->points = g_list_append(NULL, p);
  w.made = g_list_prepend(w.made, link);
  _put(group, link->formid, NULL);
  return g_list_reverse(w.made);
}

/* ---- and back ---- */

#define NOT_OURS (DT_MASKS_STATE_HIDDEN | DT_MASKS_STATE_DISABLE | DT_MASKS_STATE_GROUP_MARKER)

static gboolean _is_group(const dt_masks_form_t *form,
                          const char *name,
                          const dt_masks_state_t operator)
{
  const dt_masks_point_group_t *marker = dt_masks_group_marker(form);
  return marker && !strcmp(form->name, name) && marker->group_opacity == 1.0f
    && !marker->refinement.enabled
    && (marker->state & (DT_MASKS_STATE_FLEXI_OP | DT_MASKS_STATE_OP)) == operator;
}

static gboolean _decompose(GList *forms,
                           const dt_masks_form_t *group,
                           GPtrArray *areas,
                           const gboolean strokes);

// one member as an area at the end of the list
static gboolean _read_member(GList *forms,
                             const dt_masks_point_group_t *m,
                             GPtrArray *areas,
                             const gboolean factor,
                             const gboolean strokes)
{
  const dt_masks_form_t *form = dt_masks_get_from_id_ext(forms, m->formid);
  if(!form || (m->state & NOT_OURS) || m->refinement.enabled) return FALSE;
  dt_app_area_t *a = _append(areas, strokes ? DT_APP_AREA_OTHER : _kind(form));
  a->factor = factor;
  a->inverse = (m->state & DT_MASKS_STATE_INVERSE) != 0;
  a->opacity = m->opacity;
  if(!(form->type & DT_MASKS_GROUP))
  {
    a->form = dt_masks_dup_masks_form(form);
    return TRUE;
  }
  if(strokes || !_is_group(form, GROUP_BRUSH, 0)) return FALSE;
  a->kind = DT_APP_AREA_BRUSH;
  a->strokes = _areas_new();
  return _decompose(forms, form, a->strokes, TRUE);
}

static gboolean _read_members(GList *forms,
                              const GList *from,
                              const int count,
                              GPtrArray *areas,
                              const gboolean factor,
                              const gboolean strokes)
{
  for(int i = 0; from && (count < 0 || i < count); from = g_list_next(from), i++)
    if(!_read_member(forms, from->data, areas, factor, strokes)) return FALSE;
  return TRUE;
}

static const dt_masks_form_t *_product(GList *forms,
                                       const GList *l)
{
  const dt_masks_point_group_t *m = l ? l->data : NULL;
  const dt_masks_form_t *form = m ? dt_masks_get_from_id_ext(forms, m->formid) : NULL;
  return form && (form->type & DT_MASKS_GROUP)
         && _is_group(form, GROUP_TAKEN, DT_MASKS_STATE_FLEXI_PRODUCT)
         && g_list_length(form->points) > 2 ? form : NULL;
}

static gboolean _decompose(GList *forms,
                           const dt_masks_form_t *group,
                           GPtrArray *areas,
                           const gboolean strokes)
{
  const GList *l = group->points->next; // after its marker
  for(; _product(forms, l); l = g_list_next(l))
  {
    // the marker, what was added, what was taken from it since
    const dt_masks_form_t *product = _product(forms, l);
    const GList *added = product->points->next;
    const dt_masks_point_group_t *first = added->data;
    const dt_masks_form_t *several = dt_masks_get_from_id_ext(forms, first->formid);
    if(several && (several->type & DT_MASKS_GROUP) && _is_group(several, GROUP_ADDED, 0))
    {
      if(!_read_members(forms, several->points->next, -1, areas, FALSE, strokes)) return FALSE;
    }
    else if(!_read_member(forms, first, areas, FALSE, strokes))
      return FALSE;
    // those that the next product has too came after what it adds
    const dt_masks_form_t *next = _product(forms, l->next);
    const int later = next ? (int)g_list_length(next->points) - 2 : 0;
    const int here = (int)g_list_length(product->points) - 2 - later;
    if(here < 1 || !_read_members(forms, added->next, here, areas, TRUE, strokes)) return FALSE;
  }
  return _read_members(forms, l, -1, areas, FALSE, strokes) && areas->len;
}

// the same groups, whatever the ids of those that have no name for a person
static gboolean _same_group(GList *a_forms,
                            const dt_masks_form_t *a,
                            GList *b_forms,
                            const dt_masks_form_t *b,
                            const int depth)
{
  if(!a || !b || a->type != b->type || strcmp(a->name, b->name) || depth > DT_MASKS_NESTING_MAX)
    return FALSE;
  if(!(a->type & DT_MASKS_GROUP)) return a->formid == b->formid;
  const GList *l = a->points, *k = b->points;
  for(; l && k; l = g_list_next(l), k = g_list_next(k))
  {
    const dt_masks_point_group_t *p = l->data, *q = k->data;
    if(p->state != q->state || p->opacity != q->opacity || p->group_opacity != q->group_opacity)
      return FALSE;
    if(!dt_masks_point_is_marker(p)
       && !_same_group(a_forms, dt_masks_get_from_id_ext(a_forms, p->formid),
                       b_forms, dt_masks_get_from_id_ext(b_forms, q->formid), depth + 1))
      return FALSE;
  }
  return !l && !k;
}

static void _free_form(gpointer form)
{
  dt_masks_free_form(form);
}

dt_app_zone_t *dt_app_zone_read(GList *forms,
                                const dt_masks_form_t *root)
{
  const dt_masks_point_group_t *marker = dt_masks_group_marker(root);
  if(!marker) return NULL;
  dt_app_zone_t *zone = dt_app_zone_new();
  zone->inverted = (marker->state & DT_MASKS_STATE_OP_INVERT) != 0;
  gboolean ours = _decompose(forms, root, zone->areas, FALSE);
  if(ours)
  {
    GList *again = dt_app_zone_write(zone, NULL, root->formid, root->name);
    ours = again && _same_group(forms, root, again, again->data, 0);
    g_list_free_full(again, _free_form);
  }
  if(ours) return zone;
  dt_app_zone_free(zone);
  return NULL;
}

static gboolean _collect(const dt_masks_point_group_t *pt,
                         const dt_masks_form_t *form,
                         const dt_masks_form_t *owner,
                         void *data)
{
  GArray *ids = data;
  if(!form) return FALSE;
  for(guint i = 0; i < ids->len; i++)
    if(g_array_index(ids, dt_mask_id_t, i) == form->formid) return FALSE;
  g_array_append_val(ids, form->formid);
  return FALSE;
}

GArray *dt_app_zone_ids(GList *forms,
                        const dt_masks_form_t *root)
{
  GArray *ids = g_array_new(FALSE, FALSE, sizeof(dt_mask_id_t));
  if(!root) return ids;
  g_array_append_val(ids, root->formid);
  dt_masks_group_walk(forms, root, _collect, ids);
  return ids;
}

/* ---- temperature ---- */

#define WARMEST 10000.0 // the end of the slider of the whole photo

static const dt_app_camera_t *_daylight(void)
{
  static dt_app_camera_t camera;
  static gsize ready = 0;
  if(g_once_init_enter(&ready))
  {
    dt_app_camera_init(&camera, NULL, (const double[3]){ 1.0, 1.0, 1.0 });
    g_once_init_leave(&ready, 1);
  }
  return &camera;
}

double dt_app_warmth_kelvin(const double warmth)
{
  // equal steps for the eye are equal steps of the inverse
  const double middle = 1e6 / _daylight()->kelvin, end = 1e6 / WARMEST;
  return 1e6 / (middle + (end - middle) * CLAMP(warmth, -100.0, 100.0) / 100.0);
}

void dt_app_warmth_gains(const double warmth,
                         double gains[3])
{
  const dt_app_camera_t *camera = _daylight();
  gains[0] = gains[1] = gains[2] = 1.0;
  if(warmth == 0.0) return;
  dt_app_wb_multipliers(camera, dt_app_warmth_kelvin(warmth) - camera->kelvin + camera->shown,
                        0.0, gains);
}

double dt_app_warmth_from_gains(const double gains[3])
{
  // warmer at each step: what the long waves get over what the short ones do
  const double wanted = log(MAX(gains[0], 1e-6) / MAX(gains[2], 1e-6));
  double low = -100.0, high = 100.0;
  for(int i = 0; i < 40; i++)
  {
    const double middle = 0.5 * (low + high);
    double g[3];
    dt_app_warmth_gains(middle, g);
    if(log(g[0] / g[2]) < wanted) low = middle; else high = middle;
  }
  return 0.5 * (low + high);
}

/* ---- names ---- */

gchar *dt_app_mask_new_name(const char *base,
                            const GList *names)
{
  for(int n = 1;; n++)
  {
    gchar *name = n == 1 ? g_strdup(base) : g_strdup_printf("%s %d", base, n);
    gboolean taken = FALSE;
    for(const GList *l = names; l; l = g_list_next(l)) taken = taken || !strcmp(l->data, name);
    if(!taken) return name;
    g_free(name);
  }
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
