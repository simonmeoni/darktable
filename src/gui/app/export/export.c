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

static void _opened(gpointer data)
{
  GList *photos = dt_app_photos();
  const int n = g_list_length(photos);
  g_list_free(photos);
  gchar *title = n > 1 ? g_strdup_printf("Exporter %d photos", n) : g_strdup("Exporter la photo");
  dt_app_sheet_set_title("exporter", title);
  g_free(title);
}

void dt_app_export_register(void)
{
  static const dt_app_sheet_t sheet =
  {
    .id = "exporter",
    .title = "Exporter",
    .build = dt_app_soon_new,
    .opened = _opened,
  };
  dt_app_register_sheet(&sheet);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
