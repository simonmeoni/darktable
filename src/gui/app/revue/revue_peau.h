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

/* the search of the spots of the skin, as dt_app_peau_set_search() of
   gui/app/peau/peau.h takes it: the types are the same as there. */

typedef struct dt_app_revue_spot_t
{
  float u, v, radius; // as in app_shell.h
  gboolean sure;      // FALSE: maybe a scar or a beauty spot
} dt_app_revue_spot_t;

typedef void (*dt_app_revue_spots_t)(const dt_app_revue_spot_t *spots,
                                     const int count,
                                     const char *message);

/** searches the photo shown in a thread, with its progress and "Arrêter".
 *  done() is called once, in the GUI thread, even if another photo is there by
 *  then. FALSE: no photo, or the last search is not over. */
gboolean dt_app_revue_search_skin(dt_app_revue_spots_t done);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
