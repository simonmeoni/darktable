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

#pragma once

#include "gui/app/revue/revue_search.h"
#include "gui/app/revue/revue_weights.h"

#include <math.h>

G_BEGIN_DECLS

/* what the two searches share */

/** how sure it is, from 0 to 1 */
static inline float dt_app_search_score(const dt_app_weight_t *weights,
                                        const double *measures,
                                        const int count,
                                        const double bias)
{
  double sum = bias;
  for(int i = 0; i < count; i++)
    sum += weights[i].weight * CLAMP((measures[i] - weights[i].mean) / weights[i].spread, -5.0, 5.0);
  return 1.0 / (1.0 + exp(-CLAMP(sum, -50.0, 50.0)));
}

/** length and width of the rectangle that has these sums over its pixels */
static inline void dt_app_search_shape(const double area,
                                       const double x,
                                       const double y,
                                       const double xx,
                                       const double yy,
                                       const double xy,
                                       double *length,
                                       double *width)
{
  const double cx = x / area, cy = y / area;
  const double sxx = xx / area - cx * cx + 1.0 / 12.0;
  const double syy = yy / area - cy * cy + 1.0 / 12.0;
  const double sxy = xy / area - cx * cy;
  const double t = sqrt((sxx - syy) * (sxx - syy) / 4.0 + sxy * sxy);
  *length = sqrt(12.0 * ((sxx + syy) / 2.0 + t));
  *width = sqrt(12.0 * MAX((sxx + syy) / 2.0 - t, 1.0 / 12.0));
}

static inline gboolean dt_app_search_step(const dt_app_search_watch_t *watch,
                                          const float done)
{
  return !watch || watch->step(watch->data, done);
}

/** as dt_app_search_scan(), at one size only and about tile_size pixels at a time */
dt_app_defects_t *dt_app_search_scan_tiled(const uint8_t *rgb,
                                           const int width,
                                           const int height,
                                           const size_t tile_size,
                                           const dt_app_search_watch_t *watch);

/** as dt_app_search_sensor(), down to the score least */
dt_app_defects_t *dt_app_search_hollows(const float *light,
                                        const int width,
                                        const int height,
                                        const int across,
                                        const float least,
                                        const dt_app_search_watch_t *watch);

/** those of the array of dt_app_defect_t, that is freed, the surest first */
dt_app_defects_t *dt_app_defects_new(GArray *found);

void dt_app_defects_clear(GArray *found);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
