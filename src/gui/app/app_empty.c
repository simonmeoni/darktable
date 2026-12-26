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

#include "gui/app/app_internal.h"
#include "common/collection.h"
#include "common/database.h"
#include "common/debug.h"
#include "gui/gtk.h"

/* what the grid says when it has nothing to show */

static GtkWidget *_box, *_text, *_import;

static void _import_clicked(gpointer data)
{
  dt_app_tool_open("importer");
}

static gboolean _library_is_empty(void)
{
  gboolean empty = TRUE;
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT id FROM main.images LIMIT 1", -1, &stmt, NULL);
  if(sqlite3_step(stmt) == SQLITE_ROW) empty = FALSE;
  sqlite3_finalize(stmt);
  return empty;
}

void dt_app_empty_update(void)
{
  const gboolean empty = dt_app_shell_active() && dt_app_view() == DT_APP_GRID
                         && dt_collection_get_count(darktable.collection) == 0;
  gtk_widget_set_visible(_box, empty);
  if(!empty) return;
  const gboolean nothing = _library_is_empty();
  gtk_label_set_text(GTK_LABEL(_text), nothing
                     ? "Aucune photo. Importe un dossier pour commencer."
                     : "Aucune photo ne correspond.");
  gtk_widget_set_visible(_import, nothing);
}

GtkWidget *dt_app_empty_new(void)
{
  _text = dt_app_text_new("", DT_APP_TEXT_NORMAL);
  gtk_label_set_xalign(GTK_LABEL(_text), 0.5);
  // one line: the box is only as wide as its content
  gtk_label_set_line_wrap(GTK_LABEL(_text), FALSE);
  _import = dt_app_primary_button_new("Importer…", _import_clicked, NULL);
  gtk_widget_set_name(_import, "app-empty-import");
  gtk_widget_set_halign(_import, GTK_ALIGN_CENTER);
  _box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
  dt_gui_box_add(_box, _text, _import);
  gtk_widget_set_name(_box, "app-empty");
  gtk_widget_set_halign(_box, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(_box, GTK_ALIGN_CENTER);
  gtk_widget_show_all(_box);
  gtk_widget_set_no_show_all(_box, TRUE);
  gtk_widget_hide(_box);
  return _box;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
