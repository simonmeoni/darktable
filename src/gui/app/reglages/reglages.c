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

static void _open_darktable(gpointer data)
{
  dt_app_set_advanced(TRUE);
}

static GtkWidget *_build(void)
{
  GtkWidget *pad = dt_app_soon_new();
  GtkWidget *button = dt_app_button_new("Ouvrir les modules darktable", _open_darktable, NULL);
  gtk_widget_set_name(button, "app-enter-advanced");
  dt_gui_box_add(pad, dt_app_row_new(button, NULL));
  return pad;
}

void dt_app_reglages_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "reglages",
    .title = "Réglages",
    .tooltip = "Réglages (E)",
    .icon = DT_APP_ICON_ADJUST,
    .place = DT_APP_RIGHT,
    .build = _build,
  };
  dt_app_register_tool(&tool);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
