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

#include "gui/app/revue/revue_calc.h"
#include "gui/app/revue/revue_weights.h"

#include <math.h>
#include <string.h>

/* The search was tuned on scans about 2000 pixels high, and looks at the ground
   in squares of 18 pixels: a dust wider than ten of them is its own ground. So
   the picture is searched again half as large, and once more, for what is
   large. Measured on the marked scans: some more are found, among the large
   ones, for almost no more false ones. */

#define TILE_SIZE 12000000
#define LEVELS 3
#define SMALLEST_SIDE 300

static uint8_t *_half(const uint8_t *rgb,
                      const int width,
                      const int height)
{
  const int w = width / 2, h = height / 2;
  uint8_t *half = g_try_malloc_n((size_t)w * h, 3);
  if(!half) return NULL;
  for(int y = 0; y < h; y++)
  {
    const uint8_t *a = rgb + 6 * (size_t)width * y, *b = a + 3 * (size_t)width;
    uint8_t *to = half + 3 * (size_t)w * y;
    for(int x = 0; x < 3 * w; x++)
    {
      const int k = x / 3 * 6 + x % 3;
      to[x] = (a[k] + a[k + 3] + b[k] + b[k + 3] + 2) / 4;
    }
  }
  return half;
}

static void _enlarge(dt_app_defect_t *d,
                     const int k)
{
  const float shift = 0.5f * (k - 1);
  d->x = d->x * k + shift;
  d->y = d->y * k + shift;
  d->radius *= k;
  d->length *= k;
  d->cover *= k;
  for(int i = 0; i < 4; i++) d->box[i] *= k;
  for(int i = 0; i < 2 * d->count; i++) d->points[i] = d->points[i] * k + shift;
}

static float _distance(const dt_app_defect_t *d,
                       const float x,
                       const float y)
{
  float best = hypotf(d->points[0] - x, d->points[1] - y);
  for(int i = 1; i < d->count; i++)
  {
    const float *a = d->points + 2 * i - 2, *b = a + 2;
    const float dx = b[0] - a[0], dy = b[1] - a[1], size = dx * dx + dy * dy;
    const float t = size > 0.0f ? CLAMP(((x - a[0]) * dx + (y - a[1]) * dy) / size, 0.0f, 1.0f) : 0.0f;
    best = MIN(best, hypotf(a[0] + t * dx - x, a[1] + t * dy - y));
  }
  return best;
}

static gboolean _touch(const dt_app_defect_t *a,
                       const dt_app_defect_t *b)
{
  if(a->box[0] > b->box[2] || b->box[0] > a->box[2] || a->box[1] > b->box[3] || b->box[1] > a->box[3])
    return FALSE;
  const float near = MAX(a->cover, b->cover);
  for(int i = 0; i < a->count; i++)
    if(_distance(b, a->points[2 * i], a->points[2 * i + 1]) <= near) return TRUE;
  for(int i = 0; i < b->count; i++)
    if(_distance(a, b->points[2 * i], b->points[2 * i + 1]) <= near) return TRUE;
  return FALSE;
}

static double _area(const dt_app_defect_t *d)
{
  return M_PI * d->radius * d->radius;
}

// of the same defect, the finer one is more exact, but if it is only a part of it
static gboolean _is_enough(const dt_app_defect_t *fine,
                           const dt_app_defect_t *large)
{
  return fine->score >= large->score
         || (fine->score >= DT_APP_SCAN_LIMIT && _area(fine) > 0.2 * _area(large));
}

// takes the defects of a level
static void _join(GArray *all,
                  dt_app_defects_t *level)
{
  const guint before = all->len;
  for(int i = 0; i < level->count; i++)
  {
    dt_app_defect_t *d = level->list + i;
    gboolean known = FALSE;
    for(guint k = 0; k < before && !known; k++)
    {
      const dt_app_defect_t *fine = &g_array_index(all, dt_app_defect_t, k);
      known = fine->points && _touch(fine, d) && _is_enough(fine, d);
    }
    if(known) continue;
    for(guint k = 0; k < before; k++)
    {
      dt_app_defect_t *fine = &g_array_index(all, dt_app_defect_t, k);
      if(!fine->points || !_touch(fine, d)) continue;
      g_free(fine->points);
      fine->points = NULL;
    }
    g_array_append_val(all, *d);
    d->points = NULL;
  }
  dt_app_defects_free(level);
  guint kept = 0;
  for(guint k = 0; k < all->len; k++)
  {
    const dt_app_defect_t d = g_array_index(all, dt_app_defect_t, k);
    if(d.points) g_array_index(all, dt_app_defect_t, kept++) = d;
  }
  g_array_set_size(all, kept);
}

typedef struct _part_t
{
  const dt_app_search_watch_t *watch;
  float from, size;
} _part_t;

static gboolean _step(gpointer data,
                      const float done)
{
  const _part_t *p = data;
  return dt_app_search_step(p->watch, p->from + p->size * done);
}

dt_app_defects_t *dt_app_search_scan(const uint8_t *rgb,
                                     const int width,
                                     const int height,
                                     const dt_app_search_watch_t *watch)
{
  GArray *all = g_array_new(FALSE, FALSE, sizeof(dt_app_defect_t));
  uint8_t *own = NULL;
  int w = width, h = height;
  gboolean done = TRUE;
  _part_t part = { watch, 0.0f, 0.76f };
  for(int level = 0; level < LEVELS && done; level++)
  {
    const uint8_t *from = own ? own : rgb;
    if(level)
    {
      if(MIN(w, h) / 2 < SMALLEST_SIDE) break;
      uint8_t *half = _half(from, w, h);
      g_free(own);
      own = half;
      from = half;
      w /= 2;
      h /= 2;
      part.from += part.size;
      part.size /= 4.0f;
    }
    const dt_app_search_watch_t mine = { _step, &part };
    dt_app_defects_t *found = from ? dt_app_search_scan_tiled(from, w, h, TILE_SIZE, &mine) : NULL;
    done = found != NULL;
    if(!done) break;
    for(int i = 0; i < found->count; i++) _enlarge(found->list + i, 1 << level);
    _join(all, found);
  }
  g_free(own);
  if(done) return dt_app_defects_new(all);
  dt_app_defects_clear(all);
  return NULL;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
