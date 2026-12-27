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

#include "gui/app/prereglages/prereglages_store.h"

#include <cairo.h>

G_BEGIN_DECLS

/* the preset of the photo on screen: put there, stronger or weaker, taken away,
   or only shown under the pointer. GUI thread, photo view. */

/** the preset this photo has, NULL if none; its intensity in *amount. It is
 *  known as long as the app runs, the settings stay in the photo. */
const dt_app_preset_t *dt_app_photo_preset(double *amount);

/** puts it at 100 %, in place of the one there is. One undo step. */
gboolean dt_app_photo_preset_apply(dt_app_preset_t *preset);

/** the settings it changed are again those of before. One undo step. */
void dt_app_photo_preset_remove(void);

/** 0 to 200, under a hand that moves: the photo follows as fast as it can,
 *  and everything until dt_app_photo_preset_end() is one undo step */
void dt_app_photo_preset_move(const double amount);
void dt_app_photo_preset_end(void);

/** to call with the handlers of the tool of the same names */
void dt_app_photo_preset_photo_changed(void);
void dt_app_photo_preset_leave(void);

void dt_app_photo_preset_init(void);

/* ---- under the pointer ---- */

/** shows the photo with that preset, once it is computed. Nothing is written:
 *  neither the history, nor the library, nor a file. NULL: the photo as it is. */
void dt_app_photo_preset_preview(dt_app_preset_t *preset);

void dt_app_photo_preset_draw(cairo_t *cr,
                              const int width,
                              const int height);

/** what is drawn was chosen: it goes when the photo itself is ready */
gboolean dt_app_photo_preset_is_kept(void);

/** for the tests: the name of what is drawn over the photo, or NULL, and how
 *  long the last one took */
const char *dt_app_photo_preset_drawn(double *ms);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
