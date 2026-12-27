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

/* the smoothing of the skin, as the "contrast equalizer" of darktable (atrous)
   writes it. That module takes the photo apart by size of detail, without
   crossing the strong edges, and gives each size back more or less. Here:

     larger than the spots to soften    given back as it is: the shapes, the
                                        light and shadow of the face
     from there to the grain of skin    less: spots, redness
     the grain of skin                  as "Garder la texture" says

   Nothing is ever moved. The sizes are parts of the photo, so that a small and
   a large file of it look the same. */

typedef enum dt_app_skin_setting_t
{
  DT_APP_SKIN_SMOOTH = 0, // 0 to 100
  DT_APP_SKIN_SIZE,       // 5 to 100
  DT_APP_SKIN_TEXTURE,    // 0 to 100
  DT_APP_SKIN_SETTINGS
} dt_app_skin_setting_t;

#define DT_APP_SKIN_START { 0.0, 40.0, 75.0 }

// those of src/iop/atrous.c
#define DT_APP_ATROUS_CHANNELS 5
#define DT_APP_ATROUS_BANDS 6

/** x and y: [DT_APP_ATROUS_CHANNELS][DT_APP_ATROUS_BANDS], as in the parameters
 *  of the module, that are at their defaults. longest: side of the photo, in
 *  pixels. */
void dt_app_skin_to_curves(const double v[DT_APP_SKIN_SETTINGS],
                           const double longest,
                           float *x,
                           float *y);

/** a smoothing of 0 comes back as 1: the module is off then.
 *  FALSE if they were changed in darktable to what no slider gives; v is then
 *  as near as it can be */
gboolean dt_app_skin_from_curves(const float *x,
                                 const float *y,
                                 const double longest,
                                 double v[DT_APP_SKIN_SETTINGS]);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
