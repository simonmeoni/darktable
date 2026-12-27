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
#include "gui/app/revue/revue_calc.h"

// how much darker the spot is than the skin around, in stops, in each color
static void _find_drop(const float *rgb,
                       const int width,
                       const int height,
                       const dt_app_defect_t *d,
                       float *drop)
{
  const float inner = MAX(1.0f, 0.6f * d->radius), from = 1.5f * d->cover + 1.0f, until = from + MAX(2.0f, d->radius);
  double in[3] = { 0.0 }, out[3] = { 0.0 };
  int ins = 0, outs = 0;
  for(int y = MAX(0, (int)(d->y - until)); y <= MIN(height - 1, (int)(d->y + until) + 1); y++)
    for(int x = MAX(0, (int)(d->x - until)); x <= MIN(width - 1, (int)(d->x + until) + 1); x++)
    {
      const float far = hypotf(x - d->x, y - d->y);
      const float *p = rgb + 3 * ((size_t)width * y + x);
      if(far <= inner)
      {
        ins++;
        for(int c = 0; c < 3; c++) in[c] += p[c];
      }
      else if(far >= from && far <= until)
      {
        outs++;
        for(int c = 0; c < 3; c++) out[c] += p[c];
      }
    }
  for(int c = 0; c < 3; c++)
    drop[c] = ins && outs ? log2(MAX(out[c] / outs, 1e-4) / MAX(in[c] / ins, 1e-4)) : 0.0f;
}

dt_app_defects_t *dt_app_search_skin(const float *rgb,
                                     const int width,
                                     const int height,
                                     const int across,
                                     const dt_app_search_watch_t *watch)
{
  if(width < 1 || height < 1) return NULL;
  const size_t size = (size_t)width * height;
  float *light = dt_alloc_align_float(size);
  if(!light) return NULL;
  DT_OMP_FOR_SIMD()
  for(size_t i = 0; i < size; i++) light[i] = (rgb[3 * i] + rgb[3 * i + 1] + rgb[3 * i + 2]) / 3.0f;
  dt_app_defects_t *found
    = dt_app_search_hollows(light, width, height, across, dt_app_search_skin_threshold(1.0f), watch);
  dt_free_align(light);
  for(int i = 0; found && i < found->count; i++)
  {
    dt_app_defect_t *d = found->list + i;
    float drop[3];
    _find_drop(rgb, width, height, d, drop);
    // blood takes the green and leaves the red; what is brown or is a scar
    // takes both
    d->sure = drop[1] > 0.0f && drop[1] < 1.0f && drop[0] < 0.45f * drop[1]
              && d->length < 4.0f * d->radius;
  }
  return found;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
