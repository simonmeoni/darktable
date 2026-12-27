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

/* the ICC profiles of papers and labs */

/** copies a file where darktable keeps its output profiles, and makes it known
 *  to it at once. Returns its name there, to free; NULL, and why in French, if
 *  it cannot be used. GUI thread. */
char *dt_app_export_icc_add(const char *path,
                            const char **why);

/** what it says of itself: "Hahnemühle Photo Rag 308". NULL if it is not there
 *  any more. */
const char *dt_app_export_icc_text(const char *name);

/** its file, NULL as well */
const char *dt_app_export_icc_path(const char *name);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
