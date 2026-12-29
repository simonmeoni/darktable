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

/* how the app writes and reads the numbers of its sliders: "+ 0,25",
   "5500 K". The sign is a real minus (U+2212) and is followed by a space. */

#define DT_APP_FORMAT_MAX 64

/** writes value into out with that many decimals.
 *  signed_value: a sign before every value but 0.
 *  unit: put after the value, a space between them, NULL for none. */
void dt_app_format_value(char *out,
                         const size_t size,
                         const double value,
                         const int digits,
                         const gboolean signed_value,
                         const char *unit);

/** "f/8", "f/2,8" */
void dt_app_format_aperture(char *out,
                            const size_t size,
                            const double aperture);

/** reads what a person types: comma or dot, any minus, spaces anywhere, a unit
 *  at the end. FALSE, with value untouched, when it is not one number. */
gboolean dt_app_parse_value(const char *text,
                            double *value);

/** the nearest multiple of step counted from 0, kept inside the limits.
 *  step 0 only applies the limits. */
double dt_app_snap_value(const double value,
                         const double min,
                         const double max,
                         const double step);

/** as strcmp(), but a number in a name counts for what it is: photo_2 comes
 *  before photo_10. The lengths are in bytes, there may be no zero at the end. */
int dt_app_compare_names(const char *a,
                         const int length_a,
                         const char *b,
                         const int length_b);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
