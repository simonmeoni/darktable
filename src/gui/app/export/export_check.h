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

#include "gui/app/export/export_names.h"

G_BEGIN_DECLS

/* reads an exported file again, to its last byte, and compares it with what
   was to be written. And writes the title and the author in one that holds
   nothing else about the photo. */

/** SHA-256 of the pixels of a buffer of darktable, four values each, bpp bits
 *  each value. To free. */
char *dt_app_export_checksum(const void *pixels,
                             const int width,
                             const int height,
                             const int bpp);

/** is it a whole file of that size? With a checksum, are its pixels the same?
 *  (a JPEG never keeps them: only its size and its end are looked at.) FALSE,
 *  and why in English in detail, to free. */
gboolean dt_app_export_check(const char *path,
                             const dt_app_export_format_t format,
                             const int width,
                             const int height,
                             const char *checksum,
                             char **detail);

/** FALSE only when it is sure that a file written by darktable without the
 *  place does not say it all the same: darktable goes on when it could not
 *  write the metadata again, and the place is then still there */
gboolean dt_app_export_may_say_place(const char *path);

/** title and author may be NULL. FALSE if the file could not be written. */
gboolean dt_app_export_sign(const char *path,
                            const dt_app_export_format_t format,
                            const char *title,
                            const char *author);

/** darktable writes the path of the file in a TIFF, the home of the person
 *  included: takes it out. FALSE: it could not. */
gboolean dt_app_export_hide_path(const char *path);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
