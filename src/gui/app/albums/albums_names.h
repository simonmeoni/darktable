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

/* An album is a tag under "albums". "albums|Séries|Mer d’hiver" is the album
   "Mer d’hiver" of the folder "Séries"; without a folder it is shown under
   "Mes albums". Only text here. */

#define DT_APP_ALBUMS "albums|"
#define DT_APP_ALBUMS_ROOT "Mes albums"

/** "Séries", "Séries / 2026" for folders in one another; NULL for none.
 *  To free. */
char *dt_app_album_folder(const char *tag);

/** "Mer d’hiver", in tag */
const char *dt_app_album_title(const char *tag);

/** the tag for what was typed: "Nom" goes in the folder of beside (a tag, or
 *  NULL), "Dossier / Nom" in that one, "Mes albums / Nom" in none. NULL, and
 *  why in French, for what cannot be a name. To free. */
char *dt_app_album_tag(const char *text,
                       const char *beside,
                       const char **why);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
