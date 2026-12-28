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

#include "common/darktable.h"
#include "common/box_filters.h"
#include "gui/app/revue/revue_calc.h"
#include "gui/app/revue/revue_filters.h"

// in pixels, for a picture of DT_APP_SEARCH_SENSOR_WIDTH
static const double _radii[] = { 1.5, 2.2, 3.2, 4.6, 6.6, 9.5, 13.5, 19.0 };

// a hollow that is worth a look: against the noise, and in stops
#define CONTRAST_MIN 5.0f
#define HOLLOW_MIN 0.004f

// for candidates measured between two looks at the watch
#define BATCH 256

typedef struct _hollow_t
{
  float contrast, depth;
  int x, y;
  double radius;
  int order;
} _hollow_t;

// the places that are darker than what is around, at the size of radius
static gboolean _find_hollows(const float *light,
                              const int width,
                              const int height,
                              const double radius,
                              GArray *found)
{
  const int k = MAX(1, (int)(radius / 3.0));
  const double r = radius / k;
  const int w = width / k, h = height / k;
  if(!w || !h) return TRUE;
  const size_t size = (size_t)w * h;
  const int step = 2 * MAX(1, (int)r);
  const int nw = (w + step - 1) / step, nh = (h + step - 1) / step;

  float *small = dt_alloc_align_float(size);
  float *depth = dt_alloc_align_float(size);
  float *highest = dt_alloc_align_float(size);
  float *sample = dt_alloc_align_float((size_t)nw * nh);
  float *noise = dt_alloc_align_float((size_t)nw * nh);
  gboolean done = small && depth && highest && sample && noise;
  if(done)
  {
    dt_app_filter_shrink(light, small, width, height, k);
    done = dt_app_filter_gaussian(small, depth, w, h, r * 1.6)
           && dt_app_filter_gaussian(small, highest, w, h, r * 0.6);
  }
  if(done)
  {
    DT_OMP_FOR_SIMD()
    for(size_t i = 0; i < size; i++) highest[i] = depth[i] = depth[i] - highest[i];
    for(int y = 0; y < nh; y++)
      for(int x = 0; x < nw; x++)
        sample[(size_t)nw * y + x] = fabsf(depth[(size_t)w * y * step + x * step]);
    done = dt_app_filter_median(sample, noise, nw, nh, 9);
  }
  if(done)
  {
    dt_box_max(highest, h, w, 1, (int)ceil(r));
    for(int y = 0; y < h; y++)
      for(int x = 0; x < w; x++)
      {
        const size_t i = (size_t)w * y + x;
        if(depth[i] != highest[i] || depth[i] <= HOLLOW_MIN) continue;
        const float contrast
          = depth[i] / MAX(1.4826f * noise[(size_t)nw * (y / step) + x / step], 1e-4f);
        if(contrast <= CONTRAST_MIN) continue;
        const _hollow_t hollow
          = { contrast, depth[i], x * k + k / 2, y * k + k / 2, radius, found->len };
        g_array_append_val(found, hollow);
      }
  }
  dt_free_align(small);
  dt_free_align(depth);
  dt_free_align(highest);
  dt_free_align(sample);
  dt_free_align(noise);
  return done;
}

static int _deepest(const void *a,
                    const void *b)
{
  const _hollow_t *p = a, *q = b;
  if(p->depth != q->depth) return p->depth < q->depth ? 1 : -1;
  return p->order - q->order;
}

// keeps the deepest one at each place, whatever its size
static void _drop_twins(GArray *found,
                        const int width,
                        const int height)
{
  const int cell = 20, columns = width / cell + 3, rows = height / cell + 3;
  int *head = g_new(int, (size_t)columns * rows), *next = g_new(int, found->len + 1);
  for(size_t i = 0; i < (size_t)columns * rows; i++) head[i] = -1;
  _hollow_t *all = (_hollow_t *)found->data;
  int kept = 0;
  for(guint n = 0; n < found->len; n++)
  {
    const _hollow_t c = all[n];
    const int cx = c.x / cell + 1, cy = c.y / cell + 1;
    gboolean alone = TRUE;
    for(int j = -1; j <= 1 && alone; j++)
      for(int i = -1; i <= 1 && alone; i++)
        for(int g = head[(size_t)columns * (cy + j) + cx + i]; g >= 0 && alone; g = next[g])
          alone = hypot(c.x - all[g].x, c.y - all[g].y) >= MAX(c.radius, all[g].radius);
    if(!alone) continue;
    all[kept] = c;
    int *first = &head[(size_t)columns * cy + cx];
    next[kept] = *first;
    *first = kept++;
  }
  g_array_set_size(found, kept);
  g_free(head);
  g_free(next);
}

/* ---- the measures of one hollow ---- */

typedef struct _light_t
{
  const float *raw, *soft; // stops
  int width, height, across;
  double noise;
} _light_t;

// the plane a + b * u + c * v nearest to the count values
static void _fit_plane(const double *u,
                       const double *v,
                       const float *values,
                       const uint8_t *use,
                       const int count,
                       double *plane)
{
  double m[3][4] = { { 0.0 } };
  for(int i = 0; i < count; i++)
  {
    if(use && !use[i]) continue;
    const double row[4] = { 1.0, u[i], v[i], values[i] };
    for(int a = 0; a < 3; a++)
      for(int b = 0; b < 4; b++) m[a][b] += row[a] * row[b];
  }
  for(int a = 0; a < 3; a++)
  {
    int best = a;
    for(int b = a + 1; b < 3; b++)
      if(fabs(m[b][a]) > fabs(m[best][a])) best = b;
    for(int c = 0; c < 4; c++)
    {
      const double t = m[a][c];
      m[a][c] = m[best][c];
      m[best][c] = t;
    }
    if(fabs(m[a][a]) < 1e-12) continue;
    for(int b = 0; b < 3; b++)
    {
      if(b == a) continue;
      const double f = m[b][a] / m[a][a];
      for(int c = a; c < 4; c++) m[b][c] -= f * m[a][c];
    }
  }
  for(int a = 0; a < 3; a++) plane[a] = fabs(m[a][a]) < 1e-12 ? 0.0 : m[a][3] / m[a][a];
}

// the light around the hollow, from x0, y0
static gboolean _window(const _light_t *l,
                        const double r,
                        const int x0,
                        const int y0,
                        const int w,
                        const int h,
                        float *view)
{
  if(r < 6.0)
  {
    for(int y = 0; y < h; y++)
      memcpy(view + (size_t)w * y, l->soft + (size_t)l->width * (y0 + y) + x0, sizeof(float) * w);
    return TRUE;
  }
  const int left = MAX(0, x0 - 4), top = MAX(0, y0 - 4);
  const int lw = MIN(l->width, x0 + w + 4) - left, lh = MIN(l->height, y0 + h + 4) - top;
  float *large = dt_alloc_align_float((size_t)lw * lh);
  if(!large) return FALSE;
  for(int y = 0; y < lh; y++)
    memcpy(large + (size_t)lw * y, l->raw + (size_t)l->width * (top + y) + left, sizeof(float) * lw);
  const gboolean done = dt_app_filter_gaussian(large, large, lw, lh, r / 6.0);
  for(int y = 0; y < h; y++)
    memcpy(view + (size_t)w * y, large + (size_t)lw * (y0 - top + y) + x0 - left, sizeof(float) * w);
  dt_free_align(large);
  return done;
}

// takes away the plane of the ring around, then measures the shape that is left
static gboolean _measure(const _light_t *l,
                         const _hollow_t *hollow,
                         dt_app_defect_t *defect)
{
  const int x = hollow->x, y = hollow->y;
  const double r = hollow->radius;
  const int side = (int)ceil(4.0 * r) + 2;
  const int x0 = MAX(0, x - side), x1 = MIN(l->width, x + side + 1);
  const int y0 = MAX(0, y - side), y1 = MIN(l->height, y + side + 1);
  const int w = x1 - x0, h = y1 - y0, size = w * h;

  gboolean done = FALSE;
  float *view = g_try_malloc_n(size, 3 * sizeof(float));
  double *deep = g_try_malloc_n(size, 3 * sizeof(double));
  int *stack = g_try_malloc_n(size, sizeof(int));
  uint8_t *flag = g_try_malloc0(2 * (size_t)size);
  if(!view || !deep || !stack || !flag || !_window(l, r, x0, y0, w, h, view)) goto end;

  // the ring
  double *u = deep + size, *v = u + size;
  float *values = view + size, *rest = values + size;
  int ring = 0;
  for(int j = 0; j < h; j++)
    for(int i = 0; i < w; i++)
    {
      const double d = hypot(x0 + i - x, y0 + j - y);
      if(d <= 2.2 * r || d > 4.0 * r) continue;
      u[ring] = (x0 + i - x) / r;
      v[ring] = (y0 + j - y) / r;
      values[ring++] = view[w * j + i];
    }
  if(ring < 3) goto end;
  double plane[3];
  _fit_plane(u, v, values, NULL, ring, plane);
  for(int i = 0; i < ring; i++) rest[i] = fabs(values[i] - plane[0] - plane[1] * u[i] - plane[2] * v[i]);
  const double limit = 2.5 * 1.4826 * dt_app_filter_middle(rest, ring) + 1e-5;
  uint8_t *use = flag + size;
  for(int i = 0; i < ring; i++)
    use[i] = fabs(values[i] - plane[0] - plane[1] * u[i] - plane[2] * v[i]) < limit;
  _fit_plane(u, v, values, use, ring, plane);

  double sum = 0.0, sum2 = 0.0, most = 0.0;
  for(int i = 0; i < ring; i++)
  {
    const double d = plane[0] + plane[1] * u[i] + plane[2] * v[i] - values[i];
    rest[i] = fabs(d);
    most = MAX(most, fabs(d));
    sum += d;
    sum2 += d * d;
  }
  const double spread = sqrt(MAX(0.0, sum2 / ring - (sum / ring) * (sum / ring)));
  const double noise = 1.4826 * dt_app_filter_middle(rest, ring) + 1e-5;

  double heart = 0.0;
  int hearts = 0;
  for(int j = 0; j < h; j++)
    for(int i = 0; i < w; i++)
    {
      const double dx = x0 + i - x, dy = y0 + j - y;
      deep[w * j + i] = plane[0] + plane[1] * dx / r + plane[2] * dy / r - view[w * j + i];
      if(hypot(dx, dy) > MAX(1.0, r * 0.4)) continue;
      heart += deep[w * j + i];
      hearts++;
    }
  const double depth = heart / hearts;
  const int start = w * (y - y0) + x - x0;
  if(depth <= 0.0 || deep[start] <= depth / 2.0) goto end;

  // the spot: what is in one piece with its middle, at half the depth
  int todo = 0, area = 0;
  int bx0 = x, bx1 = x, by0 = y, by1 = y;
  double sx = 0.0, sy = 0.0, sxx = 0.0, syy = 0.0, sxy = 0.0;
  stack[todo++] = start;
  flag[start] = 1;
  while(todo)
  {
    const int at = stack[--todo], i = at % w, j = at / w;
    const double px = i + x0 - x, py = j + y0 - y;
    area++;
    sx += px;
    sy += py;
    sxx += px * px;
    syy += py * py;
    sxy += px * py;
    bx0 = MIN(bx0, i + x0);
    bx1 = MAX(bx1, i + x0);
    by0 = MIN(by0, j + y0);
    by1 = MAX(by1, j + y0);
    const int near[4] = { i ? at - 1 : -1, i < w - 1 ? at + 1 : -1, j ? at - w : -1, j < h - 1 ? at + w : -1 };
    for(int k = 0; k < 4; k++)
    {
      if(near[k] < 0 || flag[near[k]] || deep[near[k]] <= depth / 2.0) continue;
      flag[near[k]] = 1;
      stack[todo++] = near[k];
    }
  }
  double length, thickness;
  dt_app_search_shape(area, sx, sy, sxx, syy, sxy, &length, &thickness);
  const double radius = sqrt(area / G_PI);
  const double cx = x + sx / area, cy = y + sy / area;

  double slice[8] = { 0.0 }, inside = 0.0, inside2 = 0.0, cover = 0.0;
  int slices[8] = { 0 }, insides = 0;
  for(int j = 0; j < h; j++)
    for(int i = 0; i < w; i++)
    {
      const double dx = x0 + i - x, dy = y0 + j - y, d = hypot(dx, dy), value = deep[w * j + i];
      if(flag[w * j + i]) cover = MAX(cover, hypot(x0 + i - cx, y0 + j - cy));
      if(d <= radius * 0.7)
      {
        inside += value;
        inside2 += value * value;
        insides++;
      }
      if(d <= radius * 0.5 || d > radius * 1.1 + 0.5) continue;
      const int k = (int)floor((atan2(dy, dx) + G_PI) / (G_PI / 4.0)) % 8;
      slice[k] += value;
      slices[k]++;
    }
  double mean = 0.0, uneven = 0.0;
  for(int k = 0; k < 8; k++)
  {
    slice[k] = slices[k] ? slice[k] / slices[k] : 0.0;
    mean += slice[k] / 8.0;
  }
  for(int k = 0; k < 8; k++) uneven += (slice[k] - mean) * (slice[k] - mean) / 8.0;
  uneven = sqrt(uneven);
  inside /= insides;
  const double flat = sqrt(MAX(0.0, inside2 / insides - inside * inside));

  const double contrast = log(depth), extent = log(radius * 1000.0 / l->across);
  const double ratio = length / thickness;
  const int edge = MIN(MIN(x, y), MIN(l->width - x, l->height - y));
  const double measures[DT_APP_SENSOR_MEASURES] = {
    log(hollow->contrast),
    contrast,
    log(depth / noise),
    log(spread / depth + 1e-4),
    log(most / depth + 1e-4),
    ratio,
    area / (G_PI / 4.0 * length * thickness * 4.0 / 3.0),
    log(uneven / depth + 0.02),
    hypot(plane[1], plane[2]) / depth,
    extent,
    log(noise / l->noise + 0.05),
    plane[0],
    flat / depth,
    (double)edge / l->across < 0.004 ? 1.0 : 0.0,
    contrast * contrast,
    extent * extent,
    ratio * ratio,
  };
  *defect = (dt_app_defect_t){ .x = cx, .y = cy, .contrast = -depth, .radius = radius,
                               .length = length, .box = { bx0, by0, bx1 + 1, by1 + 1 },
                               .count = 1, .cover = cover + 0.5, .sure = TRUE };
  defect->score = dt_app_search_score(dt_app_sensor_weights, measures, DT_APP_SENSOR_MEASURES,
                                      DT_APP_SENSOR_BIAS);
  done = TRUE;

end:
  g_free(view);
  g_free(deep);
  g_free(stack);
  g_free(flag);
  return done;
}

// of the finest detail of the whole picture
static double _noise(const float *light,
                     const int width,
                     const int height)
{
  float *soft = dt_alloc_align_float((size_t)width * height);
  const int w = (width + 2) / 3, h = (height + 2) / 3;
  float *fine = dt_alloc_align_float((size_t)w * h);
  double noise = -1.0;
  if(soft && fine && dt_app_filter_gaussian(light, soft, width, height, 1.0))
  {
    for(int y = 0; y < h; y++)
      for(int x = 0; x < w; x++)
      {
        const size_t i = (size_t)width * y * 3 + x * 3;
        fine[(size_t)w * y + x] = fabsf(light[i] - soft[i]);
      }
    noise = MAX(1.4826 * dt_app_filter_middle(fine, (size_t)w * h), 1e-5);
  }
  dt_free_align(soft);
  dt_free_align(fine);
  return noise;
}

dt_app_defects_t *dt_app_search_hollows(const float *light,
                                        const int width,
                                        const int height,
                                        const int across,
                                        const float least,
                                        const dt_app_search_watch_t *watch)
{
  if(width < 1 || height < 1 || across < 1) return NULL;
  const size_t size = (size_t)width * height;
  float *raw = dt_alloc_align_float(size), *soft = dt_alloc_align_float(size);
  GArray *hollows = g_array_new(FALSE, FALSE, sizeof(_hollow_t));
  GArray *found = g_array_new(FALSE, FALSE, sizeof(dt_app_defect_t));
  dt_app_defect_t *of = NULL;
  gboolean done = raw && soft && dt_app_search_step(watch, 0.0f);
  _light_t l = { raw, soft, width, height, across, 0.0 };
  if(done)
  {
    DT_OMP_FOR()
    for(size_t i = 0; i < size; i++) raw[i] = log2f(MAX(light[i], 1e-4f));
    l.noise = _noise(raw, width, height);
    done = l.noise > 0.0 && dt_app_filter_gaussian(raw, soft, width, height, 0.7);
  }
  for(int i = 0; i < G_N_ELEMENTS(_radii) && done; i++)
    done = dt_app_search_step(watch, 0.1f + 0.06f * i)
           && _find_hollows(raw, width, height, _radii[i], hollows);
  if(done)
  {
    if(hollows->len) qsort(hollows->data, hollows->len, sizeof(_hollow_t), _deepest);
    _drop_twins(hollows, width, height);
    of = g_new0(dt_app_defect_t, hollows->len + 1);
  }
  const _hollow_t *all = (const _hollow_t *)hollows->data;
  const int count = hollows->len;
  for(int from = 0; from < count && done; from += BATCH)
  {
    const int until = MIN(count, from + BATCH);
    done = dt_app_search_step(watch, 0.6f + 0.4f * from / count);
    if(!done) break;
    DT_OMP_PRAGMA(parallel for default(firstprivate) schedule(dynamic, 4)
                  num_threads(darktable.num_openmp_threads))
    for(int i = from; i < until; i++)
      if(!_measure(&l, all + i, of + i)) of[i].score = 0.0f;
  }
  for(int i = 0; i < count && done; i++)
  {
    if(of[i].score < least) continue;
    of[i].points = g_new(float, 2);
    of[i].points[0] = of[i].x;
    of[i].points[1] = of[i].y;
    g_array_append_val(found, of[i]);
  }
  g_free(of);
  g_array_free(hollows, TRUE);
  dt_free_align(raw);
  dt_free_align(soft);
  if(done) return dt_app_defects_new(found);
  dt_app_defects_clear(found);
  return NULL;
}

dt_app_defects_t *dt_app_search_sensor(const float *light,
                                       const int width,
                                       const int height,
                                       const int across,
                                       const dt_app_search_watch_t *watch)
{
  return dt_app_search_hollows(light, width, height, across, dt_app_search_sensor_threshold(1.0f),
                               watch);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
