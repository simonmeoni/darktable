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

/* what the app says of an HDR merge. For the job of control/jobs/control_jobs.c,
   that says it in darktable's words in the advanced mode; from any thread. */

/** returns the number to give to the two others */
guint dt_app_hdr_begin(void);

/** 0 to 1 */
void dt_app_hdr_progress(const guint id,
                         const double fraction);

/** name: of the new file. NULL: there is none, why says it, or NULL when it was
 *  cancelled */
void dt_app_hdr_end(const guint id,
                    const char *name,
                    const char *why);

G_END_DECLS

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
