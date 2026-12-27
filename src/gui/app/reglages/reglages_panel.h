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

#include "gui/app/reglages/reglages_modules.h"

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* the panel "Réglages", in pieces: reglages_panel.c keeps the values shown,
   reglages_picker.c is the white balance picker. */

GtkWidget *dt_app_reglages_build(void);
void dt_app_reglages_photo_changed(const dt_imgid_t imgid);
void dt_app_reglages_history_changed(void);
void dt_app_reglages_describe(GString *json);
void dt_app_reglages_connect_probe(void);

/** the settings shown, NULL without a photo. After a change of them, call
 *  dt_app_reglages_write() with the parts it touches; the writes up to
 *  dt_app_reglages_end() are one undo step. */
dt_app_photo_settings_t *dt_app_reglages_state(void);
void dt_app_reglages_write(const guint32 parts);
void dt_app_reglages_end(void);

/** waits for a click on something gray, or stops waiting */
void dt_app_reglages_pick(const gboolean on);
/** the button of the picker follows */
void dt_app_reglages_picking(const gboolean picking);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
