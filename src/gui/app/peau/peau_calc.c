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

#include "gui/app/peau/peau_calc.h"

#include <math.h>

// channels of atrous.c
#define LIGHT 0
#define COLOR 1
#define EDGES 2

// written for a smoothing of 0, with the module off: with none at all, the
// curves would not say the texture any more
#define LEAST 0.01

// what goes at 100: with nothing left, a face looks like wax
#define MOST 0.85

// the grain of the skin, in pixels: smaller than that. At most 8, for the
// largest spots to be within reach of the module
static double _grain(const double longest)
{
  return CLAMP(0.0007 * longest, 1.4, 8.0);
}

#define SPOTS 0.26

// the largest that are softened, in pixels: 100 is 28 times the grain
static double _spots(const double size,
                     const double grain)
{
  return grain * (2.0 + SPOTS * CLAMP(size, 5.0, 100.0));
}

// where a size of detail is on the curves: get_scales() of atrous.c, with the
// scale i taken for details of 2^(i + 0.5) pixels
static double _place(const double pixels,
                     const double longest)
{
  const double support = MIN(513.0, MAX(0.2 * longest, 16.0));
  return CLAMP(1.0 - log2(pixels) / log2((support - 1.0) * 0.5), 0.02, 0.98);
}

static double _pixels(const double place,
                      const double longest)
{
  const double support = MIN(513.0, MAX(0.2 * longest, 16.0));
  return exp2((1.0 - place) * log2((support - 1.0) * 0.5));
}

void dt_app_skin_to_curves(const double v[DT_APP_SKIN_SETTINGS],
                           const double longest,
                           float *x,
                           float *y)
{
  const double smooth = v[DT_APP_SKIN_SMOOTH] < 1.0
    ? LEAST : MIN(v[DT_APP_SKIN_SMOOTH] / 100.0, 1.0);
  const double lost = 1.0 - CLAMP(v[DT_APP_SKIN_TEXTURE] / 100.0, 0.0, 1.0);
  const double grain = _grain(longest);
  const double fine = _place(2.0 * grain, longest);
  const double coarse = _place(_spots(v[DT_APP_SKIN_SIZE], grain), longest);
  // the module gives back the square of twice y
  const double spots = 0.5 * sqrt(1.0 - MOST * smooth), texture = 0.5 * sqrt(1.0 - smooth * lost * lost);
  const double places[DT_APP_ATROUS_BANDS] =
    { 0.0, MAX(coarse - 0.08, 0.5 * coarse), coarse, fine, _place(grain, longest), 1.0 };
  const double values[DT_APP_ATROUS_BANDS] = { 0.5, 0.5, spots, spots, texture, texture };
  for(int k = 0; k < DT_APP_ATROUS_BANDS; k++)
  {
    x[LIGHT * DT_APP_ATROUS_BANDS + k] = x[COLOR * DT_APP_ATROUS_BANDS + k] = places[k];
    y[LIGHT * DT_APP_ATROUS_BANDS + k] = y[COLOR * DT_APP_ATROUS_BANDS + k] = values[k];
    // the features of a face are edges: they stay sharp
    y[EDGES * DT_APP_ATROUS_BANDS + k] = 1.0f;
  }
}

gboolean dt_app_skin_from_curves(const float *x,
                                 const float *y,
                                 const double longest,
                                 double v[DT_APP_SKIN_SETTINGS])
{
  const double spots = 2.0 * y[2], texture = 2.0 * y[4];
  const double smooth = CLAMP((1.0 - spots * spots) / MOST, LEAST, 1.0);
  const double lost = sqrt(CLAMP((1.0 - texture * texture) / smooth, 0.0, 1.0));
  v[DT_APP_SKIN_SMOOTH] = round(smooth * 100.0);
  v[DT_APP_SKIN_SIZE] = CLAMP(round((_pixels(x[2], longest) / _grain(longest) - 2.0) / SPOTS), 5.0, 100.0);
  v[DT_APP_SKIN_TEXTURE] = round(100.0 * (1.0 - lost));
  float again_x[DT_APP_ATROUS_CHANNELS * DT_APP_ATROUS_BANDS];
  float again_y[DT_APP_ATROUS_CHANNELS * DT_APP_ATROUS_BANDS];
  for(int k = 0; k < DT_APP_ATROUS_CHANNELS * DT_APP_ATROUS_BANDS; k++)
  {
    again_x[k] = x[k];
    again_y[k] = y[k];
  }
  dt_app_skin_to_curves(v, longest, again_x, again_y);
  for(int k = 0; k < DT_APP_ATROUS_CHANNELS * DT_APP_ATROUS_BANDS; k++)
    if(fabsf(again_x[k] - x[k]) > 0.004f || fabsf(again_y[k] - y[k]) > 0.004f) return FALSE;
  return TRUE;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
