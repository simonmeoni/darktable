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

#include "gui/app/reglages/reglages_modules.h"

G_BEGIN_DECLS

/* the settings of a photo that no view shows, as reglages_modules.h does it for
   the one that is open. The file is read, for the white balance its camera has
   seen: slow, for a job. */

/** settings to put on other photos */
typedef struct dt_app_copied_t
{
  dt_app_settings_t s;
  dt_app_camera_t camera;
  guint32 parts; // DT_APP_PART_BIT() of those to put, and DT_APP_NEGATIVE_BIT
  dt_app_negative_state_t negative;
  // the negative is not that of another photo: it was seen on this one
  gboolean turned;
  dt_app_negative_reason_t reason;
  dt_app_negative_seen_t seen;
} dt_app_copied_t;

/** as dt_app_photo_settings_read(), but elsewhere is only what our own modules
 *  hold and cannot be shown. The photo does not change. FALSE: the file cannot
 *  be read. */
gboolean dt_app_dev_read(const dt_imgid_t imgid,
                         dt_app_photo_settings_t *p,
                         guint32 *masked);

/** writes them in the library, and nowhere else. The other parts, the frame,
 *  the retouch and the masks of the photo are not touched. FALSE: the file
 *  cannot be read, nothing was done. positive: the negative copied went on a
 *  photo that does not look like one. */
gboolean dt_app_dev_write(const dt_imgid_t imgid,
                          const dt_app_copied_t *copied,
                          gboolean *positive);

/** what the scan is, for the negative of another photo to go on it. The photo
 *  does not change. FALSE: the file cannot be read. */
gboolean dt_app_dev_look(const dt_imgid_t imgid,
                         const dt_app_negative_state_t *from,
                         dt_app_negative_seen_t *seen);

/** for the tests: how long each photo waits between its reading and its writing */
void dt_app_dev_write_slowly(const int ms);

/** the parts of the open photo that work inside a mask, or are blended by
 *  darktable: they are not copied, neither with it nor without */
guint32 dt_app_masked_parts(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
