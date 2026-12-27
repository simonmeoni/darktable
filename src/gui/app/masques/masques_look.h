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

#include "develop/imageop.h"

G_BEGIN_DECLS

/* what the masks look at in the photo: the zone, as darktable drew it, and a
   color as a range of colors sees it. GUI thread. */

/** lays the zone of that instance over the photo, red, green and blue 0 to 1.
 *  FALSE: there is nothing to show yet */
gboolean dt_app_zone_look_draw(cairo_t *cr,
                               const int width,
                               const int height,
                               dt_iop_module_t *carrier,
                               const double color[3]);

/** how much of the photo is in it, 0 to 1; negative when it is not known */
double dt_app_zone_look_share(dt_iop_module_t *carrier);

/** darktable only keeps the masks that a module uses: from now on, all. TRUE
 *  the first time: those of what was already computed are not there */
gboolean dt_app_zone_look_keep(void);

void dt_app_zone_look_forget(void);

/** hue 0 to 1 and chroma x 100, as DT_APP_COLOR_HUE and DT_APP_COLOR_CHROMA */
typedef void (*dt_app_color_picked_t)(const float hue,
                                      const float chroma,
                                      gpointer data);

/** the color at u, v where a mask is applied. Computed away from here, then
 *  picked is called, unless the photo changed. FALSE: one is already on */
gboolean dt_app_zone_pick_color(const float u,
                                const float v,
                                dt_app_color_picked_t picked,
                                gpointer data);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
