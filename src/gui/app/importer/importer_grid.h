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

#include "gui/app/importer/importer_scan.h"

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* the thumbnails to tick. One drawing for all of them: a card may hold
   thousands. The pictures are read when they are first seen. There is one such
   grid, in the import sheet. */

/** changed(): a photo was ticked or not */
GtkWidget *dt_app_import_grid_new(void (*changed)(void));

/** takes scan, NULL for an empty grid. Every photo is ticked but the known
 *  ones, that can be one by one. */
void dt_app_import_grid_set(dt_app_scan_t *scan);

const dt_app_scan_t *dt_app_import_grid_scan(void);

int dt_app_import_grid_chosen(void);

/** photos that are not known */
int dt_app_import_grid_new_ones(void);

gboolean dt_app_import_grid_is_chosen(const int index);

/** all those that are not known, and no other */
gboolean dt_app_import_grid_all_new_chosen(void);

/** a known photo is left as it is, unless none is to be chosen */
void dt_app_import_grid_choose_all(const gboolean chosen);

/** paths of the ticked photos. To free with g_free(). */
GList *dt_app_import_grid_paths(void);

/** for the tests: name, state and place in the drawing of each photo */
void dt_app_import_grid_describe(GString *json);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
