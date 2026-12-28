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

/* "Toujours garder": the marks of this photo that are never to be proposed
   again, a beauty spot or a scar. Each one is a circle in the shapes of the
   photo that no module uses: it follows the photo in its file, the 5.8.0 reads
   it and it changes no pixel. GUI thread, photo view. Lengths and places are as
   in app_shell.h. */

typedef struct dt_app_kept_t
{
  float u, v, radius;
} dt_app_kept_t;

/** dt_app_kept_t; free with g_array_free() */
GArray *dt_app_kept_list(void);

/** one undo step */
gboolean dt_app_keep(const float u,
                     const float v,
                     const float radius);

/** the one that is there. FALSE: none */
gboolean dt_app_keep_no_more(const float u,
                             const float v);

/** for any search of defects: a spot on one of them is not to be proposed */
gboolean dt_app_is_kept(const GArray *kept,
                        const float u,
                        const float v,
                        const float radius);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
