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

#include "gui/app/importer/importer_preset.h"

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* the presets, for the other tools of the app */

/** the names of the presets, in the order of the panel. To g_strfreev().
 *  Any thread. */
char **dt_app_preset_names(void);

/** as dt_app_preset_apply_with(), for the preset of that name; TRUE if there is
 *  one. In *done, may be NULL, whether the photo could be read. Not on the GUI
 *  thread. */
gboolean dt_app_preset_apply_named(dt_app_preset_run_t **run,
                                   const char *name,
                                   const dt_imgid_t imgid,
                                   gboolean *done);

/** a button "Préréglage…" that opens the list of the presets: the one chosen
 *  is put on the selected photos of the grid, in one undo step */
GtkWidget *dt_app_preset_button_new(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
