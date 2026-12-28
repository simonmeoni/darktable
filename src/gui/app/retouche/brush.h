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

#include <glib.h>
#include <stdint.h>

G_BEGIN_DECLS

/* small calculations of the retouch tool, without interface */

/* the size of the brush, 1 to 100, is not a length: it goes slowly for dust
   and fast for objects. The radius is a fraction of the smallest side. */
#define DT_APP_BRUSH_MAX 100
float dt_app_brush_radius(const float size);
float dt_app_brush_size(const float radius);

/** the photo screen by screen, one line to the right, the next to the left.
 *  view_w, view_h: the part of the photo that is seen, 0 to 1. Gives the
 *  middle of the screen number step, that is counted from 0 and goes round,
 *  and returns how many there are. */
int dt_app_sweep(const float view_w,
                 const float view_h,
                 const int step,
                 float *x,
                 float *y);

/** what stands out of its surroundings, light or dark, in white on gray.
 *  bgrx: 4 bytes per pixel. radius: of the surroundings, in pixels.
 *  threshold: 1 to 25. gray gets width * height values from 0 to 1. */
void dt_app_reveal(const uint8_t *bgrx,
                   const int stride,
                   const int width,
                   const int height,
                   const int radius,
                   const float threshold,
                   float *gray);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
