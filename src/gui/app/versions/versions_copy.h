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

#include "gui/app/app_widgets.h"

G_BEGIN_DECLS

/* "Copier les réglages" and "Coller les réglages": from the open photo or the
   first one chosen in the grid, to the open one or to all those chosen. */

/** the sheet that asks which settings */
void dt_app_copy(void);

void dt_app_paste(void);

/** something was copied */
gboolean dt_app_can_paste(void);

/** handlers for buttons */
void dt_app_copy_clicked(gpointer data);
void dt_app_paste_clicked(gpointer data);

void dt_app_copy_register(void);
void dt_app_copy_describe(GString *json);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
