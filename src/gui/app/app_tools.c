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
#include "gui/gtk.h"

// one per directory
void dt_app_importer_register(void);
void dt_app_albums_register(void);
void dt_app_filtres_register(void);
void dt_app_raccourcis_register(void);
void dt_app_reglages_register(void);
void dt_app_prereglages_register(void);
void dt_app_versions_register(void);
void dt_app_recadrer_register(void);
void dt_app_retouche_register(void);
void dt_app_revue_register(void);
void dt_app_masques_register(void);
void dt_app_infos_register(void);
void dt_app_selection_register(void);
void dt_app_export_register(void);
void dt_app_essai_register(void);

void dt_app_register_all(void)
{
  // the order of the icons, from top to bottom
  dt_app_importer_register();
  dt_app_albums_register();
  dt_app_filtres_register();
  dt_app_raccourcis_register();

  dt_app_reglages_register();
  dt_app_prereglages_register();
  dt_app_versions_register();
  dt_app_recadrer_register();
  dt_app_retouche_register();
  dt_app_revue_register();
  dt_app_masques_register();
  dt_app_infos_register();
  dt_app_essai_register();

  dt_app_selection_register();
  dt_app_export_register();
}

GtkWidget *dt_app_soon_new(void)
{
  GtkWidget *pad = dt_app_pad_new();
  dt_gui_box_add(pad, dt_app_text_new("À venir.", DT_APP_TEXT_MUTED));
  return pad;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
