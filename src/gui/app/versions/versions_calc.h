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

#include "gui/app/reglages/reglages_calc.h"

G_BEGIN_DECLS

/* the settings of a photo on another one, and the names of the steps. Numbers
   in, numbers out: neither the photo nor the interface is known here. */

/** "Lumière": the section as the panel calls it */
const char *dt_app_copy_group_title(const dt_app_group_t group);

/** is that section not as the photo came? */
gboolean dt_app_copy_changed(const dt_app_group_t group,
                             const dt_app_settings_t *s,
                             const dt_app_camera_t *camera);

/** puts the parts given by their bits (1 << part) from one photo on another.
 *  What is at its start there goes to its start here: the light the other
 *  camera has seen, the optics a TIFF does not need. */
void dt_app_copy_onto(const dt_app_settings_t *from,
                      const dt_app_camera_t *from_camera,
                      const guint32 parts,
                      const dt_app_camera_t *to_camera,
                      dt_app_settings_t *to);

/** all that a step of the session may have changed */
typedef struct dt_app_moment_t
{
  dt_app_settings_t s;
  dt_app_camera_t camera;
  gboolean off[DT_APP_GROUPS];
  int spots;                       // corrections of the retouch
  int mask_count;
  guint64 masks, skin;             // of their modules and shapes
  guint64 frame, retouch, others;  // of the parameters of the other modules
  guint64 negative;                // of those of the conversion
} dt_app_moment_t;

/** what happened between two moments: "Exposition", "Cadre"... */
const char *dt_app_moment_label(const dt_app_moment_t *before,
                                const dt_app_moment_t *after);

/** the number that the name other has if darktable takes it for that of a
 *  duplicate of filename: 1 for scan_01.png, SCAN_001.PNG and scan_1.png.xmp of
 *  scan.png, -1 if it does not. picture: it is a photo, not a file beside one */
int dt_app_version_number(const char *filename,
                          const char *other,
                          gboolean *picture);

/** the name of the photo that a .xmp is of, if it is a version of ours: a photo
 *  may have the same .xmp. NULL if not */
char *dt_app_version_xmp_of(const char *xmp,
                            const gssize size);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
