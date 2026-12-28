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

G_BEGIN_DECLS

/* the export sheet and the presets, for the other tools */

typedef enum dt_app_export_preset_t
{
  DT_APP_EXPORT_PRINT = 0, // Tirage
  DT_APP_EXPORT_WEB,
  DT_APP_EXPORT_ARCHIVE,
  DT_APP_EXPORT_PRESETS,
} dt_app_export_preset_t;

/** "Tirage" */
const char *dt_app_export_preset_name(const dt_app_export_preset_t preset);

/** "TIFF 16 bits, 30 × 20 cm": what dt_app_export_album() will do. To free. */
char *dt_app_export_preset_note(const dt_app_export_preset_t preset);

/** the whole album at once, with the settings of the preset */
void dt_app_export_album(const guint album,
                         const dt_app_export_preset_t preset);

/** the sheet about the whole album. For the chosen photos:
 *  dt_app_sheet_open("exporter", NULL). */
void dt_app_export_open_album(const guint album);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
