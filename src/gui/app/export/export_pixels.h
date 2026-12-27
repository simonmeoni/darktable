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

/* what is done to the pixels of darktable just before they are written: four
   values each, of 8 or 16 bits */

typedef enum dt_app_export_sharpen_t
{
  DT_APP_EXPORT_SHARPEN_NONE = 0,
  DT_APP_EXPORT_SHARPEN_SCREEN,
  DT_APP_EXPORT_SHARPEN_MATTE,
  DT_APP_EXPORT_SHARPEN_GLOSSY,
} dt_app_export_sharpen_t;

/** an unsharp mask of the luminance, at the size of the file, in place. FALSE
 *  when there is no memory for it. */
gboolean dt_app_export_sharpen(void *pixels,
                               const int width,
                               const int height,
                               const int bpp,
                               const dt_app_export_sharpen_t kind);

/** a copy with border white pixels on each side; dt_free_align() */
void *dt_app_export_add_border(const void *pixels,
                               const int width,
                               const int height,
                               const int bpp,
                               const int border);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
