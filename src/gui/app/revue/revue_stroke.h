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

G_BEGIN_DECLS

/* the line in the middle of a hair or a scratch, from the pixels it is made
   of. A calculation only. */

/** pixels: count pairs x, y, all in one piece. Gives how many points the line
 *  has, 2 or more, and the points, to g_free(): along the longest way, with a
 *  return trip on each branch, so that it stays one line. reach: what the
 *  farthest pixel is at. 0 without memory. */
int dt_app_stroke_trace(const int *pixels,
                        const int count,
                        float **points,
                        float *reach);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
