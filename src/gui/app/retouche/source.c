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

#include "gui/app/retouche/source.h"
#include "common/darktable.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// enough to judge a place; a large defect is only looked at more loosely
#define MAX_LOOKED 900
#define DIRECTIONS 40

typedef struct _spots_t
{
  int *at; // x, y of pixels of the map
  int count;
} _spots_t;

typedef struct _near_t
{
  const dt_app_source_map_t *map;
  uint8_t *defect;   // 1 in the defect
  float *fine;       // what is left of the light once blurred
  _spots_t inside, around;
  float light_dev;   // of the light around the defect
  float grain;       // and of its grain
} _near_t;

static float _light(const float *rgb)
{
  return 0.25f * rgb[0] + 0.6f * rgb[1] + 0.15f * rgb[2];
}

static float _distance(const float *points,
                       const int count,
                       const float x,
                       const float y)
{
  if(count == 1) return hypotf(x - points[0], y - points[1]);
  float best = FLT_MAX;
  for(int i = 0; i < count - 1; i++)
  {
    const float ax = points[2 * i], ay = points[2 * i + 1];
    const float bx = points[2 * i + 2] - ax, by = points[2 * i + 3] - ay;
    const float along = bx * bx + by * by;
    const float t = along > 0.0f ? CLAMPS(((x - ax) * bx + (y - ay) * by) / along, 0.0f, 1.0f) : 0.0f;
    best = MIN(best, hypotf(x - ax - t * bx, y - ay - t * by));
  }
  return best;
}

// keeps one pixel out of several, evenly
static void _thin(_spots_t *s)
{
  if(s->count <= MAX_LOOKED) return;
  for(int i = 0; i < MAX_LOOKED; i++)
  {
    const int from = (int)((int64_t)i * s->count / MAX_LOOKED);
    s->at[2 * i] = s->at[2 * from];
    s->at[2 * i + 1] = s->at[2 * from + 1];
  }
  s->count = MAX_LOOKED;
}

// light minus its mean over 5 x 5: grain, dust and edges, not the slow changes
static void _fine(const dt_app_source_map_t *map,
                  float *fine)
{
  const int w = map->width, h = map->height;
  DT_OMP_FOR()
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++)
    {
      float sum = 0.0f;
      int n = 0;
      for(int j = MAX(0, y - 2); j <= MIN(h - 1, y + 2); j++)
        for(int i = MAX(0, x - 2); i <= MIN(w - 1, x + 2); i++)
        {
          const size_t k = (size_t)j * w + i;
          if(map->state[k] == DT_APP_SOURCE_OUTSIDE) continue;
          sum += _light(map->rgb + 3 * k);
          n++;
        }
      const size_t k = (size_t)y * w + x;
      fine[k] = n ? _light(map->rgb + 3 * k) - sum / n : 0.0f;
    }
}

static int _by_value(const void *a,
                     const void *b)
{
  const float d = *(const float *)a - *(const float *)b;
  return (d > 0.0f) - (d < 0.0f);
}

// what most of the values stay under: a defect that goes out of its circle
// must not count as grain
static float _usual(float *values,
                    const int count)
{
  if(!count) return 0.0f;
  qsort(values, count, sizeof(float), _by_value);
  return values[count / 2] * 1.4826f;
}

// FALSE: not to be copied. The cost says how much it would be seen: the seam,
// the change of light, another grain, an edge or a spot in what is copied
static gboolean _look(const _near_t *n,
                      const int dx,
                      const int dy,
                      const gboolean exact,
                      float *cost)
{
  const dt_app_source_map_t *map = n->map;
  const int w = map->width, h = map->height;

  float light = 0.0f, light2 = 0.0f, fine2 = 0.0f, peak = 0.0f;
  for(int i = 0; i < n->inside.count; i++)
  {
    const int x = n->inside.at[2 * i] + dx, y = n->inside.at[2 * i + 1] + dy;
    if(x < 0 || y < 0 || x >= w || y >= h) return FALSE;
    const size_t k = (size_t)y * w + x;
    if(map->state[k] || n->defect[k]) return FALSE;
    const float l = _light(map->rgb + 3 * k);
    light += l;
    light2 += l * l;
    fine2 += n->fine[k] * n->fine[k];
    peak = MAX(peak, fabsf(n->fine[k]));
  }
  light /= n->inside.count;
  const float dev = sqrtf(MAX(0.0f, light2 / n->inside.count - light * light));
  const float grain = sqrtf(fine2 / n->inside.count);

  float mean[3] = { 0.0f }, square = 0.0f;
  int count = 0;
  for(int i = 0; i < n->around.count; i++)
  {
    const int x = n->around.at[2 * i], y = n->around.at[2 * i + 1];
    const int sx = x + dx, sy = y + dy;
    if(sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
    const size_t k = (size_t)y * w + x, s = (size_t)sy * w + sx;
    if(map->state[s] || n->defect[s]) continue;
    for(int c = 0; c < 3; c++)
    {
      const float d = map->rgb[3 * k + c] - map->rgb[3 * s + c];
      mean[c] += d;
      square += d * d;
    }
    count++;
  }
  // its surroundings are out of the photo, or are the defect itself
  if(count < MAX(3, n->around.count / 3)) return FALSE;
  float shift = 0.0f;
  for(int c = 0; c < 3; c++) shift += (mean[c] / count) * (mean[c] / count) / 3.0f;
  const float seam = sqrtf(MAX(0.0f, square / (3 * count) - shift));
  shift = sqrtf(shift);

  // two grains side by side differ by more than each of them
  const float grain_seam = 1.5f * n->grain;
  *cost = MAX(0.0f, seam - grain_seam) + (exact ? 1.0f : 0.25f) * shift
    + 1.5f * fabsf(grain - n->grain) + 0.5f * MAX(0.0f, dev - n->light_dev)
    + 0.5f * MAX(0.0f, peak - 4.5f * n->grain - 0.01f)
    + 0.1f * (1.0f - (float)count / n->around.count);
  return TRUE;
}

static int _by_cost(const void *a,
                    const void *b)
{
  const dt_app_source_t *s = a, *t = b;
  if(s->cost != t->cost) return s->cost < t->cost ? -1 : 1;
  // qsort() may order equals as it likes: the same defect has the same source
  if(s->dy != t->dy) return s->dy < t->dy ? -1 : 1;
  return (s->dx > t->dx) - (s->dx < t->dx);
}

static gboolean _prepare(_near_t *n,
                         const float *points,
                         const int count,
                         const float radius)
{
  const dt_app_source_map_t *map = n->map;
  const int w = map->width, h = map->height;
  const float ring = MAX(2.5f, 0.5f * radius);

  float x0 = FLT_MAX, y0 = FLT_MAX, x1 = -FLT_MAX, y1 = -FLT_MAX;
  for(int i = 0; i < count; i++)
  {
    x0 = MIN(x0, points[2 * i]);
    x1 = MAX(x1, points[2 * i]);
    y0 = MIN(y0, points[2 * i + 1]);
    y1 = MAX(y1, points[2 * i + 1]);
  }
  const float out = radius + ring + 1.0f;
  const int left = CLAMP((int)(x0 - out), 0, w), right = CLAMP((int)ceilf(x1 + out) + 1, 0, w);
  const int top = CLAMP((int)(y0 - out), 0, h), bottom = CLAMP((int)ceilf(y1 + out) + 1, 0, h);
  if(right <= left || bottom <= top) return FALSE;

  const size_t area = (size_t)(right - left) * (bottom - top);
  n->inside.at = malloc(sizeof(int) * 2 * area);
  n->around.at = malloc(sizeof(int) * 2 * area);
  if(!n->inside.at || !n->around.at) return FALSE;

  // what is around is judged without the other defects, unless there is hardly
  // anything else
  int ring_size = 0;
  for(int dirty = FALSE; dirty <= TRUE; dirty++)
  {
    n->inside.count = n->around.count = ring_size = 0;
    for(int y = top; y < bottom; y++)
      for(int x = left; x < right; x++)
      {
        const float d = _distance(points, count, x, y);
        const size_t k = (size_t)y * w + x;
        _spots_t *s = NULL;
        if(d <= MAX(radius, 0.75f))
        {
          n->defect[k] = 1;
          s = &n->inside;
        }
        else if(d <= radius + ring)
        {
          ring_size++;
          if(!map->state[k] || (dirty && map->state[k] == DT_APP_SOURCE_DIRTY)) s = &n->around;
        }
        if(!s) continue;
        s->at[2 * s->count] = x;
        s->at[2 * s->count + 1] = y;
        s->count++;
      }
    if(3 * n->around.count > ring_size) break;
  }
  if(!n->inside.count || !n->around.count) return FALSE;
  _thin(&n->inside);
  _thin(&n->around);

  float light = 0.0f, light2 = 0.0f;
  float *fine = malloc(sizeof(float) * n->around.count);
  if(!fine) return FALSE;
  for(int i = 0; i < n->around.count; i++)
  {
    const size_t k = (size_t)n->around.at[2 * i + 1] * w + n->around.at[2 * i];
    const float l = _light(map->rgb + 3 * k);
    light += l;
    light2 += l * l;
    fine[i] = fabsf(n->fine[k]);
  }
  light /= n->around.count;
  n->light_dev = sqrtf(MAX(0.0f, light2 / n->around.count - light * light));
  n->grain = _usual(fine, n->around.count);
  free(fine);
  return TRUE;
}

int dt_app_source_find(const dt_app_source_map_t *map,
                       const float *points,
                       const int count,
                       const float radius,
                       const gboolean exact,
                       dt_app_source_t *sources,
                       const int max)
{
  if(!points || count < 1 || max < 1 || map->width < 3 || map->height < 3) return 0;
  const size_t size = (size_t)map->width * map->height;
  _near_t n = { .map = map };
  n.defect = calloc(size, 1);
  n.fine = malloc(sizeof(float) * size);

  // from just beside the defect to the ends of the map, in steps that grow
  const float nearest = MAX(2.0f * radius + 1.0f, 3.0f);
  const float farthest = hypotf(map->width, map->height);
  int rings = 1;
  for(float d = nearest; d < farthest; d *= 1.18f) rings++;
  dt_app_source_t *found = malloc(sizeof(dt_app_source_t) * rings * DIRECTIONS);
  int n_found = 0, kept = 0;

  if(n.defect && n.fine && found)
  {
    _fine(map, n.fine);
    if(_prepare(&n, points, count, radius))
    {
      float d = nearest;
      for(int r = 0; r < rings; r++, d *= 1.18f)
        for(int a = 0; a < DIRECTIONS; a++)
        {
          const float angle = 2.0f * (float)M_PI * a / DIRECTIONS;
          const int dx = lroundf(d * cosf(angle)), dy = lroundf(d * sinf(angle));
          float cost;
          if(!_look(&n, dx, dy, exact, &cost)) continue;
          // of two that look the same, the near one: light and focus change
          // slowly over a photo
          cost += 0.004f * (d - nearest) / (d + 4.0f * nearest);
          found[n_found++] = (dt_app_source_t){ .dx = dx, .dy = dy, .cost = cost };
        }
      qsort(found, n_found, sizeof(dt_app_source_t), _by_cost);

      // the best ones are refined to the pixel: a line must meet its other half
      for(int i = 0; i < n_found && i < 24; i++)
      {
        const dt_app_source_t from = found[i];
        const int reach = MAX(1, (int)(0.12f * hypotf(from.dx, from.dy)));
        for(int step = MAX(1, reach / 2); step; step /= 2)
        {
          const dt_app_source_t at = found[i];
          for(int j = -1; j <= 1; j++)
            for(int k = -1; k <= 1; k++)
            {
              float cost;
              const int dx = at.dx + k * step, dy = at.dy + j * step;
              if((!j && !k) || !_look(&n, dx, dy, exact, &cost)) continue;
              const float far = hypotf(dx, dy);
              cost += 0.004f * MAX(0.0f, far - nearest) / (far + 4.0f * nearest);
              if(cost < found[i].cost)
                found[i] = (dt_app_source_t){ .dx = dx, .dy = dy, .cost = cost };
            }
        }
      }
      qsort(found, n_found, sizeof(dt_app_source_t), _by_cost);

      const float apart = MAX(radius, 2.0f);
      const float doubtful = 0.035f + n.grain;
      for(int i = 0; i < n_found && kept < max; i++)
      {
        gboolean new = TRUE;
        for(int j = 0; j < kept && new; j++)
          new = hypotf(found[i].dx - sources[j].dx, found[i].dy - sources[j].dy) >= apart;
        if(!new) continue;
        sources[kept] = found[i];
        sources[kept++].doubt = found[i].cost > doubtful;
      }
    }
  }
  free(n.defect);
  free(n.fine);
  free(n.inside.at);
  free(n.around.at);
  free(found);
  return kept;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
