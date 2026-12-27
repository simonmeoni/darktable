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

#include "gui/app/app_shell.h"

static GtkWidget *_title = NULL, *_export_button = NULL;

static void _export(gpointer data)
{
  dt_app_sheet_open("exporter", NULL);
}

static GtkWidget *_build(void)
{
  GtkWidget *pad = dt_app_pad_new();
  _title = dt_app_text_new("", DT_APP_TEXT_TITLE);
  gtk_widget_set_name(_title, "app-selection-title");
  _export_button = dt_app_button_new("Exporter…", _export, NULL);
  gtk_widget_set_name(_export_button, "app-selection-export");
  dt_gui_box_add(pad, _title,
                 dt_app_text_new("Cmd + clic pour en ajouter, Maj + clic pour une plage.",
                                 DT_APP_TEXT_MUTED),
                 dt_app_row_new(_export_button, NULL));
  return pad;
}

static void _photo_changed(const dt_imgid_t imgid)
{
  GList *photos = dt_app_photos();
  const int n = g_list_length(photos);
  g_list_free(photos);
  gchar *text = n == 0 ? g_strdup("Aucune photo choisie")
    : n == 1 ? g_strdup("1 photo choisie") : g_strdup_printf("%d photos choisies", n);
  gtk_label_set_text(GTK_LABEL(_title), text);
  g_free(text);
  gtk_widget_set_sensitive(_export_button, n > 0);
}

static void _describe(GString *json)
{
  g_string_append_printf(json, "\"can_export\":%s",
                         _export_button && gtk_widget_is_sensitive(_export_button)
                         ? "true" : "false");
}

void dt_app_selection_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "selection",
    .place = DT_APP_GRID_PANEL,
    .build = _build,
    .photo_changed = _photo_changed,
    .describe = _describe,
  };
  dt_app_register_tool(&tool);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
