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

#include "gui/app/retouche/corrections.h"
#include "control/control.h"
#include "develop/blend.h"
#include "develop/develop.h"
#include "develop/imageop.h"
#include "develop/masks.h"
#include "develop/pixelpipe_hb.h"
#include "gui/app/app_shell.h"
#include "gui/app/retouche/screen.h"
#include "gui/app/retouche/source.h"

/* ---- the parameters of the retouch module, version 3 (iop/retouch.c) ---- */

#define VERSION 3
#define PER_PASS 300 // RETOUCH_NO_FORMS

typedef enum _algorithm_t
{
  NOTHING = 0,
  CLONE = 1,
  HEAL = 2,
} _algorithm_t;

typedef struct _shape_t
{
  dt_mask_id_t id;
  int scale;
  int algorithm;
  int blur_type;
  float blur_radius;
  int fill_mode;
  float fill_color[3];
  float fill_brightness;
  int distort_mode;
} _shape_t;

typedef struct _params_t
{
  _shape_t shapes[PER_PASS];
  int algorithm;
  int num_scales, curr_scale, merge_from_scale;
  float preview_levels[3];
  int blur_type;
  float blur_radius;
  int fill_mode;
  float fill_color[3];
  float fill_brightness;
  int max_heal_iter;
} _params_t;

/* A shape belongs to one scale: 0 is the photo itself, 1 to 15 those of the
   wavelets, and the one after the last that is used is what remains. Ours are
   on the photo. The module only draws the shapes of the scales it has, whatever
   their number is set to later: this one, after all of them, turns a shape off
   without losing anything of it (rt_process_forms() of iop/retouch.c). */
#define SCALE_OFF 17

/* The tool that made a shape is in its name: "effacer 3". darktable shows
   names in its masks panel, and nothing else reads them. */
static const char *const _names[] = { "effacer", "corriger", "cloner" };

#define CHOSEN 32

typedef struct _memory_t
{
  gboolean by_hand;
  // the sources the app chose, from its first point. A source is told by its
  // place: after an undo it may again be one chosen by hand
  int chosen;
  struct
  {
    float at[2];
    gboolean doubt;
  } by_app[CHOSEN];
  // those it had, from its first point: they are not proposed again
  int count;
  float had[DT_APP_SOURCE_MAX][2];
  // the areas that were fitted: radius and soft, then those asked for
  int areas;
  float area[CHOSEN][4];
} _memory_t;

static GHashTable *_memory = NULL;
static int _level = 0;             // of begin()
static gboolean _recording = FALSE;
static GList *_before = NULL;      // those that begin() to end() changes, as they were
static dt_mask_id_t _left_out = NO_MASKID;
static float _left_out_opacity = 1.0f;

static _memory_t *_remembered(const dt_mask_id_t id)
{
  if(!_memory) _memory = g_hash_table_new_full(NULL, NULL, NULL, g_free);
  _memory_t *m = g_hash_table_lookup(_memory, GINT_TO_POINTER(id));
  if(!m)
  {
    m = g_new0(_memory_t, 1);
    g_hash_table_insert(_memory, GINT_TO_POINTER(id), m);
  }
  return m;
}

// where in by_app the source of c is, or -1
static int _by_app(const _memory_t *m,
                   const dt_app_correction_t *c)
{
  for(int i = MIN(m->chosen, CHOSEN) - 1; i >= 0; i--)
    if(fabsf(c->source[0] - c->points[0] - m->by_app[i].at[0]) < 2e-6f
       && fabsf(c->source[1] - c->points[1] - m->by_app[i].at[1]) < 2e-6f)
      return i;
  return -1;
}

// where in area the one of c is, or -1
static int _fitted(const _memory_t *m,
                   const dt_app_correction_t *c)
{
  for(int i = MIN(m->areas, CHOSEN) - 1; i >= 0; i--)
    if(fabsf(c->radius - m->area[i][0]) < 1e-6f && fabsf(c->soft - m->area[i][1]) < 1e-4f)
      return i;
  return -1;
}

static void _remember(const dt_app_correction_t *c)
{
  _memory_t *of = _remembered(c->id);
  int area = _fitted(of, c);
  if(area >= 0 || c->radius != c->asked_radius || c->soft != c->asked_soft)
  {
    if(area < 0) area = of->areas++ % CHOSEN;
    const float values[] = { c->radius, c->soft, c->asked_radius, c->asked_soft };
    memcpy(of->area[area], values, sizeof(values));
  }
  if(c->by_hand) of->by_hand = TRUE;
  if(!c->auto_source) return;
  _memory_t *m = _remembered(c->id);
  int i = _by_app(m, c);
  if(i < 0) i = m->chosen++ % CHOSEN;
  for(int k = 0; k < 2; k++) m->by_app[i].at[k] = c->source[k] - c->points[k];
  m->by_app[i].doubt = c->doubt;
}

/* ---- the passes ---- */

static dt_develop_t *_dev(void)
{
  dt_develop_t *dev = darktable.develop;
  return dt_app_view() == DT_APP_PHOTO && dev && !dev->gui_leaving && dev->iop
         && dt_is_valid_imgid(dev->image_storage.id) ? dev : NULL;
}

/* While a pipe reads the history, it sets each module back to its defaults and
   replays it (dt_dev_pixelpipe_synch_all()): a module then has no shapes for
   some milliseconds. All that looks at them does it with this lock, which the
   pipes hold, and which may be taken again by the same thread. */
static void _lock(dt_develop_t *dev) ACQUIRE(dev->history_mutex)
{
  dt_pthread_mutex_lock(&dev->history_mutex);
}

static void _unlock(dt_develop_t *dev) RELEASE(dev->history_mutex)
{
  dt_pthread_mutex_unlock(&dev->history_mutex);
}

// in the order they are applied
static GList *_passes(dt_develop_t *dev)
{
  GList *passes = NULL;
  for(GList *l = dev->iop; l; l = g_list_next(l))
  {
    dt_iop_module_t *m = l->data;
    if(!strcmp(m->op, "retouch") && m->version() == VERSION && m->params_size == sizeof(_params_t)
       && m->iop_order != INT_MAX)
      passes = g_list_append(passes, m);
  }
  return passes;
}

static dt_masks_form_t *_group(dt_develop_t *dev,
                               const dt_iop_module_t *m)
{
  dt_masks_form_t *g = dt_masks_get_from_id(dev, m->blend_params->mask_id);
  return g && (g->type & DT_MASKS_GROUP) ? g : NULL;
}

static _shape_t *_shape(dt_iop_module_t *m,
                        const dt_mask_id_t id)
{
  _params_t *p = m->params;
  for(int i = 0; i < PER_PASS; i++)
    if(p->shapes[i].id == id) return p->shapes + i;
  return NULL;
}

// those made in darktable on a scale of the wavelets correct only a part of what
// is under them, often nothing that is seen: they are left to darktable
static gboolean _is_ours(const _shape_t *shape)
{
  return shape->scale == 0 || shape->scale == SCALE_OFF;
}

typedef struct _found_t
{
  dt_iop_module_t *module;
  int pass;
  dt_masks_form_t *group, *form;
  dt_masks_point_group_t *member;
  _shape_t *shape;
  gboolean closed; // not on screen: nothing is remembered of it
} _found_t;

static gboolean _find_any(dt_develop_t *dev,
                          const dt_mask_id_t id,
                          _found_t *f)
{
  *f = (_found_t){ 0 };
  if(!dt_is_valid_maskid(id)) return FALSE;
  GList *passes = _passes(dev);
  int pass = 0;
  for(GList *l = passes; l && !f->form; l = g_list_next(l))
  {
    pass++;
    dt_masks_form_t *group = _group(dev, l->data);
    for(GList *k = group ? group->points : NULL; k; k = g_list_next(k))
    {
      dt_masks_point_group_t *member = k->data;
      if(member->formid != id) continue;
      f->module = l->data;
      f->pass = pass;
      f->group = group;
      f->member = member;
      f->shape = _shape(l->data, id);
      f->form = f->shape ? dt_masks_get_from_id(dev, id) : NULL;
      break;
    }
  }
  g_list_free(passes);
  return f->form != NULL;
}

static gboolean _find(dt_develop_t *dev,
                      const dt_mask_id_t id,
                      _found_t *f)
{
  return _find_any(dev, id, f) && _is_ours(f->shape);
}

static int _size_of(dt_develop_t *dev,
                    const dt_iop_module_t *m)
{
  _lock(dev);
  const dt_masks_form_t *group = _group(dev, m);
  const int count = group ? g_list_length(group->points) : 0;
  _unlock(dev);
  return count;
}

/* ---- from a shape and to a shape ---- */

// the part of the width of a brush that does not fade. darktable allows none
static float _full(const float hardness)
{
  return CLAMPS(hardness, 0.05f, 1.0f);
}

static dt_app_correction_t *_read(const _found_t *f)
{
  const dt_masks_form_t *form = f->form;
  const int count = (form->type & (DT_MASKS_BRUSH | DT_MASKS_PATH)) ? g_list_length(form->points) : 1;
  if(!form->points) return NULL;
  dt_app_correction_t *c = g_new0(dt_app_correction_t, 1);
  c->id = form->formid;
  c->points = g_new(float, 2 * count);
  c->tool = DT_APP_OTHER;
  if(form->type & (DT_MASKS_BRUSH | DT_MASKS_CIRCLE))
  {
    if(f->shape->algorithm == CLONE)
      c->tool = DT_APP_CLONE;
    else if(f->shape->algorithm == HEAL)
      c->tool = g_str_has_prefix(form->name, _names[DT_APP_ERASE]) ? DT_APP_ERASE : DT_APP_HEAL;
  }

  float widest = 0.0f;
  for(const GList *l = form->points; l && c->count < count; l = g_list_next(l))
  {
    const float *at = NULL;
    if(form->type & DT_MASKS_BRUSH)
    {
      const dt_masks_point_brush_t *p = l->data;
      at = p->corner;
      const float edge = 0.5f * (p->border[0] + p->border[1]);
      if(edge > widest)
      {
        widest = edge;
        c->radius = edge * _full(p->hardness);
        c->soft = 1.0f / _full(p->hardness) - 1.0f;
      }
    }
    else if(form->type & DT_MASKS_CIRCLE)
    {
      const dt_masks_point_circle_t *p = l->data;
      at = p->center;
      c->radius = p->radius;
      c->soft = p->radius > 0.0f ? p->border / p->radius : 0.0f;
    }
    else if(form->type & DT_MASKS_ELLIPSE)
    {
      const dt_masks_point_ellipse_t *p = l->data;
      at = p->center;
      c->radius = MAX(p->radius[0], p->radius[1]);
    }
    else if(form->type & DT_MASKS_PATH)
    {
      const dt_masks_point_path_t *p = l->data;
      at = p->corner;
      c->radius = MAX(c->radius, p->border[0]);
    }
    if(!at) break;
    c->points[2 * c->count] = at[0];
    c->points[2 * c->count + 1] = at[1];
    c->count++;
  }
  if(!c->count)
  {
    dt_app_correction_free(c);
    return NULL;
  }
  c->opacity = !f->closed && f->member->formid == _left_out ? _left_out_opacity : f->member->opacity;
  c->source[0] = form->source[0];
  c->source[1] = form->source[1];
  c->disabled = f->shape->scale == SCALE_OFF;
  c->pass = f->pass;
  c->asked_radius = c->radius;
  c->asked_soft = c->soft;
  const dt_masks_point_brush_t *first = form->points->data;
  c->clicked = c->count == 1
               || ((form->type & DT_MASKS_BRUSH) && first->state == DT_MASKS_POINT_STATE_USER
                   && g_str_has_prefix(form->name, _names[c->tool == DT_APP_ERASE ? DT_APP_ERASE : DT_APP_HEAL]));
  if(f->closed) return c;
  const _memory_t *m = _remembered(c->id);
  const int chosen = _by_app(m, c);
  c->auto_source = chosen >= 0;
  c->by_hand = chosen < 0 && m->by_hand;
  c->doubt = chosen >= 0 && m->by_app[chosen].doubt;
  const int area = _fitted(m, c);
  c->asked_radius = area < 0 ? c->radius : m->area[area][2];
  c->asked_soft = area < 0 ? c->soft : m->area[area][3];
  return c;
}

static void _write_points(dt_masks_form_t *form,
                          const dt_app_correction_t *c)
{
  const float radius = MAX(c->radius, 1e-5f);
  const float soft = MAX(c->soft, 0.0f);
  g_list_free_full(form->points, free);
  form->points = NULL;
  const dt_masks_type_t kind = c->count > 1 ? DT_MASKS_BRUSH : DT_MASKS_CIRCLE;
  if(!(form->type & kind))
  {
    dt_masks_form_t *other = dt_masks_create(kind | DT_MASKS_CLONE);
    form->type = other->type;
    form->functions = other->functions;
    dt_masks_free_form(other);
  }
  if(kind == DT_MASKS_CIRCLE)
  {
    dt_masks_point_circle_t *p = calloc(1, sizeof(dt_masks_point_circle_t));
    p->center[0] = c->points[0];
    p->center[1] = c->points[1];
    p->radius = radius;
    p->border = radius * soft;
    form->points = g_list_append(NULL, p);
    return;
  }
  // the curve goes through the points, as _spot_to_brush() of
  // develop/lightroom.c does
  const int last = c->count - 1;
  for(int i = 0; i <= last; i++)
  {
    dt_masks_point_brush_t *p = calloc(1, sizeof(dt_masks_point_brush_t));
    const float *at = c->points + 2 * i;
    for(int k = 0; k < 2; k++)
    {
      const float before = i > 0 ? at[k - 2] : 2.0f * at[k] - at[k + 2];
      const float after = i < last ? at[k + 2] : 2.0f * at[k] - at[k - 2];
      p->corner[k] = at[k];
      p->ctrl1[k] = at[k] - (after - before) / 6.0f;
      p->ctrl2[k] = at[k] + (after - before) / 6.0f;
      p->border[k] = radius * (1.0f + soft);
    }
    p->density = 1.0f;
    p->hardness = 1.0f / (1.0f + soft);
    // how an area around two dusts is told from a stroke in another session. It
    // only says that these control points are kept, and they are the same ones
    p->state = !i && c->clicked ? DT_MASKS_POINT_STATE_USER : DT_MASKS_POINT_STATE_NORMAL;
    form->points = g_list_prepend(form->points, p);
  }
  form->points = g_list_reverse(form->points);
}

// a name given in darktable is not
static gboolean _named_by_app(const dt_masks_form_t *form)
{
  for(int i = 0; i < G_N_ELEMENTS(_names); i++)
    if(g_str_has_prefix(form->name, _names[i])) return TRUE;
  return !form->name[0];
}

static void _write_name(const dt_develop_t *dev,
                        dt_masks_form_t *form,
                        const dt_app_correction_tool_t tool)
{
  const char *name = _names[tool];
  if(g_str_has_prefix(form->name, name) || !_named_by_app(form)) return;
  int most = 0;
  const size_t length = strlen(name);
  for(const GList *l = dev->forms; l; l = g_list_next(l))
  {
    const dt_masks_form_t *f = l->data;
    if(g_str_has_prefix(f->name, name)) most = MAX(most, atoi(f->name + length));
  }
  snprintf(form->name, sizeof(form->name), "%s %d", name, most + 1);
}

static gboolean _same(const float a,
                      const float b)
{
  return fabsf(a - b) <= 1e-6f * MAX(fabsf(a), fabsf(b));
}

// as far for all of them
static gboolean _only_moved(const dt_app_correction_t *from,
                            const dt_app_correction_t *to)
{
  if(from->count != to->count) return FALSE;
  for(int i = 2; i < 2 * to->count; i++)
    if(fabsf((to->points[i] - from->points[i]) - (to->points[i % 2] - from->points[i % 2])) > 5e-6f)
      return FALSE;
  return TRUE;
}

static void _move_points(dt_masks_form_t *form,
                         const float dx,
                         const float dy)
{
  if(dx == 0.0f && dy == 0.0f) return;
  // every point begins with a place; the corners also have two handles
  const int places = (form->type & (DT_MASKS_PATH | DT_MASKS_BRUSH)) ? 3 : 1;
  for(GList *l = form->points; l; l = g_list_next(l))
  {
    float *p = l->data;
    for(int i = 0; i < places; i++)
    {
      p[2 * i] += dx;
      p[2 * i + 1] += dy;
    }
  }
}

// a brush of darktable may be wider here and there: it stays so
static void _resize(dt_masks_form_t *form,
                    const float ratio,
                    const gboolean soften,
                    const float soft)
{
  for(GList *l = form->points; l; l = g_list_next(l))
  {
    if(form->type & DT_MASKS_CIRCLE)
    {
      dt_masks_point_circle_t *p = l->data;
      p->radius *= ratio;
      p->border = soften ? p->radius * soft : p->border * ratio;
    }
    else if(form->type & DT_MASKS_BRUSH)
    {
      dt_masks_point_brush_t *p = l->data;
      const float wider = ratio * (soften ? _full(p->hardness) * (1.0f + soft) : 1.0f);
      p->border[0] *= wider;
      p->border[1] *= wider;
      if(soften) p->hardness = 1.0f / (1.0f + soft);
    }
  }
}

/* Only what differs from what is there: a shape made in darktable has more to
   it than c tells. */
static void _write(const dt_develop_t *dev,
                   _found_t *f,
                   const dt_app_correction_t *c)
{
  dt_masks_form_t *form = f->form;
  dt_app_correction_t *now = form->points ? _read(f) : NULL;
  const gboolean ours = c->tool != DT_APP_OTHER;
  if(now && (_only_moved(now, c) || !ours))
  {
    _move_points(form, c->points[0] - now->points[0], c->points[1] - now->points[1]);
    const gboolean resized = now->radius > 0.0f && !_same(c->radius, now->radius);
    const gboolean softened = !_same(c->soft, now->soft);
    if(ours && (resized || softened))
      _resize(form, resized ? MAX(c->radius, 1e-5f) / now->radius : 1.0f, softened,
              MAX(c->soft, 0.0f));
  }
  else
    _write_points(form, c);

  if(ours && (!now || now->tool != c->tool))
  {
    _write_name(dev, form, c->tool);
    f->shape->algorithm = c->tool == DT_APP_CLONE ? CLONE : HEAL;
  }
  form->source[0] = c->source[0];
  form->source[1] = c->source[1];
  if(!now || c->opacity != now->opacity) f->member->opacity = CLAMPS(c->opacity, 0.0f, 1.0f);
  if(c->disabled)
    f->shape->scale = SCALE_OFF;
  else if(f->shape->scale == SCALE_OFF)
    f->shape->scale = 0;
  dt_app_correction_free(now);
}

/* ---- the history ---- */

void dt_app_corrections_begin(void)
{
  dt_app_correction_leave_out(NO_MASKID);
  _level++;
}

static void _fit_around(void);

void dt_app_corrections_end(void)
{
  if(_level == 1 && _before) _fit_around();
  if(!_level || --_level) return;
  if(_recording && darktable.develop) dt_dev_undo_end_record(darktable.develop);
  _recording = FALSE;
}

// what was there is only copied once something changes: a gesture that
// changes nothing is not a step
static void _record(dt_develop_t *dev)
{
  if(!_recording) dt_dev_undo_start_record(dev);
  _recording = TRUE;
}

/* What a pipe keeps of its last run is found by the parameters of the modules,
   and those of the shapes only count while the module has its mask on or the
   focus (dt_iop_commit_params() of develop/imageop.c). Here it has neither: a
   shape that only moved would show the photo of before.
   With history_mutex: the pipes copy the shapes under it. */
static void _outdate(dt_develop_t *dev,
                     const dt_iop_module_t *module)
{
  dt_dev_pixelpipe_t *pipes[] = { dev->full.pipe, dev->preview_pipe, dev->preview2.pipe };
  for(int i = 0; i < G_N_ELEMENTS(pipes); i++)
    if(pipes[i]) pipes[i]->cache_obsolete_order =
      MIN(pipes[i]->cache_obsolete_order, (uint32_t)MAX(0, module->iop_order));
}

static void _show(dt_develop_t *dev)
{
  dt_dev_pipe_synch_all(dev);
  dt_dev_invalidate_all(dev);
  dt_control_queue_redraw_center();
}

// with history_mutex, as dt_dev_add_masks_history_item() does
static void _commit(dt_develop_t *dev,
                    dt_iop_module_t *module)
{
  // off once empty: it would still be computed, and count as a setting
  const gboolean used = dt_is_valid_maskid(module->blend_params->mask_id);
  if(!used)
  {
    module->enabled = FALSE;
    if(module->off)
    {
      DT_ENTER_GUI_UPDATE();
      dt_iop_gui_set_enable_button(module);
      DT_LEAVE_GUI_UPDATE();
    }
  }
  // one that was turned off in darktable stays so
  dt_dev_add_masks_history_item_ext(dev, module, used && module->enabled, FALSE);
  _outdate(dev, module);
}

/* ---- sources ---- */

#define MAP_SIDE 420
#define MAP_AREA 600000

typedef struct _around_t
{
  dt_app_source_map_t map;
  float *rgb;
  uint8_t *state;
  float left, top, pixel; // in pixels of the original
} _around_t;

static void _mark(_around_t *a,
                  const dt_app_correction_t *c,
                  const int width,
                  const int height)
{
  const float side = MIN(width, height);
  const float radius = dt_app_correction_edge(c) * side / a->pixel + 1.0f;
  for(int i = 0; i < c->count; i++)
  {
    const float x = (c->points[2 * i] * width - a->left) / a->pixel;
    const float y = (c->points[2 * i + 1] * height - a->top) / a->pixel;
    // the line from the point before, in steps shorter than the disc
    float dx = 0.0f, dy = 0.0f;
    int steps = 1;
    if(i)
    {
      dx = x - (c->points[2 * i - 2] * width - a->left) / a->pixel;
      dy = y - (c->points[2 * i - 1] * height - a->top) / a->pixel;
      steps = CLAMP((int)(hypotf(dx, dy) / MAX(1.0f, 0.5f * radius)) + 1, 1, 8192);
    }
    for(int s = 0; s < steps; s++)
    {
      const float cx = x - dx * s / steps, cy = y - dy * s / steps;
      if(!(cx + radius >= 0 && cy + radius >= 0 && cx - radius < a->map.width
           && cy - radius < a->map.height))
        continue;
      for(int k = MAX(0, (int)(cy - radius)); k <= MIN(a->map.height - 1, (int)(cy + radius)); k++)
        for(int j = MAX(0, (int)(cx - radius)); j <= MIN(a->map.width - 1, (int)(cx + radius)); j++)
        {
          uint8_t *state = a->state + (size_t)k * a->map.width + j;
          if(!*state && hypotf(j - cx, k - cy) <= radius) *state = DT_APP_SOURCE_DIRTY;
        }
    }
  }
}

static int _sources(const dt_app_correction_t *c,
                    const dt_app_sampler_t *sampler,
                    const GList *others,
                    const dt_app_correction_t *pending,
                    const int pending_count,
                    dt_app_source_t *found,
                    const int max,
                    float *pixel)
{
  int width, height;
  if(!dt_app_photo_size(&width, &height)) return 0;
  const float side = MIN(width, height);
  const float radius = dt_app_correction_edge(c) * side;

  float x0 = FLT_MAX, y0 = FLT_MAX, x1 = -FLT_MAX, y1 = -FLT_MAX;
  for(int i = 0; i < c->count; i++)
  {
    x0 = MIN(x0, c->points[2 * i] * width);
    x1 = MAX(x1, c->points[2 * i] * width);
    y0 = MIN(y0, c->points[2 * i + 1] * height);
    y1 = MAX(y1, c->points[2 * i + 1] * height);
  }
  // an object is larger than a spot and stands on something: look farther. For
  // a line, however long, that is beside it: the photo changes with the distance
  const float reach = MAX(24.0f, (c->tool == DT_APP_ERASE ? 12.0f : 8.0f) * radius);
  _around_t a = { 0 };
  a.left = x0 - reach;
  a.top = y0 - reach;
  const float w = x1 - x0 + 2.0f * reach, h = y1 - y0 + 2.0f * reach;
  // a scratch is thin: on pixels as large as its length asks for, it would not
  // be seen, nor what is beside it
  a.pixel = MAX(1.0f, MIN(sampler->detail * side, 0.5f * radius));
  // around two dusts it is a spot too, only longer
  a.pixel = c->count > 1 && MAX(x1 - x0, y1 - y0) > 6.0f * radius ? MAX(a.pixel, MAX(radius / 3.0f, sqrtf(w * h / MAP_AREA)))
    : MAX(a.pixel, MAX(radius / 8.0f, MAX(w, h) / MAP_SIDE));
  a.map.width = (int)(w / a.pixel) + 1;
  a.map.height = (int)(h / a.pixel) + 1;

  const size_t size = (size_t)a.map.width * a.map.height;
  float *at = malloc(sizeof(float) * 2 * size);
  a.map.rgb = a.rgb = malloc(sizeof(float) * 3 * size);
  a.map.state = a.state = malloc(size);
  float *points = malloc(sizeof(float) * 2 * c->count);
  int n = 0;
  if(at && a.rgb && a.state && points)
  {
    for(int y = 0; y < a.map.height; y++)
      for(int x = 0; x < a.map.width; x++)
      {
        const size_t k = (size_t)y * a.map.width + x;
        at[2 * k] = (a.left + x * a.pixel) / width;
        at[2 * k + 1] = (a.top + y * a.pixel) / height;
      }
    sampler->sample(sampler->data, at, size, a.rgb, a.state);
    for(size_t k = 0; k < size; k++)
      if(a.state[k] || at[2 * k] < 0.0f || at[2 * k] > 1.0f || at[2 * k + 1] < 0.0f
         || at[2 * k + 1] > 1.0f)
        a.state[k] = DT_APP_SOURCE_OUTSIDE;
    // neither copied from what is wrong, nor from what is itself a copy: it
    // would come back with the correction it was copied from
    for(const GList *l = others; l; l = g_list_next(l))
    {
      const dt_app_correction_t *o = l->data;
      if(o->id != c->id || !dt_is_valid_maskid(c->id)) _mark(&a, o, width, height);
    }
    for(int i = 0; i < pending_count; i++)
      if(pending + i != c) _mark(&a, pending + i, width, height);
    for(int i = 0; i < c->count; i++)
    {
      points[2 * i] = (c->points[2 * i] * width - a.left) / a.pixel;
      points[2 * i + 1] = (c->points[2 * i + 1] * height - a.top) / a.pixel;
    }
    n = dt_app_source_find(&a.map, points, c->count, radius / a.pixel, c->tool == DT_APP_CLONE,
                           found, max);
  }
  free(at);
  free(a.rgb);
  free(a.state);
  free(points);
  *pixel = a.pixel;
  return n;
}

// a click only says about where, and a brush is seldom of the size of the dust
static gboolean _heals_a_spot(const dt_app_correction_t *c)
{
  return c->clicked && (c->tool == DT_APP_HEAL || c->tool == DT_APP_ERASE);
}

static float _apart(const dt_app_correction_t *a,
                    const dt_app_correction_t *b)
{
  int width = 1, height = 1;
  dt_app_photo_size(&width, &height);
  float least = FLT_MAX;
  for(int i = 0; i < a->count; i++)
    for(int k = 0; k < b->count; k++)
      least = MIN(least, hypotf((a->points[2 * i] - b->points[2 * k]) * width,
                                (a->points[2 * i + 1] - b->points[2 * k + 1]) * height));
  return least / MIN(width, height);
}

gboolean dt_app_correction_on_its_source(const dt_app_correction_t *c)
{
  dt_app_correction_t *source = dt_app_correction_copy(c);
  for(int i = 0; i < c->count; i++)
    for(int k = 0; k < 2; k++) source->points[2 * i + k] += c->source[k] - c->points[k];
  // they may touch
  const gboolean on = _apart(c, source) < 1.9f * dt_app_correction_edge(c);
  dt_app_correction_free(source);
  return on;
}

/* The area may go to those that are applied before it: the ones of others up to
   c, all of them when it is new, then the first ones of pending. So it only
   depends on what was asked for and on them, whatever was done in between.
   left_alone: those that were there before, or NULL. A dust that one of them had is
   wanted again: the area does not take it.
   c->points must be its own: there may be more of them after. */
static void _fit(dt_app_correction_t *c,
                 const dt_app_sampler_t *sampler,
                 const GList *others,
                 const dt_app_correction_t *pending,
                 const int pending_count,
                 const GList *left_alone)
{
  int width, height;
  c->radius = c->asked_radius;
  c->soft = c->asked_soft;
  if(c->clicked) c->count = 1;
  // a copy as it is spreads nothing from its edge
  if(c->tool == DT_APP_CLONE || c->tool == DT_APP_OTHER || !sampler || !dt_app_photo_size(&width, &height))
    return;
  const float side = MIN(width, height);
  const float edge = dt_app_correction_edge(c) * side;
  const float reach = (c->clicked ? 3.0f : 2.2f) * edge;
  float x0 = FLT_MAX, y0 = FLT_MAX, x1 = -FLT_MAX, y1 = -FLT_MAX;
  for(int i = 0; i < c->count; i++)
  {
    x0 = MIN(x0, c->points[2 * i] * width);
    x1 = MAX(x1, c->points[2 * i] * width);
    y0 = MIN(y0, c->points[2 * i + 1] * height);
    y1 = MAX(y1, c->points[2 * i + 1] * height);
  }
  // finer than the screen: between two of its pixels the edge of a spot is known
  float pixel = MAX(MAX(1.0f, edge / 24.0f), MIN(0.5f * sampler->detail * side, edge / 8.0f));
  if(!c->clicked)
    pixel = MAX(pixel, sqrtf((x1 - x0 + 2.0f * reach) * (y1 - y0 + 2.0f * reach) / 120000.0f));
  // a very long stroke is seen from too far for a dust
  if(pixel > edge / 3.0f) return;
  const int left = (int)ceilf(reach / pixel);
  const int across = 2 * left + 1 + (int)ceilf((x1 - x0) / pixel);
  const int down = 2 * left + 1 + (int)ceilf((y1 - y0) / pixel);
  const size_t size = (size_t)across * down;
  const int max = c->count + DT_APP_SOURCE_DETOURS;
  float *at = malloc(sizeof(float) * 2 * size), *rgb = malloc(sizeof(float) * 3 * size);
  float *line = malloc(sizeof(float) * 2 * max);
  uint8_t *state = malloc(size);
  if(at && rgb && state && line)
  {
    for(size_t k = 0; k < size; k++)
    {
      at[2 * k] = (x0 + ((int)(k % across) - left) * pixel) / width;
      at[2 * k + 1] = (y0 + ((int)(k / across) - left) * pixel) / height;
    }
    sampler->sample(sampler->data, at, size, rgb, state);
    const dt_app_source_map_t map = { across, down, rgb, state };
    int count = c->count;
    for(int i = 0; i < count; i++)
    {
      line[2 * i] = left + (c->points[2 * i] * width - x0) / pixel;
      line[2 * i + 1] = left + (c->points[2 * i + 1] * height - y0) / pixel;
    }
    const float first[2] = { line[0], line[1] };
    float radius = c->radius * side / pixel;
    // on the photo seen whole, or exported small, a dust spreads over a pixel, and
    // a little farther than it is seen
    const float margin = 1.35f * MAX(sampler->detail * side, MAX(width, height) / 800.0f) / pixel;
    GArray *done = g_array_new(FALSE, FALSE, 3 * sizeof(float));
    GArray *places = g_array_new(FALSE, FALSE, 2 * sizeof(float));
    int k = 0;
    for(const GList *l = others; c->clicked && (l || k < pending_count);)
    {
      const dt_app_correction_t *o = l ? l->data : pending + k++;
      if(l) l = g_list_next(l);
      if(dt_is_valid_maskid(c->id) && o->id == c->id) break;
      if(!_heals_a_spot(o) || o->disabled || o->opacity < 0.999f) continue;
      for(int i = 0; i < o->count; i++)
      {
        const float area[3] = { left + (o->points[2 * i] * width - x0) / pixel,
                                left + (o->points[2 * i + 1] * height - y0) / pixel,
                                o->radius * side / pixel };
        // the own place of one is what the line goes to, and the first to have it
        gboolean there = FALSE;
        for(guint j = 0; j < places->len && !there; j++)
          there = !memcmp(&g_array_index(places, float, 2 * j), o->points + 2 * i, 2 * sizeof(float));
        if(there || hypotf(area[0] - first[0], area[1] - first[1]) - area[2] > left) continue;
        g_array_append_val(done, area);
        g_array_append_vals(places, o->points + 2 * i, 1);
      }
    }
    for(const GList *l = left_alone; l; l = g_list_next(l))
    {
      const dt_app_correction_t *o = l->data;
      if(o->id == c->id || !_heals_a_spot(o) || !o->clicked || o->disabled) continue;
      const float area[3] = { left + (o->points[0] * width - x0) / pixel,
                              left + (o->points[1] * height - y0) / pixel, -o->radius * side / pixel };
      if(hypotf(area[0] - first[0], area[1] - first[1]) + area[2] > left) continue;
      g_array_append_val(done, area);
      g_array_append_vals(places, o->points, 1);
    }
    if(dt_app_source_fit(&map, line, &count, max, margin, (const float *)done->data, done->len,
                         &radius, &c->soft))
      c->radius = radius * pixel / side;
    if(count != c->count)
    {
      // those that were there to the bit: they are how one is found again
      float *points = g_new(float, 2 * count);
      for(int i = 0; i < count; i++)
      {
        points[2 * i] = (x0 + (line[2 * i] - left) * pixel) / width;
        points[2 * i + 1] = (y0 + (line[2 * i + 1] - left) * pixel) / height;
        for(guint j = 0; j < done->len; j++)
          if(!memcmp(&g_array_index(done, float, 3 * j), line + 2 * i, 2 * sizeof(float)))
            memcpy(points + 2 * i, &g_array_index(places, float, 2 * j), 2 * sizeof(float));
        if(!memcmp(first, line + 2 * i, sizeof(first))) memcpy(points + 2 * i, c->points, sizeof(first));
      }
      g_free(c->points);
      c->points = points;
      c->count = count;
    }
    g_array_free(done, TRUE);
    g_array_free(places, TRUE);
  }
  free(at);
  free(rgb);
  free(line);
  free(state);
}

// the best source, or the best of those that m does not have. FALSE when m has
// them all: c is then as it was
static gboolean _choose(dt_app_correction_t *c,
                        const _memory_t *m,
                        const dt_app_sampler_t *sampler,
                        const GList *others,
                        const dt_app_correction_t *pending,
                        const int pending_count)
{
  int width = 1, height = 1;
  dt_app_photo_size(&width, &height);
  const float side = MIN(width, height);
  dt_app_source_t found[DT_APP_SOURCE_MAX];
  float pixel = 1.0f;
  const int n = sampler
    ? _sources(c, sampler, others, pending, pending_count, found, DT_APP_SOURCE_MAX, &pixel) : 0;
  for(int i = 0; i < n; i++)
  {
    const float dx = found[i].dx * pixel, dy = found[i].dy * pixel;
    gboolean new = TRUE;
    // the photo is not quite the same once corrected, nor are the places
    for(int k = 0; m && k < m->count && new; k++)
      new = hypotf(dx - m->had[k][0] * width, dy - m->had[k][1] * height) > 0.7f * dt_app_correction_edge(c) * side;
    if(!new) continue;
    c->source[0] = c->points[0] + dx / width;
    c->source[1] = c->points[1] + dy / height;
    c->doubt = found[i].doubt;
    return TRUE;
  }
  if(m) return FALSE;
  // beside it, on the side where the photo goes on
  const float away = 3.0f * dt_app_correction_edge(c) * side / width;
  c->source[0] = c->points[0] + (c->points[0] > 0.5f ? -away : away);
  c->source[1] = c->points[1];
  c->doubt = TRUE;
  return TRUE;
}

/* ---- reading ---- */

dt_app_correction_t *dt_app_correction_copy(const dt_app_correction_t *c)
{
  dt_app_correction_t *copy = g_new(dt_app_correction_t, 1);
  *copy = *c;
  copy->points = g_new(float, 2 * c->count);
  memcpy(copy->points, c->points, sizeof(float) * 2 * c->count);
  return copy;
}

void dt_app_correction_free(dt_app_correction_t *c)
{
  if(!c) return;
  g_free(c->points);
  g_free(c);
}

/* The app adds points to a click only up to the place of another one, to the
   bit: so it is known again on another day. */
static gboolean _goes_to(const dt_app_correction_t *c,
                         const dt_app_correction_t *other)
{
  for(int i = 1; i < c->count; i++)
    if(!memcmp(c->points + 2 * i, other->points, 2 * sizeof(float))
       && memcmp(c->points, other->points, 2 * sizeof(float)))
      return TRUE;
  return FALSE;
}

static GList *_list(dt_develop_t *dev,
                    const gboolean closed)
{
  // by id at once: one lookup per shape would walk all of them each time
  GHashTable *forms = g_hash_table_new(NULL, NULL);
  _lock(dev);
  for(GList *l = dev->forms; l; l = g_list_next(l))
    g_hash_table_insert(forms, GINT_TO_POINTER(((dt_masks_form_t *)l->data)->formid), l->data);

  GList *list = NULL, *passes = _passes(dev);
  int pass = 0;
  for(GList *l = passes; l; l = g_list_next(l))
  {
    _found_t f = { .module = l->data, .pass = ++pass, .group = _group(dev, l->data), .closed = closed };
    // usually both are in the same order
    int next = 0;
    for(GList *k = f.group ? f.group->points : NULL; k; k = g_list_next(k))
    {
      f.member = k->data;
      _params_t *p = f.module->params;
      f.shape = next < PER_PASS && p->shapes[next].id == f.member->formid
        ? p->shapes + next : _shape(f.module, f.member->formid);
      if(f.shape) next = f.shape - p->shapes + 1;
      f.form = g_hash_table_lookup(forms, GINT_TO_POINTER(f.member->formid));
      dt_app_correction_t *c = f.shape && f.form && _is_ours(f.shape) ? _read(&f) : NULL;
      if(c) list = g_list_prepend(list, c);
    }
  }
  _unlock(dev);
  g_list_free(passes);
  g_hash_table_destroy(forms);
  return g_list_reverse(list);
}

GList *dt_app_corrections_list(void)
{
  dt_develop_t *dev = _dev();
  return dev ? _list(dev, FALSE) : NULL;
}

GList *dt_app_corrections_list_closed(dt_develop_t *dev)
{
  return _list(dev, TRUE);
}

static void _free(gpointer data)
{
  dt_app_correction_free(data);
}

void dt_app_corrections_free(GList *corrections)
{
  g_list_free_full(corrections, _free);
}

dt_app_correction_t *dt_app_correction_get(const dt_mask_id_t id)
{
  dt_develop_t *dev = _dev();
  if(!dev) return NULL;
  _found_t f;
  _lock(dev);
  dt_app_correction_t *c = _find(dev, id, &f) ? _read(&f) : NULL;
  _unlock(dev);
  return c;
}

// the shapes in use: ours, or those of the wavelets; ids may be NULL
static int _count(const gboolean ours,
                  int *passes,
                  GArray *ids)
{
  int count = 0, used = 0;
  dt_develop_t *dev = _dev();
  GList *all = NULL;
  if(dev)
  {
    _lock(dev);
    all = _passes(dev);
    for(GList *l = all; l; l = g_list_next(l))
    {
      const dt_masks_form_t *group = _group(dev, l->data);
      _params_t *p = ((dt_iop_module_t *)l->data)->params;
      int n = 0, next = 0;
      for(const GList *k = group ? group->points : NULL; k; k = g_list_next(k))
      {
        const dt_mask_id_t id = ((dt_masks_point_group_t *)k->data)->formid;
        const _shape_t *shape = next < PER_PASS && p->shapes[next].id == id
          ? p->shapes + next : _shape(l->data, id);
        if(!shape) continue;
        next = shape - p->shapes + 1;
        if(_is_ours(shape) != ours) continue;
        n++;
        if(ids) g_array_append_val(ids, id);
      }
      count += n;
      if(n) used++;
    }
    _unlock(dev);
  }
  g_list_free(all);
  if(passes) *passes = used;
  return count;
}

int dt_app_corrections_count(int *passes)
{
  return _count(TRUE, passes, NULL);
}

int dt_app_corrections_elsewhere(void)
{
  return _count(FALSE, NULL, NULL);
}

gboolean dt_app_corrections_off(void)
{
  dt_develop_t *dev = _dev();
  if(!dev) return FALSE;
  gboolean off = FALSE;
  _lock(dev);
  GList *passes = _passes(dev);
  for(const GList *l = passes; l && !off; l = g_list_next(l))
    off = _group(dev, l->data) && !((dt_iop_module_t *)l->data)->enabled;
  _unlock(dev);
  g_list_free(passes);
  return off;
}

/* ---- changing ---- */

// with history_mutex, in a step that is recorded
static void _turn_on(dt_develop_t *dev)
{
  GList *passes = _passes(dev);
  for(const GList *l = passes; l; l = g_list_next(l))
  {
    dt_iop_module_t *module = l->data;
    if(!_group(dev, module) || module->enabled) continue;
    module->enabled = TRUE;
    _commit(dev, module);
  }
  g_list_free(passes);
}

void dt_app_corrections_turn_on(void)
{
  dt_develop_t *dev = _dev();
  if(!dev || !dt_app_corrections_off()) return;
  dt_app_corrections_begin();
  _record(dev);
  _lock(dev);
  _turn_on(dev);
  _unlock(dev);
  _show(dev);
  dt_app_corrections_end();
}

// the last pass, or a new one after it when it is full
static dt_iop_module_t *_pass_with_room(dt_develop_t *dev)
{
  GList *passes = _passes(dev);
  dt_iop_module_t *last = passes ? g_list_last(passes)->data : NULL;
  g_list_free(passes);
  if(!last || _size_of(dev, last) < PER_PASS) return last;
  dt_iop_module_t *new = dt_iop_gui_duplicate(last, FALSE);
  // it takes the mouse on the photo, and shows its shapes
  dt_iop_request_focus(NULL);
  return new && _size_of(dev, new) < PER_PASS ? new : NULL;
}

static void _add_one(dt_develop_t *dev,
                     dt_iop_module_t *module,
                     dt_app_correction_t *c)
{
  dt_masks_form_t *form =
    dt_masks_create((c->count > 1 ? DT_MASKS_BRUSH : DT_MASKS_CIRCLE) | DT_MASKS_CLONE);
  dt_masks_form_t *group = _group(dev, module);
  // ids are drawn from the clock: many shapes at once would share theirs
  dt_mask_id_t id = form->formid;
  for(gboolean taken = TRUE; taken;)
  {
    taken = FALSE;
    for(const GList *l = dev->forms; l && !taken; l = g_list_next(l))
      taken = ((dt_masks_form_t *)l->data)->formid == id;
    if(taken) id++;
  }
  form->formid = c->id = id;
  form->name[0] = '\0';
  dev->forms = g_list_append(dev->forms, form);

  dt_masks_point_group_t *member = dt_masks_group_insert_point(dev, module, form);
  if(!group) group = _group(dev, module);

  _params_t *p = module->params;
  int free_place = 0;
  while(free_place < PER_PASS - 1 && dt_is_valid_maskid(p->shapes[free_place].id)) free_place++;
  _shape_t *shape = p->shapes + free_place;
  *shape = (_shape_t){ .id = id, .blur_radius = p->blur_radius, .distort_mode = 2 };
  p->algorithm = c->tool == DT_APP_CLONE ? CLONE : HEAL;

  _found_t f = { .module = module, .group = group, .form = form, .member = member, .shape = shape };
  _write(dev, &f, c);
}

int dt_app_corrections_add(dt_app_correction_t *corrections,
                           const int count,
                           const dt_app_sampler_t *sampler)
{
  dt_develop_t *dev = _dev();
  if(!dev || count < 1) return 0;
  for(int i = 0; i < count; i++)
    if(corrections[i].count < 1 || !corrections[i].points || corrections[i].tool == DT_APP_OTHER)
      return 0;

  GList *others = dt_app_corrections_list();
  dt_app_sampler_t *screen = sampler ? NULL : dt_app_screen_sampler_new();
  // the points of the caller stay as they are
  dt_app_correction_t *const asked = corrections;
  corrections = g_new(dt_app_correction_t, count);
  for(int i = 0; i < count; i++)
  {
    corrections[i] = asked[i];
    corrections[i].points = g_new(float, 2 * asked[i].count);
    memcpy(corrections[i].points, asked[i].points, sizeof(float) * 2 * asked[i].count);
    corrections[i].clicked = asked[i].count == 1;
    corrections[i].id = NO_MASKID;
    if(corrections[i].auto_source && corrections[i].found) continue;
    corrections[i].asked_radius = corrections[i].radius;
    corrections[i].asked_soft = corrections[i].soft;
  }
  for(int i = 0; i < count; i++)
  {
    if(corrections[i].auto_source && corrections[i].found) continue;
    if(corrections[i].auto_source)
    {
      _fit(corrections + i, sampler ? sampler : screen, others, corrections, i, NULL);
      _choose(corrections + i, NULL, sampler ? sampler : screen, others, corrections, count);
    }
    else
      corrections[i].doubt = FALSE;
  }
  dt_app_screen_sampler_free(screen);
  dt_app_corrections_free(others);

  dt_app_corrections_begin();
  _record(dev);
  _lock(dev);
  _turn_on(dev);
  _unlock(dev);
  int added = 0;
  while(added < count)
  {
    dt_iop_module_t *module = _pass_with_room(dev);
    if(!module) break;
    int pass = 0;
    GList *passes = _passes(dev);
    pass = g_list_index(passes, module) + 1;
    g_list_free(passes);

    _lock(dev);
    for(int room = PER_PASS - _size_of(dev, module); room > 0 && added < count; room--, added++)
    {
      dt_app_correction_t *c = corrections + added;
      _add_one(dev, module, c);
      c->pass = pass;
      _remember(c);
    }
    module->enabled = TRUE;
    _commit(dev, module);
    _unlock(dev);
  }
  _show(dev);
  dt_app_corrections_end();
  for(int i = 0; i < count; i++)
  {
    float *points = asked[i].points;
    const int points_count = asked[i].count;
    g_free(corrections[i].points);
    asked[i] = corrections[i];
    asked[i].points = points;
    asked[i].count = points_count;
  }
  g_free(corrections);
  return added;
}

int dt_app_corrections_add_closed(dt_develop_t *dev,
                                  dt_app_correction_t *corrections,
                                  const int count)
{
  _lock(dev);
  GList *passes = _passes(dev);
  dt_iop_module_t *last = passes ? g_list_last(passes)->data : NULL;
  for(const GList *l = passes; l; l = g_list_next(l))
  {
    // as _turn_on()
    dt_iop_module_t *module = l->data;
    if(_group(dev, module) && !module->enabled)
      dt_dev_add_masks_history_item_ext(dev, module, TRUE, TRUE);
  }
  int pass = g_list_length(passes), added = 0;
  g_list_free(passes);
  while(last && added < count)
  {
    if(_size_of(dev, last) >= PER_PASS)
    {
      last = dt_dev_module_duplicate(dev, last);
      if(!last) break;
      dt_iop_reload_defaults(last);
      pass++;
    }
    for(int room = PER_PASS - _size_of(dev, last); room > 0 && added < count; room--, added++)
    {
      _add_one(dev, last, corrections + added);
      corrections[added].pass = pass;
    }
    dt_dev_add_masks_history_item_ext(dev, last, TRUE, TRUE);
  }
  _unlock(dev);
  return added;
}

static const dt_app_correction_t *_in(const GList *list,
                                      const dt_mask_id_t id)
{
  for(const GList *l = list; l; l = g_list_next(l))
    if(((dt_app_correction_t *)l->data)->id == id) return l->data;
  return NULL;
}

// takes c
static void _keep_before(dt_app_correction_t *c)
{
  if(c && !_in(_before, c->id))
    _before = g_list_append(_before, c);
  else
    dt_app_correction_free(c);
}

static gboolean _same_area(const dt_app_correction_t *a,
                           const dt_app_correction_t *b)
{
  return a->count == b->count && _same(a->radius, b->radius) && _same(a->soft, b->soft)
         && !memcmp(a->points, b->points, sizeof(float) * 2 * a->count);
}

/* Those that go to a correction that is removed, turned off or changed, or that
   should now: the area must be right again. The others are not looked at: seen
   at another size, the photo would give them another area for nothing. */
static void _fit_around(void)
{
  GList *before = _before;
  _before = NULL;
  dt_develop_t *dev = _dev();
  GList *list = dev ? dt_app_corrections_list() : NULL;
  dt_app_sampler_t *screen = NULL;
  for(GList *l = list; l; l = g_list_next(l))
  {
    dt_app_correction_t *c = l->data;
    const dt_app_correction_t *was = _in(before, c->id);
    // what it goes to may have gone while it was off
    gboolean again = was && was->disabled && c->clicked && c->count > 1;
    for(const GList *k = before; k; k = g_list_next(k))
    {
      const dt_app_correction_t *old = k->data;
      if(old->id == c->id || !_heals_a_spot(old)) continue;
      if(c->clicked && _goes_to(c, old)) again = TRUE;
      const dt_app_correction_t *now = _in(list, old->id);
      if(now && !now->disabled && c->clicked && g_list_index(list, now) < g_list_index(list, c)
         && _apart(c, now) < dt_app_correction_edge(c) + dt_app_correction_edge(now))
        again = TRUE;
    }
    if(!again || !_heals_a_spot(c) || c->disabled) continue;
    dt_app_correction_t *fitted = dt_app_correction_copy(c);
    if(!screen) screen = dt_app_screen_sampler_new();
    _fit(fitted, screen, list, NULL, 0, before);
    if(_same_area(fitted, c))
    {
      dt_app_correction_free(fitted);
      continue;
    }
    if(c->auto_source
       || (!c->by_hand && dt_app_correction_on_its_source(fitted) && !dt_app_correction_on_its_source(c)))
      _choose(fitted, NULL, screen, list, NULL, 0);
    dt_app_correction_change(fitted);
    before = g_list_append(before, c);
    l->data = fitted;
  }
  dt_app_screen_sampler_free(screen);
  dt_app_corrections_free(list);
  dt_app_corrections_free(before);
  // what was changed here is done
  dt_app_corrections_free(_before);
  _before = NULL;
}

gboolean dt_app_correction_change(const dt_app_correction_t *c)
{
  dt_develop_t *dev = _dev();
  _found_t f;
  if(!dev || c->count < 1) return FALSE;
  dt_app_correction_t *there = dt_app_correction_get(c->id);
  if(!there) return FALSE;
  // both heal alike, only the name tells them apart: that of darktable is kept,
  // and a step that changes nothing is not made
  const dt_masks_form_t *form = dt_masks_get_from_id(dev, c->id);
  const gboolean nothing =
    c->tool == DT_APP_ERASE && there->tool == DT_APP_HEAL && form && !_named_by_app(form);
  if(nothing)
  {
    dt_app_correction_free(there);
    return TRUE;
  }
  dt_app_corrections_begin();
  _keep_before(there);
  _record(dev);
  _lock(dev);
  if(_find(dev, c->id, &f))
  {
    _write(dev, &f, c);
    _commit(dev, f.module);
  }
  _unlock(dev);
  _remember(c);
  _show(dev);
  dt_app_corrections_end();
  return TRUE;
}

static void _remove_one(dt_develop_t *dev,
                        const _found_t *f)
{
  _params_t *p = f->module->params;
  const int place = f->shape - p->shapes;
  memmove(f->shape, f->shape + 1, sizeof(_shape_t) * (PER_PASS - 1 - place));
  memset(p->shapes + PER_PASS - 1, 0, sizeof(_shape_t));

  f->group->points = g_list_remove(f->group->points, f->member);
  free(f->member);
  dev->forms = g_list_remove(dev->forms, f->form);
  dt_masks_free_form(f->form);
  if(!f->group->points)
  {
    f->module->blend_params->mask_id = NO_MASKID;
    dev->forms = g_list_remove(dev->forms, f->group);
    dt_masks_free_form(f->group);
  }
}

static int _each(const dt_mask_id_t *ids,
                 const int count,
                 const gboolean remove,
                 const gboolean enabled)
{
  dt_develop_t *dev = _dev();
  if(!dev) return 0;
  GList *changed = NULL;
  int done = 0;
  dt_app_corrections_begin();
  for(int i = 0; i < count; i++)
  {
    _found_t f;
    _lock(dev);
    // of the others only the shape is known, and all that is done is to remove it
    const gboolean there = remove ? _find_any(dev, ids[i], &f) : _find(dev, ids[i], &f);
    const gboolean same = there && !remove && (f.shape->scale != SCALE_OFF) == !!enabled;
    _unlock(dev);
    if(!there) continue;
    done++;
    if(same) continue;
    _keep_before(dt_app_correction_get(ids[i]));
    // not under the lock: it tells others, who wait for it
    _record(dev);
    _lock(dev);
    if(!_find_any(dev, ids[i], &f))
    {
      _unlock(dev);
      continue;
    }
    if(remove)
      _remove_one(dev, &f);
    else
      f.shape->scale = enabled ? 0 : SCALE_OFF;
    _unlock(dev);
    if(!g_list_find(changed, f.module)) changed = g_list_append(changed, f.module);
  }
  _lock(dev);
  for(GList *l = changed; l; l = g_list_next(l)) _commit(dev, l->data);
  _unlock(dev);
  if(changed) _show(dev);
  g_list_free(changed);
  dt_app_corrections_end();
  return done;
}

int dt_app_corrections_remove(const dt_mask_id_t *ids,
                              const int count)
{
  return _each(ids, count, TRUE, FALSE);
}

int dt_app_corrections_remove_all(const gboolean elsewhere)
{
  GArray *ids = g_array_new(FALSE, FALSE, sizeof(dt_mask_id_t));
  _count(!elsewhere, NULL, ids);
  const int done = dt_app_corrections_remove((const dt_mask_id_t *)ids->data, ids->len);
  g_array_free(ids, TRUE);
  return done;
}

int dt_app_corrections_enable(const dt_mask_id_t *ids,
                              const int count,
                              const gboolean enabled)
{
  return _each(ids, count, FALSE, enabled);
}

void dt_app_correction_fit(dt_app_correction_t *c,
                           const dt_app_sampler_t *sampler)
{
  if(!_dev()) return;
  dt_app_sampler_t *screen = sampler ? NULL : dt_app_screen_sampler_new();
  GList *others = dt_app_corrections_list();
  _fit(c, sampler ? sampler : screen, others, NULL, 0, NULL);
  dt_app_corrections_free(others);
  dt_app_screen_sampler_free(screen);
}

void dt_app_correction_find_source(dt_app_correction_t *c,
                                   const dt_app_sampler_t *sampler)
{
  if(!_dev()) return;
  GList *others = dt_app_corrections_list();
  dt_app_sampler_t *screen = sampler ? NULL : dt_app_screen_sampler_new();
  _choose(c, NULL, sampler ? sampler : screen, others, NULL, 0);
  dt_app_screen_sampler_free(screen);
  dt_app_corrections_free(others);
  c->auto_source = TRUE;
}

gboolean dt_app_correction_other_source(const dt_mask_id_t id,
                                        const dt_app_sampler_t *sampler)
{
  dt_app_correction_t *c = dt_app_correction_get(id);
  if(!c) return FALSE;
  _memory_t *m = _remembered(id);
  GList *others = dt_app_corrections_list();
  dt_app_sampler_t *screen = sampler ? NULL : dt_app_screen_sampler_new();
  if(m->count == DT_APP_SOURCE_MAX) m->count = 0;
  m->had[m->count][0] = c->source[0] - c->points[0];
  m->had[m->count][1] = c->source[1] - c->points[1];
  m->count++;
  gboolean new = _choose(c, m, sampler ? sampler : screen, others, NULL, 0);
  if(!new && m->count > 1)
  {
    // all were seen: the first again, but not the one it has
    memcpy(m->had[0], m->had[m->count - 1], sizeof(m->had[0]));
    m->count = 1;
    new = _choose(c, m, sampler ? sampler : screen, others, NULL, 0);
  }
  dt_app_screen_sampler_free(screen);
  dt_app_corrections_free(others);
  if(new)
  {
    c->auto_source = TRUE;
    dt_app_correction_change(c);
  }
  dt_app_correction_free(c);
  return new;
}

static gboolean _is_under(const dt_app_correction_t *c,
                          const float x,
                          const float y,
                          const int width,
                          const int height)
{
  const float radius = c->radius * MIN(width, height);
  for(int i = 0; i < MAX(1, c->count - 1); i++)
  {
    const float *a = c->points + 2 * i, *b = c->count > 1 ? a + 2 : a;
    const float ax = a[0] * width, ay = a[1] * height;
    const float dx = b[0] * width - ax, dy = b[1] * height - ay, square = dx * dx + dy * dy;
    const float t = square > 0.0f ? CLAMPS(((x - ax) * dx + (y - ay) * dy) / square, 0.0f, 1.0f) : 0.0f;
    if(hypotf(ax + t * dx - x, ay + t * dy - y) <= radius) return TRUE;
  }
  return FALSE;
}

gboolean dt_app_corrections_leave_a_dust(const float u,
                                         const float v)
{
  int width, height;
  dt_app_sampler_t *sampler = _dev() && dt_app_photo_size(&width, &height)
    ? dt_app_screen_sampler_new() : NULL;
  if(!sampler) return FALSE;
  // as seen: a dust is some pixels of the screen
  const float seen = MAX(1.0f, sampler->detail * MIN(width, height)), pixel = MAX(1.0f, 0.5f * seen);
  enum { HALF = 24, ACROSS = 2 * HALF + 1 };
  float at[2 * ACROSS * ACROSS], rgb[3 * ACROSS * ACROSS], spot[2];
  uint8_t state[ACROSS * ACROSS];
  for(int k = 0; k < ACROSS * ACROSS; k++)
  {
    at[2 * k] = u + (k % ACROSS - HALF) * pixel / width;
    at[2 * k + 1] = v + (k / ACROSS - HALF) * pixel / height;
  }
  sampler->sample(sampler->data, at, ACROSS * ACROSS, rgb, state);
  dt_app_screen_sampler_free(sampler);
  const dt_app_source_map_t map = { ACROSS, ACROSS, rgb, state };
  if(!dt_app_source_spot(&map, HALF, HALF, HALF / 2, MAX(1.5f, 1.5f * seen / pixel), spot)) return FALSE;
  const float x = u * width + (spot[0] - HALF) * pixel, y = v * height + (spot[1] - HALF) * pixel;
  GList *list = dt_app_corrections_list();
  gboolean covered = FALSE;
  for(const GList *l = list; l && !covered; l = g_list_next(l))
    covered = _is_under(l->data, x, y, width, height);
  dt_app_corrections_free(list);
  return !covered;
}

void dt_app_correction_leave_out(const dt_mask_id_t id)
{
  dt_develop_t *dev = _dev();
  if(id == _left_out) return;
  // only the shapes of the photo in memory, that the pipes copy when they
  // start: the history has its own
  const dt_mask_id_t turn[2] = { _left_out, id };
  _left_out = NO_MASKID;
  _found_t f;
  gboolean changed = FALSE;
  for(int i = 0; i < 2 && dev; i++)
  {
    _lock(dev);
    if(!_find(dev, turn[i], &f))
    {
      _unlock(dev);
      continue;
    }
    if(i)
    {
      _left_out_opacity = f.member->opacity;
      f.member->opacity = 0.0f;
      _left_out = id;
    }
    else if(f.member->opacity == 0.0f)
      f.member->opacity = _left_out_opacity;
    _outdate(dev, f.module);
    _unlock(dev);
    changed = TRUE;
  }
  if(changed) _show(dev);
}

void dt_app_corrections_forget(void)
{
  if(_memory) g_hash_table_remove_all(_memory);
  _left_out = NO_MASKID;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
