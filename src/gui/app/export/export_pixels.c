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

#include "gui/app/export/export_pixels.h"
#include "common/darktable.h"

#include <math.h>
#include <string.h>

#define RADIUS_MAX 4

static inline float _get(const void *pixels,
                         const size_t i,
                         const int bpp)
{
  return bpp == 8 ? ((const uint8_t *)pixels)[i] : ((const uint16_t *)pixels)[i];
}

static inline void _put(void *pixels,
                        const size_t i,
                        const int bpp,
                        const float value)
{
  if(bpp == 8) ((uint8_t *)pixels)[i] = roundf(CLAMP(value, 0.0f, 255.0f));
  else ((uint16_t *)pixels)[i] = roundf(CLAMP(value, 0.0f, 65535.0f));
}

gboolean dt_app_export_sharpen(void *pixels,
                               const int width,
                               const int height,
                               const int bpp,
                               const dt_app_export_sharpen_t kind)
{
  // to be judged on a screen and on paper: ink spreads more on matte paper
  static const struct { float sigma, amount; } kinds[] =
    { { 0.0f, 0.0f }, { 0.6f, 0.45f }, { 1.1f, 0.90f }, { 0.9f, 0.60f } };
  const float sigma = kinds[kind].sigma, amount = kinds[kind].amount;
  if(kind == DT_APP_EXPORT_SHARPEN_NONE || width < 1 || height < 1) return TRUE;
  const int radius = MIN((int)ceilf(3.0f * sigma), RADIUS_MAX);
  float weight[2 * RADIUS_MAX + 1], sum = 0.0f;
  for(int k = -radius; k <= radius; k++)
    sum += weight[k + radius] = expf(-k * k / (2.0f * sigma * sigma));
  for(int k = 0; k <= 2 * radius; k++) weight[k] /= sum;
  // differences as small as noise are left alone
  const float least = 0.004f * (bpp == 8 ? 255.0f : 65535.0f);

  const size_t count = (size_t)width * height;
  float *const luma = dt_alloc_align_float(count);
  float *const blur = dt_alloc_align_float(count);
  if(!luma || !blur)
  {
    dt_free_align(luma);
    dt_free_align(blur);
    return FALSE;
  }
  DT_OMP_FOR()
  for(size_t i = 0; i < count; i++)
    luma[i] = 0.2126f * _get(pixels, 4 * i, bpp) + 0.7152f * _get(pixels, 4 * i + 1, bpp)
              + 0.0722f * _get(pixels, 4 * i + 2, bpp);
  DT_OMP_FOR()
  for(int y = 0; y < height; y++)
    for(int x = 0; x < width; x++)
    {
      float value = 0.0f;
      for(int k = -radius; k <= radius; k++)
        value += weight[k + radius] * luma[(size_t)width * y + CLAMP(x + k, 0, width - 1)];
      blur[(size_t)width * y + x] = value;
    }
  DT_OMP_FOR()
  for(int y = 0; y < height; y++)
    for(int x = 0; x < width; x++)
    {
      const size_t i = (size_t)width * y + x;
      float value = 0.0f;
      for(int k = -radius; k <= radius; k++)
        value += weight[k + radius] * blur[(size_t)width * CLAMP(y + k, 0, height - 1) + x];
      const float diff = luma[i] - value;
      const float add = amount * copysignf(fmaxf(fabsf(diff) - least, 0.0f), diff);
      if(add != 0.0f)
        for(int c = 0; c < 3; c++) _put(pixels, 4 * i + c, bpp, _get(pixels, 4 * i + c, bpp) + add);
    }
  dt_free_align(luma);
  dt_free_align(blur);
  return TRUE;
}

void *dt_app_export_add_border(const void *pixels,
                               const int width,
                               const int height,
                               const int bpp,
                               const int border)
{
  const size_t pixel = bpp / 2, row = pixel * (width + 2 * border);
  const size_t size = row * (height + 2 * border);
  uint8_t *out = dt_alloc_aligned(size);
  if(!out) return NULL;
  // the highest value of the three is the white of any RGB profile
  memset(out, 0xff, size);
  for(int y = 0; y < height; y++)
    memcpy(out + row * (y + border) + pixel * border, (const uint8_t *)pixels + pixel * width * y,
           pixel * width);
  return out;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
