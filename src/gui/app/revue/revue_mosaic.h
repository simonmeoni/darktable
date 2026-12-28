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

/* thousands of small pictures side by side, in groups, for a sheet: only those
   in sight are drawn, so all of them open as fast as ten. */

typedef struct dt_app_mosaic_kind_t
{
  const char *name; // of the widget
  int width, height;
  /** the title above index, if a group begins there; else NULL */
  const char *(*group)(const int index);
  /** in 0, 0 to width, height */
  void (*draw)(cairo_t *cr,
               GtkWidget *area,
               const int index);
  void (*clicked)(const int index);
  /** Shift and a click: from the last one clicked */
  void (*range)(const int from,
                const int to);
} dt_app_mosaic_kind_t;

typedef struct dt_app_mosaic_t
{
  const dt_app_mosaic_kind_t *kind;
  GtkWidget *area;
  GtkAdjustment *place;
  int count, last;
  int *top; // of each one, from the top of all of them
  int *left;
  int columns, measured;
  gint64 longest; // of one drawing, in microseconds
} dt_app_mosaic_t;

/** with its scrollbar. tiles is kept as long as the widget */
GtkWidget *dt_app_mosaic_new(dt_app_mosaic_t *tiles,
                            const dt_app_mosaic_kind_t *kind);

/** others, from the top */
void dt_app_mosaic_set(dt_app_mosaic_t *tiles,
                      const int count);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
