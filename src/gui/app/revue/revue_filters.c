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

#include "gui/app/revue/revue_filters.h"
#include "common/darktable.h"

// columns that are worked on together
#define CHUNK 64

gboolean dt_app_filter_mean(const float *in,
                            float *out,
                            const int width,
                            const int height,
                            const int size)
{
  const int r = size / 2;
  float *temp = dt_alloc_align_float((size_t)width * height);
  if(!temp) return FALSE;

  DT_OMP_FOR()
  for(int from = 0; from < width; from += CHUNK)
  {
    const int count = MIN(CHUNK, width - from);
    double sum[CHUNK] = { 0.0 };
    for(int k = -r; k <= r; k++)
    {
      const float *row = in + (size_t)width * dt_app_filter_mirror(k, height) + from;
      for(int i = 0; i < count; i++) sum[i] += row[i];
    }
    for(int y = 0; y < height; y++)
    {
      float *to = temp + (size_t)width * y + from;
      const float *next = in + (size_t)width * dt_app_filter_mirror(y + r + 1, height) + from;
      const float *last = in + (size_t)width * dt_app_filter_mirror(y - r, height) + from;
      for(int i = 0; i < count; i++)
      {
        to[i] = sum[i] / size;
        sum[i] += (double)next[i] - last[i];
      }
    }
  }

  DT_OMP_FOR()
  for(int y = 0; y < height; y++)
  {
    const float *row = temp + (size_t)width * y;
    float *to = out + (size_t)width * y;
    double sum = 0.0;
    for(int k = -r; k <= r; k++) sum += row[dt_app_filter_mirror(k, width)];
    for(int x = 0; x < width; x++)
    {
      to[x] = sum / size;
      const float next = x + r + 1 < width ? row[x + r + 1] : row[dt_app_filter_mirror(x + r + 1, width)];
      const float last = x >= r ? row[x - r] : row[dt_app_filter_mirror(x - r, width)];
      sum += (double)next - last;
    }
  }
  dt_free_align(temp);
  return TRUE;
}

gboolean dt_app_filter_gaussian(const float *in,
                                float *out,
                                const int width,
                                const int height,
                                const double sigma)
{
  const int r = (int)(4.0 * sigma + 0.5);
  float *temp = dt_alloc_align_float((size_t)width * height);
  // dt_gaussian_kernel_1d() stops at 3 sigma
  float *kernel = dt_alloc_align_float(r + 1);
  size_t padded;
  float *rows = dt_alloc_perthread_float(width + 2 * r, &padded);
  if(!temp || !kernel || !rows)
  {
    dt_free_align(temp);
    dt_free_align(kernel);
    dt_free_align(rows);
    return FALSE;
  }
  double sum = 0.0;
  for(int k = -r; k <= r; k++) sum += exp(-0.5 * k * k / (sigma * sigma));
  for(int k = 0; k <= r; k++) kernel[k] = exp(-0.5 * k * k / (sigma * sigma)) / sum;

  DT_OMP_FOR()
  for(int y = 0; y < height; y++)
  {
    float *const restrict to = temp + (size_t)width * y;
    const float *const restrict middle = in + (size_t)width * y;
    for(int x = 0; x < width; x++) to[x] = kernel[0] * middle[x];
    for(int k = 1; k <= r; k++)
    {
      const float *const restrict up = in + (size_t)width * dt_app_filter_mirror(y - k, height);
      const float *const restrict down = in + (size_t)width * dt_app_filter_mirror(y + k, height);
      const float weight = kernel[k];
      for(int x = 0; x < width; x++) to[x] += weight * (up[x] + down[x]);
    }
  }

  DT_OMP_FOR()
  for(int y = 0; y < height; y++)
  {
    float *const restrict row = (float *)dt_get_perthread(rows, padded) + r;
    memcpy(row, temp + (size_t)width * y, sizeof(float) * width);
    for(int k = 1; k <= r; k++)
    {
      row[-k] = row[dt_app_filter_mirror(-k, width)];
      row[width - 1 + k] = row[dt_app_filter_mirror(width - 1 + k, width)];
    }
    float *const restrict to = out + (size_t)width * y;
    for(int x = 0; x < width; x++) to[x] = kernel[0] * row[x];
    for(int k = 1; k <= r; k++)
    {
      const float weight = kernel[k];
      for(int x = 0; x < width; x++) to[x] += weight * (row[x - k] + row[x + k]);
    }
  }
  dt_free_align(temp);
  dt_free_align(kernel);
  dt_free_align(rows);
  return TRUE;
}

/* ---- median ----

   the values of each column of the window are kept sorted, and so are those of
   the window: one step to the right takes a sorted column away and puts
   another one in, in one pass. */

#define MEDIAN_MAX 15

static void _insert(float *sorted,
                    const int count,
                    const float v)
{
  int i = count;
  for(; i && sorted[i - 1] > v; i--) sorted[i] = sorted[i - 1];
  sorted[i] = v;
}

static void _remove(float *sorted,
                    const int count,
                    const float v)
{
  int i = 0;
  while(i < count - 1 && sorted[i] != v) i++;
  for(; i < count - 1; i++) sorted[i] = sorted[i + 1];
}

static void _slide(const float *restrict from,
                   float *restrict to,
                   const int count,
                   const float *restrict gone,
                   const float *restrict come,
                   const int size)
{
  int g = 0, c = 0;
  for(int i = 0; i < count; i++)
  {
    const float v = from[i];
    if(g < size && v == gone[g])
    {
      g++;
      continue;
    }
    while(c < size && come[c] <= v) *to++ = come[c++];
    *to++ = v;
  }
  while(c < size) *to++ = come[c++];
}

static void _median_rows(const float *in,
                         float *out,
                         const int width,
                         const int height,
                         const int size,
                         const int from,
                         const int until,
                         float *columns)
{
  const int r = size / 2, count = size * size;
  float windows[2][MEDIAN_MAX * MEDIAN_MAX];
  for(int x = 0; x < width; x++)
    for(int k = 0; k < size; k++)
      _insert(columns + (size_t)size * x, k,
              in[(size_t)width * dt_app_filter_mirror(from - r + k, height) + x]);

  for(int y = from; y < until; y++)
  {
    if(y > from)
    {
      const float *gone = in + (size_t)width * dt_app_filter_mirror(y - r - 1, height);
      const float *come = in + (size_t)width * dt_app_filter_mirror(y + r, height);
      for(int x = 0; x < width; x++)
      {
        float *column = columns + (size_t)size * x;
        if(gone[x] == come[x]) continue;
        _remove(column, size, gone[x]);
        _insert(column, size - 1, come[x]);
      }
    }
    int now = 0, n = 0;
    for(int k = -r; k <= r; k++)
    {
      const float *column = columns + (size_t)size * dt_app_filter_mirror(k, width);
      for(int i = 0; i < size; i++) _insert(windows[now], n++, column[i]);
    }
    float *to = out + (size_t)width * y;
    to[0] = windows[now][count / 2];
    for(int x = 1; x < width; x++)
    {
      _slide(windows[now], windows[!now], count,
             columns + (size_t)size * dt_app_filter_mirror(x - r - 1, width),
             columns + (size_t)size * dt_app_filter_mirror(x + r, width), size);
      now = !now;
      to[x] = windows[now][count / 2];
    }
  }
}

gboolean dt_app_filter_median(const float *in,
                              float *out,
                              const int width,
                              const int height,
                              const int size)
{
  const int band = 64;
  size_t padded;
  float *columns = dt_alloc_perthread_float((size_t)width * size, &padded);
  if(!columns) return FALSE;
  DT_OMP_FOR()
  for(int from = 0; from < height; from += band)
    _median_rows(in, out, width, height, size, from, MIN(height, from + band),
                 dt_get_perthread(columns, padded));
  dt_free_align(columns);
  return TRUE;
}

/* ---- sizes ---- */

void dt_app_filter_shrink(const float *in,
                          float *out,
                          const int width,
                          const int height,
                          const int k)
{
  const int w = width / k, h = height / k;
  DT_OMP_FOR()
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++)
    {
      float sum = 0.0f;
      for(int j = 0; j < k; j++)
      {
        const float *row = in + (size_t)width * (y * k + j) + x * k;
        for(int i = 0; i < k; i++) sum += row[i];
      }
      out[(size_t)w * y + x] = sum / (k * k);
    }
}

void dt_app_filter_enlarge(const float *in,
                           const int in_width,
                           const int in_height,
                           float *out,
                           const int width,
                           const int height,
                           const int k)
{
  DT_OMP_FOR()
  for(int y = 0; y < height; y++)
  {
    const float *row = in + (size_t)in_width * MIN(y / k, in_height - 1);
    float *to = out + (size_t)width * y;
    for(int x = 0; x < width; x++) to[x] = row[MIN(x / k, in_width - 1)];
  }
}

// puts the value of rank n at its place, the smaller ones before it
static void _place(float *v,
                   const size_t count,
                   const size_t n)
{
  size_t low = 0, high = count - 1;
  while(low < high)
  {
    const float pivot = v[low + (high - low) / 2];
    size_t i = low, j = high;
    while(TRUE)
    {
      while(v[i] < pivot) i++;
      while(v[j] > pivot) j--;
      if(i >= j) break;
      const float t = v[i];
      v[i++] = v[j];
      v[j--] = t;
    }
    // all of low to j is at most pivot, all of j + 1 to high at least
    if(v[j] > pivot) j--;
    if(n <= j)
      high = j;
    else
      low = j + 1;
  }
}

float dt_app_filter_middle(float *values,
                           const size_t count)
{
  if(!count) return 0.0f;
  const size_t n = count / 2;
  _place(values, count, n);
  if(count & 1) return values[n];
  float below = values[0];
  for(size_t i = 1; i < n; i++) below = MAX(below, values[i]);
  return 0.5f * (below + values[n]);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
