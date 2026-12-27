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

#include "gui/app/revue/revue_sources.h"
#include "common/darktable.h"
#include "gui/app/retouche/source.h"
#include "gui/app/revue/revue_calc.h"

#define MAP_SIDE 420
#define MAP_AREA 600000

typedef struct _picture_t
{
  const uint8_t *rgb;
  int width, height;
} _picture_t;

static inline float _edge(const dt_app_patch_t *p)
{
  return p->radius * (1.0f + p->soft);
}

static gboolean _is_inside(const _picture_t *in,
                           const dt_app_patch_t *p,
                           const float x,
                           const float y)
{
  if(!(x >= 0.0f && y >= 0.0f && x <= in->width - 1 && y <= in->height - 1)) return FALSE;
  if(p->right[0] == 0.0f && p->right[1] == 0.0f) return TRUE;
  const float u = p->origin[0] + x * p->right[0] + y * p->down[0];
  const float v = p->origin[1] + x * p->right[1] + y * p->down[1];
  return u >= 0.0f && v >= 0.0f && u <= 1.0f && v <= 1.0f;
}

// a part of the picture: its pixels are pixel wide, the first one at left, top
static void _sample(const _picture_t *in,
                    const dt_app_patch_t *p,
                    const float left,
                    const float top,
                    const float pixel,
                    const int width,
                    const int height,
                    float *rgb,
                    uint8_t *state)
{
  for(int j = 0; j < height; j++)
    for(int i = 0; i < width; i++)
    {
      const float x = left + i * pixel, y = top + j * pixel;
      const size_t k = (size_t)width * j + i;
      state[k] = _is_inside(in, p, x, y) ? DT_APP_SOURCE_GOOD : DT_APP_SOURCE_OUTSIDE;
      float *to = rgb + 3 * k;
      to[0] = to[1] = to[2] = 0.0f;
      if(state[k]) continue;
      const int x0 = MIN((int)x, in->width - 2), y0 = MIN((int)y, in->height - 2);
      const float fx = x - x0, fy = y - y0;
      const uint8_t *q = in->rgb + 3 * ((size_t)in->width * y0 + x0), *under = q + 3 * (size_t)in->width;
      for(int c = 0; c < 3; c++)
      {
        const float a = q[c] + fx * (q[c + 3] - q[c]), b = under[c] + fx * (under[c + 3] - under[c]);
        to[c] = (a + fy * (b - a)) / 255.0f;
      }
    }
}

static void _fit(const _picture_t *in,
                 dt_app_patch_t *p)
{
  if(p->count > 1 || p->exact) return;
  const float edge = _edge(p);
  const float pixel = MAX(1.0f, edge / 24.0f);
  const int half = (int)ceilf(3.0f * edge / pixel), across = 2 * half + 1;
  float *rgb = g_new(float, 3 * (size_t)across * across);
  uint8_t *state = g_malloc((size_t)across * across);
  _sample(in, p, p->points[0] - half * pixel, p->points[1] - half * pixel, pixel, across, across, rgb, state);
  const dt_app_source_map_t map = { across, across, rgb, state };
  float radius = p->radius / pixel;
  const float margin = 1.35f * MAX(1.0f, MAX(in->width, in->height) / 800.0f) / pixel;
  if(dt_app_source_fit(&map, half, half, margin, &radius, &p->soft)) p->radius = radius * pixel;
  g_free(rgb);
  g_free(state);
}

typedef struct _around_t
{
  float left, top, pixel;
  int width, height;
  uint8_t *state;
} _around_t;

static void _mark(const _around_t *a,
                  const dt_app_patch_t *p)
{
  const float radius = _edge(p) / a->pixel + 1.0f;
  for(int i = 0; i < p->count; i++)
  {
    const float x = (p->points[2 * i] - a->left) / a->pixel, y = (p->points[2 * i + 1] - a->top) / a->pixel;
    // the line from the point before, in steps shorter than the disc
    const float dx = i ? x - (p->points[2 * i - 2] - a->left) / a->pixel : 0.0f;
    const float dy = i ? y - (p->points[2 * i - 1] - a->top) / a->pixel : 0.0f;
    const int steps = i ? CLAMP((int)(hypotf(dx, dy) / MAX(1.0f, 0.5f * radius)) + 1, 1, 8192) : 1;
    for(int s = 0; s < steps; s++)
    {
      const float cx = x - dx * s / steps, cy = y - dy * s / steps;
      if(!(cx + radius >= 0 && cy + radius >= 0 && cx - radius < a->width && cy - radius < a->height))
        continue;
      for(int k = MAX(0, (int)(cy - radius)); k <= MIN(a->height - 1, (int)(cy + radius)); k++)
        for(int j = MAX(0, (int)(cx - radius)); j <= MIN(a->width - 1, (int)(cx + radius)); j++)
        {
          uint8_t *state = a->state + (size_t)k * a->width + j;
          if(!*state && hypotf(j - cx, k - cy) <= radius) *state = DT_APP_SOURCE_DIRTY;
        }
    }
  }
}

// all of the correction, moved by dx, dy, is on clean ground
static gboolean _is_clean(const _around_t *a,
                          const dt_app_patch_t *p,
                          const float dx,
                          const float dy)
{
  const float radius = _edge(p) / a->pixel;
  for(int i = 0; i < p->count; i++)
  {
    const float x = (p->points[2 * i] + dx - a->left) / a->pixel;
    const float y = (p->points[2 * i + 1] + dy - a->top) / a->pixel;
    for(int k = (int)floorf(y - radius); k <= (int)ceilf(y + radius); k++)
      for(int j = (int)floorf(x - radius); j <= (int)ceilf(x + radius); j++)
      {
        if(hypotf(j - x, k - y) > radius) continue;
        if(j < 0 || k < 0 || j >= a->width || k >= a->height || a->state[(size_t)k * a->width + j])
          return FALSE;
      }
  }
  return TRUE;
}

static void _find_source(const _picture_t *in,
                         dt_app_patch_t *p,
                         const dt_app_patch_t *patches,
                         const int count,
                         const dt_app_patch_t *others,
                         const int others_count)
{
  float x0 = FLT_MAX, y0 = FLT_MAX, x1 = -FLT_MAX, y1 = -FLT_MAX;
  for(int i = 0; i < p->count; i++)
  {
    x0 = MIN(x0, p->points[2 * i]);
    x1 = MAX(x1, p->points[2 * i]);
    y0 = MIN(y0, p->points[2 * i + 1]);
    y1 = MAX(y1, p->points[2 * i + 1]);
  }
  const float edge = _edge(p);
  p->placed = FALSE;
  p->doubt = TRUE;
  // farther only when everything near is dirty
  for(float reach = MAX(24.0f, 8.0f * edge); !p->placed && reach < 5.0f * MAX(24.0f, 8.0f * edge); reach *= 2.0f)
  {
    _around_t a = { .left = x0 - reach, .top = y0 - reach };
    const float w = x1 - x0 + 2.0f * reach, h = y1 - y0 + 2.0f * reach;
    a.pixel = p->count > 1 ? MAX(MAX(1.0f, edge / 3.0f), sqrtf(w * h / MAP_AREA))
              : MAX(MAX(1.0f, edge / 8.0f), MAX(w, h) / MAP_SIDE);
    a.width = (int)(w / a.pixel) + 1;
    a.height = (int)(h / a.pixel) + 1;
    const size_t size = (size_t)a.width * a.height;
    float *rgb = g_new(float, 3 * size), *points = g_new(float, 2 * p->count);
    a.state = g_malloc(size);
    _sample(in, p, a.left, a.top, a.pixel, a.width, a.height, rgb, a.state);
    for(int i = 0; i < count; i++)
      if(patches + i != p) _mark(&a, patches + i);
    for(int i = 0; i < others_count; i++) _mark(&a, others + i);
    for(int i = 0; i < p->count; i++)
    {
      points[2 * i] = (p->points[2 * i] - a.left) / a.pixel;
      points[2 * i + 1] = (p->points[2 * i + 1] - a.top) / a.pixel;
    }
    const dt_app_source_map_t map = { a.width, a.height, rgb, a.state };
    dt_app_source_t found[DT_APP_SOURCE_MAX];
    const int n = dt_app_source_find(&map, points, p->count, edge / a.pixel, p->exact, found, DT_APP_SOURCE_MAX);
    for(int i = 0; i < n && !p->placed; i++)
    {
      const float dx = found[i].dx * a.pixel, dy = found[i].dy * a.pixel;
      // the search of a source counts what is dirty, but may take a little of it
      if(!_is_clean(&a, p, dx, dy)) continue;
      p->source[0] = p->points[0] + dx;
      p->source[1] = p->points[1] + dy;
      p->doubt = found[i].doubt;
      p->placed = TRUE;
    }
    // any clean place, then: it is told as one to verify
    for(float far = 2.1f * edge; far <= reach && !p->placed; far += 0.5f * MAX(edge, a.pixel))
      for(int i = 0; i < 24 && !p->placed; i++)
      {
        const float dx = far * cosf(i * (float)M_PI / 12.0f), dy = far * sinf(i * (float)M_PI / 12.0f);
        if(!_is_clean(&a, p, dx, dy)) continue;
        p->source[0] = p->points[0] + dx;
        p->source[1] = p->points[1] + dy;
        p->placed = TRUE;
      }
    g_free(rgb);
    g_free(points);
    g_free(a.state);
  }
}

#define BATCH 32

gboolean dt_app_patches_find(const uint8_t *rgb,
                             const int width,
                             const int height,
                             dt_app_patch_t *patches,
                             const int count,
                             const dt_app_patch_t *others,
                             const int others_count,
                             const dt_app_search_watch_t *watch)
{
  if(width < 2 || height < 2) return FALSE;
  const _picture_t in = { rgb, width, height };
  // all the areas first: a source must know how large the others are
  for(int part = 0; part < 2; part++)
    for(int from = 0; from < count; from += BATCH)
    {
      if(!dt_app_search_step(watch, (0.2f + 0.8f * from / count) * (part ? 1.0f : 0.2f))) return FALSE;
      const int until = MIN(count, from + BATCH);
      DT_OMP_PRAGMA(parallel for default(firstprivate) schedule(dynamic, 1) shared(in)
                    num_threads(darktable.num_openmp_threads))
      for(int i = from; i < until; i++)
      {
        if(part)
          _find_source(&in, patches + i, patches, count, others, others_count);
        else
          _fit(&in, patches + i);
      }
    }
  return dt_app_search_step(watch, 1.0f);
}

/* ---- the look ---- */

static int _by_value(const void *a,
                     const void *b)
{
  const float *x = a, *y = b;
  return (x[0] > y[0]) - (x[0] < y[0]);
}

gboolean dt_app_look_find(const uint8_t *rgb,
                          const int width,
                          const int height,
                          const float *at,
                          const float *seen,
                          const size_t count,
                          const int blur,
                          uint8_t look[3][256])
{
  double slope = 0.0;
  float(*pairs)[2] = g_malloc(sizeof(float) * 2 * MAX(count, 1));
  for(int c = 0; c < 3; c++)
  {
    size_t n = 0;
    double sums[4] = { 0.0 };
    for(size_t i = 0; i < count; i++)
    {
      const int x = (int)roundf(at[2 * i]) - blur / 2, y = (int)roundf(at[2 * i + 1]) - blur / 2;
      if(!(at[2 * i] >= 0.0f && at[2 * i + 1] >= 0.0f) || x < 0 || y < 0 || x + blur > width || y + blur > height)
        continue;
      float sum = 0.0f;
      for(int j = 0; j < blur; j++)
        for(int k = 0; k < blur; k++) sum += rgb[3 * ((size_t)width * (y + j) + x + k) + c];
      const float v = sum / (blur * blur), out = seen[3 * i + c];
      if(!(out == out)) continue;
      pairs[n][0] = v;
      pairs[n][1] = CLAMPS(out, 0.0f, 255.0f);
      sums[0] += pairs[n][0];
      sums[1] += pairs[n][1];
      sums[2] += pairs[n][0] * pairs[n][1];
      sums[3] += pairs[n][0] * pairs[n][0];
      n++;
    }
    if(n < 64) continue;
    slope += (sums[2] - sums[0] * sums[1] / n) / MAX(1e-3, sums[3] - sums[0] * sums[0] / n);
    qsort(pairs, n, sizeof(pairs[0]), _by_value);
    // means of as many each, joined by lines. Beyond, the last one goes on
    const int parts = CLAMP(n / 32, 2, 32);
    float in[32], out[32];
    int known = 0;
    for(int p = 0; p < parts; p++)
    {
      const size_t from = n * p / parts, until = n * (p + 1) / parts;
      double a = 0.0, b = 0.0;
      for(size_t i = from; i < until; i++)
      {
        a += pairs[i][0];
        b += pairs[i][1];
      }
      a /= until - from;
      b /= until - from;
      if(known && a - in[known - 1] < 2.0f)
      {
        out[known - 1] = 0.5f * (out[known - 1] + b);
        continue;
      }
      in[known] = a;
      out[known++] = b;
    }
    for(int v = 0; v < 256; v++)
    {
      float value = v;
      if(known > 1)
      {
        int k = 1;
        while(k < known - 1 && v > in[k]) k++;
        float steep = (out[k] - out[k - 1]) / (in[k] - in[k - 1]);
        // out of what was seen: about what it does over all of it
        if(v < in[0] || v > in[known - 1])
          steep = (out[known - 1] - out[0]) / (in[known - 1] - in[0]);
        value = v < in[0] ? out[0] + steep * (v - in[0])
                : v > in[known - 1] ? out[known - 1] + steep * (v - in[known - 1])
                                    : out[k - 1] + steep * (v - in[k - 1]);
      }
      look[c][v] = CLAMPS(value + 0.5f, 0.0f, 255.0f);
    }
  }
  g_free(pairs);
  return slope < 0.0;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
