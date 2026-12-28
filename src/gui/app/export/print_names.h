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

/* the papers of CUPS, in words of ours. Only calculations here. */

/** "A4 (21 × 29,7 cm)", "A4 sans bordure (21 × 29,7 cm)", "10,2 × 15,2 cm" for
 *  one whose name says nothing in French. name: that of a PPD ("A4",
 *  "Letter.Borderless") or of a media ("iso_a4_210x297mm"); width and height in
 *  mm. To free. */
char *dt_app_print_paper_text(const char *name,
                              const double width,
                              const double height);

/** does the driver call this paper borderless? */
gboolean dt_app_print_is_borderless(const char *name);

/** "29,7": at most one decimal, none when it is a zero. To free. */
char *dt_app_print_cm_text(const double mm);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
