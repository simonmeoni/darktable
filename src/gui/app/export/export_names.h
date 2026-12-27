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
#include <stdint.h>

G_BEGIN_DECLS

/* names, sizes and weights of what is exported. Only calculations here. */

#define DT_APP_EXPORT_TITLE_MAX 180 // bytes: a file name has 255, number and ending included

/** one folder name for each of the n names of albums, whose order must be that
 *  of their creation: a new album never takes the folder of an older one. "/"
 *  and ":" become "-", nothing hidden, and names that a disk of a Mac holds
 *  for the same ("Été" and "été", "a/b" and "a:b") get " (2)", " (3)"...
 *  Free with g_strfreev(). */
char **dt_app_export_folder_names(const char *const *names,
                                  const int n);

/** the name of an exported file without its ending. pattern: "{nom}_tirage",
 *  where {nom} is the name of the photo without its own ending. rank: from 1,
 *  its place among count photos, written before the name; 0 for none.
 *  To free. */
char *dt_app_export_file_name(const char *pattern,
                              const char *photo,
                              const int rank,
                              const int count);

typedef enum dt_app_export_format_t
{
  DT_APP_EXPORT_TIFF16 = 0,
  DT_APP_EXPORT_JPEG95,
  DT_APP_EXPORT_JPEG85,
  DT_APP_EXPORT_PNG,
} dt_app_export_format_t;

typedef enum dt_app_export_unit_t
{
  DT_APP_EXPORT_ORIGINAL = 0,
  DT_APP_EXPORT_PIXELS,      // the longest side; never enlarged
  DT_APP_EXPORT_CM,          // on paper, in either direction: enlarged if needed
} dt_app_export_unit_t;

typedef struct dt_app_export_size_t
{
  dt_app_export_unit_t unit;
  int pixels;
  double width, height;      // cm, white border included
  double border;             // cm
  int dpi;
} dt_app_export_size_t;

/** what is written in the field: "60 x 40 cm, 240 dpi", "60 × 40" (300 dpi),
 *  "3000 px". FALSE, and size as it was, if it cannot be. */
gboolean dt_app_export_size_parse(const char *text,
                                  dt_app_export_size_t *size);

/** the box the picture is to fit in, border not included. 0, 0: no limit. */
void dt_app_export_box(const dt_app_export_size_t *size,
                       const gboolean portrait,
                       int *width,
                       int *height);

/** pixels of the border on each side */
int dt_app_export_border(const dt_app_export_size_t *size);

/** what the file of a photo of width x height will weigh, about, in bytes */
uint64_t dt_app_export_weight(const dt_app_export_size_t *size,
                              const dt_app_export_format_t format,
                              const int width,
                              const int height);

/** "Exports / Mer" for that folder in pictures, and "Images / autre" for
 *  another one there. To free. */
char *dt_app_export_folder_text(const char *path,
                                const char *pictures);

/** ".tif" */
const char *dt_app_export_ending(const dt_app_export_format_t format);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
