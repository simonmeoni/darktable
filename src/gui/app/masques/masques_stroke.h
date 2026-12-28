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

#include "gui/app/app_shell.h"

G_BEGIN_DECLS

/* a brush in the hand, for the masks and for the skin. Points are pairs of u, v;
   radius and soft as dt_app_area_add_stroke() wants them. */

#define DT_APP_STROKE_MAX 160
#define DT_APP_STROKE_POINTS (DT_APP_STROKE_MAX + 1)

/** points has room for DT_APP_STROKE_POINTS; returns how many there are */
int dt_app_stroke_thin(const float *raw,
                       const int count,
                       const float radius,
                       float *points);

/** what was painted since the button is down */
void dt_app_stroke_draw(cairo_t *cr,
                        const float *raw,
                        const int count,
                        const float brush,
                        const float soft,
                        const gboolean erasing,
                        const double color[3]);

/** the circle around the pointer */
void dt_app_stroke_draw_brush(cairo_t *cr,
                              const dt_app_pointer_t *p,
                              const float brush,
                              const float soft,
                              const gboolean erasing);

/** draws the path so that it is seen on any photo */
void dt_app_white_on_black(cairo_t *cr,
                           const double width);

/** the one chosen for the zones: red, green, blue, 0 to 1 */
const double *dt_app_zone_color(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
