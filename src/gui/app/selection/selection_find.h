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

#include "common/image.h"

G_BEGIN_DECLS

/* "Original introuvable": the file of a photo was moved or its disk is not
   there. The photo keeps its place in the library, its settings, its notes and
   its albums: only the path changes. No file is moved nor written. */

typedef struct dt_app_move_t
{
  dt_imgid_t imgid;
  char *from, *to;
} dt_app_move_t;

void dt_app_move_free(gpointer move);

/** its path if its file is not there, NULL if it is. To free. May last: not
 *  for the GUI thread. */
char *dt_app_missing_path(const dt_imgid_t imgid);

/** could the file be that photo? The type is the same, and so is the date in
 *  it. Without a date in the file, only the name can tell. Dates are "" or
 *  "YYYY:MM:DD HH:MM:SS". */
gboolean dt_app_same_photo(const char *old_name,
                           const char *old_date,
                           const char *new_name,
                           const char *new_date);

/** a folder was moved from "/a/b/2026/mer" to "/c/2026/mer": the part that
 *  changed is "/a/b", now "/c" */
void dt_app_moved_roots(const char *from,
                        const char *to,
                        char **old_root,
                        char **new_root);

/** what to change now that the photo was found at path: itself, its versions,
 *  and all the other missing ones that were moved the same way. NULL, and why
 *  in French, when path is not that photo. May last: not for the GUI thread. */
GList *dt_app_find_moves(const dt_imgid_t imgid,
                         const char *path,
                         const char **why);

/** changes the paths, as one step to undo. Takes the list. GUI thread. */
void dt_app_apply_moves(GList *moves);

G_END_DECLS

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
