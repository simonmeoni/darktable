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

/* The files of a version. darktable names them after its number: the .xmp of the
   version 1 of scan.png is scan_01.png.xmp, that is also the .xmp of a photo
   scan_01.png. Nothing here writes, moves or removes a file that is, or could
   be, the one of another photo. */

/** a number for a new version of a photo that no file beside it and no photo of
 *  the library has */
int dt_app_version_number_for(const dt_imgid_t photo);

/** is there a photo with the name of its number, in the library or on the disk?
 *  It may have come after the version. */
gboolean dt_app_version_is_crowded(const dt_imgid_t version);

/** another number, and other files */
void dt_app_version_renumber(const dt_imgid_t version);

/** its .xmp from the library; under another number if that file is not ours */
void dt_app_version_write_xmp(const dt_imgid_t version);

/** its .xmp, or DT_DTDATA_EXT: only if it is ours */
void dt_app_version_remove_file(const dt_imgid_t version,
                                const char *extension);

/** gives a row another number, in the library alone */
void dt_app_version_set_number(const dt_imgid_t imgid,
                               const int number);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
