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

#include <cairo.h>
#include <glib.h>

G_BEGIN_DECLS

/* two ways to look at the photo of the screen. Computed apart, drawn over the
   photo, never part of it. */

/** defects in white on gray. threshold: 1 to 25, 0 for none */
void dt_app_looks_reveal(const float threshold);
gboolean dt_app_looks_revealing(void);

/** the photo before any change, while it is asked for */
void dt_app_looks_original(const gboolean shown);
gboolean dt_app_looks_original_ready(void);

/** TRUE when it covers the photo */
gboolean dt_app_looks_draw(cairo_t *cr,
                           const int width,
                           const int height);

/** computes nothing any more until the next request */
void dt_app_looks_stop(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
