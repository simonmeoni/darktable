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

#include "common/darktable.h"
#include <gtk/gtk.h>

G_BEGIN_DECLS

/* what "Exporter" and "Imprimer" share: the paper that is remembered, and keys */

#define DT_APP_EXPORT_PAPER_ICC "app/export/icc"
#define DT_APP_EXPORT_PAPER_GLOSSY "app/export/glossy"

/** asks for a profile and remembers it. FALSE if none was taken; problem says
 *  why, or is hidden. */
gboolean dt_app_export_paper_choose_icc(GtkWidget *problem);

/** the remembered one, "" if there is none any more. To free. */
char *dt_app_export_paper_icc(void);

/** Return in a field is a click on go, Escape closes the sheet at once: the
 *  shell would only leave the field */
void dt_app_export_entry_keys(GtkWidget *entry,
                              GtkWidget **go);

/** for Return to be a click on go, wherever nothing else reads the keyboard */
void dt_app_export_focus(GtkWidget *go);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
