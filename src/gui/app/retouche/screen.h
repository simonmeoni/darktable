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

#include "gui/app/retouche/corrections.h"

G_BEGIN_DECLS

/* the photo on screen, in the coordinates of app_shell.h. Computed with the
   pipe that draws it, to the pixel. */

/** count pairs of x, y become u, v in place, or the other way. FALSE when
 *  nothing is computed yet. */
gboolean dt_app_screen_to_photo(float *points,
                                const size_t count);
gboolean dt_app_photo_to_screen(float *points,
                                const size_t count);

/** another photo takes a moment to load: first nothing is on screen, then a
 *  first look at it, where nothing can be placed yet */
typedef enum dt_app_screen_state_t
{
  DT_APP_SCREEN_EMPTY = 0,
  DT_APP_SCREEN_SHOWN,
  DT_APP_SCREEN_READY,
} dt_app_screen_state_t;

dt_app_screen_state_t dt_app_screen_state(void);

/** pixels of the view for one pixel of the original */
float dt_app_screen_scale(void);

/** pixels of the original: width, height */
gboolean dt_app_photo_size(int *width,
                           int *height);

/** to call once, when the modules of darktable are known and before any photo is
 *  loaded: keeps what the retouch module receives */
void dt_app_screen_init(void);

/** reads the colors in what is on screen, else in the preview of the whole
 *  photo. Once there are corrections, in what the retouch module receives: what
 *  is found does not depend on them, nor on the order they were made in. Free with dt_app_screen_sampler_free(); NULL when nothing is
 *  computed yet. */
dt_app_sampler_t *dt_app_screen_sampler_new(void);
void dt_app_screen_sampler_free(dt_app_sampler_t *sampler);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
