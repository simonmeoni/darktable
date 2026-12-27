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

/* the section "Peau" of the retouch panel: the spots to correct, chosen by hand
   or proposed by a search, and the smoothing of the skin */

void dt_app_peau_register(void);

/* ---- for the search of the spots, that is made elsewhere ---- */

typedef struct dt_app_spot_t
{
  float u, v, radius; // as in app_shell.h
  gboolean sure;      // FALSE: maybe a scar or a beauty spot. It is proposed,
                      // but not checked
} dt_app_spot_t;

/** what a search calls when it is done, once, in the GUI thread. message: what
 *  went wrong, in French, or NULL */
typedef void (*dt_app_spots_found_t)(const dt_app_spot_t *spots,
                                     const int count,
                                     const char *message);

/** begins to search the photo shown, away from the GUI thread, and shows its
 *  progress itself. FALSE: it could not begin, done is not called. */
typedef gboolean (*dt_app_spots_search_t)(dt_app_spots_found_t done);

/** plugs it in: "Chercher les boutons" is only there with one. What is outside
 *  of the photo, or on a mark that is always kept, is left out here. */
void dt_app_peau_set_search(dt_app_spots_search_t search);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
