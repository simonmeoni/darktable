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

#include "gui/app/app_commands.h"
#include "gui/app/app_shell.h"

// "Cmd_Z Cmd_Maj_Z": a space between two keys, "_" for a space inside one
static GtkWidget *_keys_new(const char *keys)
{
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  gchar **words = g_strsplit(keys, " ", -1);
  for(int i = 0; words[i]; i++)
  {
    GtkWidget *key = gtk_label_new(g_strdelimit(words[i], "_", ' '));
    dt_gui_add_class(key, "app-key");
    dt_gui_box_add(box, key);
  }
  g_strfreev(words);
  gtk_widget_set_valign(box, GTK_ALIGN_CENTER);
  return box;
}

static GtkWidget *_build(void)
{
  GtkWidget *grid = gtk_grid_new();
  gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
  gtk_grid_set_column_spacing(GTK_GRID(grid), 28);
  const char *const(*list)[2] = dt_app_command_list();
  for(int i = 0; list[i][0]; i++)
  {
    GtkWidget *name = gtk_label_new(list[i][0]);
    gtk_widget_set_hexpand(name, TRUE);
    gtk_widget_set_halign(name, GTK_ALIGN_START);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    dt_gui_add_class(row, "app-key-row");
    dt_gui_box_add(row, name, _keys_new(list[i][1]));
    gtk_grid_attach(GTK_GRID(grid), row, i % 2, i / 2, 1, 1);
  }
  return grid;
}

void dt_app_raccourcis_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "raccourcis",
    .tooltip = "Raccourcis",
    .icon = DT_APP_ICON_KEYBOARD,
    .place = DT_APP_LEFT_SHEET_END,
  };
  static const dt_app_sheet_t sheet =
  {
    .id = "raccourcis",
    .title = "Raccourcis",
    .wide = TRUE,
    .build = _build,
  };
  dt_app_register_tool(&tool);
  dt_app_register_sheet(&sheet);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
