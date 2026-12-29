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

#include <glib.h>

G_BEGIN_DECLS

/* what is written in the fields of the sheet, and what it means */

/** "Images / 2026 / 2026-12-26" for a folder in pictures, the path itself for
 *  another one. To free. */
char *dt_app_import_folder_text(const char *path,
                                const char *pictures);

/** the other way: a path, or NULL if the text cannot be one. What does not
 *  begin with "/" or "~" is in pictures. */
char *dt_app_import_folder_path(const char *text,
                                const char *pictures);

/** pictures/2026/2026-12-26 */
char *dt_app_import_folder_of_day(const char *pictures,
                                  const int year,
                                  const int month,
                                  const int day);

/** "26 déc.": the panel shows a dozen letters */
char *dt_app_import_album_of_day(const int month,
                                 const int day);

/** the name of an album as a tag can hold it; NULL when nothing is left */
char *dt_app_import_album_name(const char *text);

/** "Boucles / Été" for the preset "Boucles|Été"; NULL for one that is not
 *  the user's own */
char *dt_app_import_preset_text(const char *name);

G_END_DECLS

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
