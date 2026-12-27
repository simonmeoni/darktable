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

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* the slider of the app: label at the left, value at the right, a 3 px rail
   under them filled from the default value, a round handle with a white ring.

     GtkWidget *s = dt_app_slider_new("Exposition", -4, 4, 0.05, 0, 2, TRUE, NULL);
     g_signal_connect(s, "value-changed", G_CALLBACK(_exposure_changed), self);
     g_signal_connect(s, "value-committed", G_CALLBACK(_exposure_done), self);

   both handlers are void (*)(GtkWidget *slider, gpointer data).

   "value-changed" comes at each move of a person's gesture: show the result,
   never compute it there (a slider must answer in less than 100 ms).
   "value-committed" comes once at its end, when the value is not the one the
   gesture started from: this is where one undo step is recorded.
   dt_app_slider_set() raises neither, so a panel can follow the photo.

   mouse: drag, or click on the rail. double click anywhere: default value.
   keyboard: arrows on the rail (Shift: 10 steps), Home for the default value;
   the value itself is a field, Enter keeps it, Escape forgets it. */

#define DT_TYPE_APP_SLIDER (dt_app_slider_get_type())
G_DECLARE_FINAL_TYPE(DtAppSlider, dt_app_slider, DT, APP_SLIDER, GtkBox)

/** label may be NULL: the rail alone, as the thumbnail size of the grid.
 *  signed_value puts a + before positive values. unit may be NULL. */
GtkWidget *dt_app_slider_new(const char *label,
                             const double min,
                             const double max,
                             const double step,
                             const double default_value,
                             const int digits,
                             const gboolean signed_value,
                             const char *unit);

double dt_app_slider_get(GtkWidget *slider);

void dt_app_slider_set(GtkWidget *slider,
                       const double value);

/** the default value may depend on the photo, as the camera's temperature */
void dt_app_slider_set_default(GtkWidget *slider,
                               const double default_value);

/** a color rail, only for temperature, tint and colors: n colors evenly
 *  spaced from min to max. NULL goes back to the plain rail. */
void dt_app_slider_set_gradient(GtkWidget *slider,
                                const GdkRGBA *colors,
                                const int n);

/** a small text beside the value, as "Réglé dans darktable". NULL removes it */
void dt_app_slider_set_note(GtkWidget *slider,
                            const char *note);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
