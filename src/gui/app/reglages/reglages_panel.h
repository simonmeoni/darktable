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
   negatif_panel.c is the first section, reglages_curve.c draws the curves, reglages_picker.c is the white balance
   picker, reglages_auto.c the button "Auto". */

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

/** the same under a hand that moves: what the photo cannot follow is written a
 *  little later, with the next moves */
void dt_app_reglages_move(const guint32 parts);

/** for lot 10: a button at the right of "Auto" and "N&B" */
void dt_app_reglages_add_action(GtkWidget *button);

/** Lumière and the vibrance from what is on the photo */
void dt_app_reglages_auto(gpointer data);
/** it waits for the photo without them; its undo step must stay open */
gboolean dt_app_reglages_auto_waits(void);

/** the section "Négatif" */
GtkWidget *dt_app_negative_new(void);
/** the photo changed: it folds or unfolds */
void dt_app_negative_photo_changed(void);
/** the section follows the settings shown */
void dt_app_negative_show(void);
void dt_app_negative_pick_end(void);
void dt_app_negative_describe(GString *json);
void dt_app_negative_connect_probe(void);

/** the drawing of the curves, with the choice of the channel above */
GtkWidget *dt_app_curve_new(void);
void dt_app_curve_redraw(void);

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
