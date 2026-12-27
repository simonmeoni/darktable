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

#include "gui/app/retouche/brush.h"
#include "common/darktable.h"

#include <math.h>
#include <stdlib.h>

#define SMALLEST 0.0004f
#define LARGEST 0.1f

float dt_app_brush_radius(const float size)
{
  const float s = size / DT_APP_BRUSH_MAX;
  return SMALLEST + (LARGEST - SMALLEST) * s * s;
}

float dt_app_brush_size(const float radius)
{
  const float s = sqrtf(MAX(0.0f, radius - SMALLEST) / (LARGEST - SMALLEST));
  return CLAMPS(s * DT_APP_BRUSH_MAX, 1.0f, (float)DT_APP_BRUSH_MAX);
}

static float _middle(const float view,
                     const int count,
                     const int i)
{
  // evenly spread from one edge to the other: the overlap is shared
  return count < 2 ? 0.5f : 0.5f * view + (1.0f - view) * i / (count - 1);
}

int dt_app_sweep(const float view_w,
                 const float view_h,
                 const int step,
                 float *x,
                 float *y)
{
  const int across = MAX(1, (int)ceilf(1.0f / CLAMPS(view_w, 0.01f, 1.0f) - 1e-3f));
  const int down = MAX(1, (int)ceilf(1.0f / CLAMPS(view_h, 0.01f, 1.0f) - 1e-3f));
  const int i = step % (across * down);
  const int line = i / across, column = i % across;
  *x = _middle(view_w, across, line % 2 ? across - 1 - column : column);
  *y = _middle(view_h, down, line);
  return across * down;
}

// the mean over a square, in two passes. The edges are repeated.
static void _mean(float *values,
                  float *other,
                  const int width,
                  const int height,
                  const int radius)
{
  const float n = 2 * radius + 1;
  DT_OMP_FOR()
  for(int y = 0; y < height; y++)
  {
    const float *in = values + (size_t)y * width;
    double sum = 0.0;
    for(int x = -radius; x <= radius; x++) sum += in[CLAMP(x, 0, width - 1)];
    for(int x = 0; x < width; x++)
    {
      // turned: the second pass reads along the lines again
      other[(size_t)x * height + y] = sum / n;
      sum += in[MIN(x + radius + 1, width - 1)] - in[MAX(x - radius, 0)];
    }
  }
  DT_OMP_FOR()
  for(int x = 0; x < width; x++)
  {
    const float *in = other + (size_t)x * height;
    double sum = 0.0;
    for(int y = -radius; y <= radius; y++) sum += in[CLAMP(y, 0, height - 1)];
    for(int y = 0; y < height; y++)
    {
      values[(size_t)y * width + x] = sum / n;
      sum += in[MIN(y + radius + 1, height - 1)] - in[MAX(y - radius, 0)];
    }
  }
}

void dt_app_reveal(const uint8_t *bgrx,
                   const int stride,
                   const int width,
                   const int height,
                   const int radius,
                   const float threshold,
                   float *gray)
{
  const size_t size = (size_t)width * height;
  float *around = malloc(sizeof(float) * size);
  float *other = malloc(sizeof(float) * size);
  if(!around || !other)
  {
    free(around);
    free(other);
    memset(gray, 0, sizeof(float) * size);
    return;
  }
  DT_OMP_FOR()
  for(int y = 0; y < height; y++)
    for(int x = 0; x < width; x++)
    {
      const uint8_t *p = bgrx + (size_t)y * stride + 4 * x;
      gray[(size_t)y * width + x] = around[(size_t)y * width + x] =
        0.15f * p[0] + 0.6f * p[1] + 0.25f * p[2];
    }
  // the grain is evened out, twice the mean is close to a round blur
  _mean(gray, other, width, height, 1);
  _mean(around, other, width, height, MAX(2, radius));
  _mean(around, other, width, height, MAX(2, radius));
  for(size_t i = 0; i < size; i++)
    gray[i] = CLAMPS((36.0f + 34.0f * MAX(0.0f, fabsf(gray[i] - around[i]) - threshold)) / 255.0f,
                     0.0f, 1.0f);
  free(around);
  free(other);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
