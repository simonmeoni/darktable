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

#include "gui/app/app_shell.h"
#include "gui/app/prereglages/prereglages_store.h"

G_BEGIN_DECLS

/* the panel, the sheets and what they share. GUI thread. */

GtkWidget *dt_app_presets_panel_build(void);
void dt_app_presets_panel_opened(void);
void dt_app_presets_panel_closed(void);
void dt_app_presets_panel_photo_changed(const dt_imgid_t imgid);
void dt_app_presets_panel_history_changed(void);
gboolean dt_app_presets_panel_used(const dt_imgid_t imgid);
void dt_app_presets_panel_describe(GString *json);

/** there is one more preset, or one less */
void dt_app_presets_panel_refresh(void);

/** goes to the photo and puts the preset there */
void dt_app_presets_try(dt_app_preset_t *preset);

/** a line of a list: a name, and a note at its right end or NULL */
GtkWidget *dt_app_preset_row_new(const char *name,
                                 const char *note,
                                 dt_app_action_t action,
                                 gpointer data);

/** takes everything out of a box */
void dt_app_box_clear(GtkWidget *box);

/** the place where the last file or folder was chosen, or that of the pictures */
void dt_app_chooser_begin(GtkFileChooserNative *chooser);
void dt_app_chooser_end(GtkFileChooserNative *chooser);

/** a small title over a list */
GtkWidget *dt_app_list_title_new(const char *text);

/** the sheet "lr", that reads files, and "lr-bilan" */
void dt_app_presets_sheet_register(void);

/** what became of each setting. preset NULL: those of a photo, that can be
 *  neither tried nor deleted. back: the sheet to go back to. */
void dt_app_report_open(const char *title,
                        const dt_app_translation_t *t,
                        dt_app_preset_t *preset,
                        const char *back);

/** "3 repris, 2 approchés, 1 ignoré". To free. */
char *dt_app_report_summary(const dt_app_translation_t *t);

/** the sheet "reprise": the folders that Lightroom has exported */
void dt_app_resume_register(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
