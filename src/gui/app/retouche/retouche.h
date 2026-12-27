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

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* the panel, for what other parts of the tool add to it */

/** a section at the end of the panel (dust, skin): to call while the app
 *  starts, from what dt_app_retouche_register() calls. build() is called once,
 *  with the panel. */
void dt_app_retouche_add_section(GtkWidget *(*build)(void));

/** the correction shown as chosen; NO_MASKID: none */
void dt_app_retouche_select(const dt_mask_id_t id);
dt_mask_id_t dt_app_retouche_selected(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
