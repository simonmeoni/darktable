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

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* using a darktable module from a panel of the app. Only in the photo view:
   there is no module outside of it. */

/** its first instance, NULL outside the photo view or if it has no such one */
dt_iop_module_t *dt_app_module(const char *op);

/** an instance of it is on for this photo; good for dt_app_tool_t.used.
 *  Exact only for modules darktable does not turn on by itself. */
gboolean dt_app_module_enabled(const char *op);

/** how many shapes its instances have on this photo */
int dt_app_module_shapes(const char *op);

/** a place for the module's own controls, as advanced mode shows them */
GtkWidget *dt_app_module_slot_new(const char *op);

/** call from opened(): borrows the controls and gives the module the mouse on
 *  the photo */
void dt_app_module_slot_open(GtkWidget *slot);

/** call from closed(): gives them back */
void dt_app_module_slot_close(GtkWidget *slot);

/** gives a module the mouse on the photo without showing its controls; NULL
 *  takes it back */
void dt_app_module_focus(dt_iop_module_t *module);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
