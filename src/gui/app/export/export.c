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
#include "gui/app/export/export.h"

const char *dt_app_export_preset_name(const dt_app_export_preset_t preset)
{
  static const char *const names[] = { "Tirage", "Web", "Archive" };
  return names[preset];
}

char *dt_app_export_preset_note(const dt_app_export_preset_t preset)
{
  static const char *const notes[] = { "TIFF 16 bits, 30 × 20 cm", "JPEG, 2048 px",
                                       "TIFF, taille d’origine" };
  return g_strdup(notes[preset]);
}

void dt_app_export_album(const guint album,
                         const dt_app_export_preset_t preset)
{
  dt_app_sheet_open("exporter", NULL);
}

void dt_app_export_open_album(const guint album)
{
  dt_app_sheet_open("exporter", NULL);
}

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
