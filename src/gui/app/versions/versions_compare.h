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

/* the open photo beside one of its versions: the version at the left of a line
   that can be dragged, as "Avant / après" does with the original */

/** the same one again ends it */
void dt_app_versions_compare(const dt_imgid_t version,
                             const char *name);

/** the photo beside itself without the retouch. Again: ends it */
void dt_app_compare_without_retouch(void);

/** of the above */
gboolean dt_app_compares_without_retouch(void);

/** FALSE: it was not on */
gboolean dt_app_versions_compare_end(void);

/** the version shown, NO_IMGID when none is */
dt_imgid_t dt_app_versions_compared(void);

/** the version, or the photo without the retouch, is on screen, not only asked for */
gboolean dt_app_versions_compare_ready(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
