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

/* Where versions are: each one is a duplicate of darktable, a second row of the
   same file in the library with its own settings and its own .xmp. That row has
   DT_IMAGE_REMOVE, that darktable's collections leave out: the photo stays one
   photo in the grid, in the albums and in their numbers, here and in darktable
   5.8.0. A line of metadata says of which photo it is, for the versions to be
   hidden again when the file is imported again.

   GUI thread. */

typedef struct dt_app_version_t
{
  dt_imgid_t imgid;
  char *name;
} dt_app_version_t;

/** the oldest first; free with g_list_free_full(l, dt_app_version_free) */
GList *dt_app_versions_of(const dt_imgid_t photo);

void dt_app_version_free(gpointer version);

/** quick: for the dot of the icon */
int dt_app_versions_count(const dt_imgid_t photo);

/** the settings of the photo as they are in the library. NO_IMGID on failure */
dt_imgid_t dt_app_version_save(const dt_imgid_t photo);

void dt_app_version_rename(const dt_imgid_t version,
                           const char *name);

/** the photo is not touched. The row goes at the next start of the app: until
 *  then it can be undone. */
void dt_app_version_delete(const dt_imgid_t version);

/** changed() is called after an undo or a redo of the above */
void dt_app_versions_store_register(void (*changed)(void));

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
