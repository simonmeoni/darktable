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

#include "gui/app/importer/importer_job.h"

G_BEGIN_DECLS

/* photos taken with the camera plugged in: each one is received in the folder
   of the order, then gets its album, its preset and its second copy. For the
   GUI thread. */

/** models of the cameras that can do it, char *. Empty without gphoto2. */
GList *dt_app_tether_cameras(void);

/** takes the order; its paths and source are not used. changed() is called on
 *  the GUI thread for each photo, and at the end. FALSE if the camera refuses. */
gboolean dt_app_tether_start(const char *model,
                             dt_app_import_order_t *order,
                             void (*changed)(void));

void dt_app_tether_stop(void);

gboolean dt_app_tether_running(void);

/** in the library since the start */
int dt_app_tether_received(void);

/** in the folder, but without the second copy that was asked for */
int dt_app_tether_single(void);

G_END_DECLS

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
