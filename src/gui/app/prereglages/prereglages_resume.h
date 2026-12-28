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
#include "gui/app/importer/importer_preset.h"
#include "gui/app/prereglages/prereglages_translate.h"

G_BEGIN_DECLS

/* one photo that comes from Lightroom, with its settings. The original and the
   .xmp of Lightroom are only read. Not on the GUI thread. */

typedef enum dt_app_resume_status_t
{
  DT_APP_RESUME_DONE = 0,
  DT_APP_RESUME_PLAIN,   // it came, and Lightroom left no settings for it
  DT_APP_RESUME_KNOWN,   // it has settings of ours: they are kept, and its .xmp
  DT_APP_RESUME_NO_SETTINGS_READ, // it came, its settings are damaged
  DT_APP_RESUME_REFUSED,
  DT_APP_RESUME_APPLIED, // it came, Lightroom has put its settings in the pixels
  DT_APP_RESUME_NOT_LOOKED, // it came, what may be inside is not read for this kind
} dt_app_resume_status_t;

typedef struct dt_app_resumed_t
{
  char *name;
  dt_app_resume_status_t status;
  const char *why;           // if there is no t
  dt_app_translation_t *t;   // of the first one, for the report
  dt_imgid_t imgid;
  gboolean unwritten;        // its settings are in the library only
  gboolean rewritten;        // it had settings here and no .xmp up to date: it gets one
  GPtrArray *kept;           // our .xmp files that are to stay as they were
  char *print;               // of what these say, to see if somebody changes it
} dt_app_resumed_t;

/** adds a photo to the library where it is, in an album, with the settings
 *  that Lightroom left beside it or in it. run: see importer_preset.h. */
dt_app_resumed_t *dt_app_resume_photo(const char *path,
                                      const char *album,
                                      dt_app_preset_run_t **run);

/** darktable writes the .xmp files after the photos are added, by itself: waits
 *  for it, puts back the files that were to stay as they were, and finds the
 *  photos whose own could not be written. photos: dt_app_resumed_t. */
void dt_app_resume_settle(GPtrArray *photos);

void dt_app_resumed_free(gpointer resumed);

/** the album for a photo of a folder: "Voyages", or "Voyages|Islande" for the
 *  one inside it. To free. */
char *dt_app_resume_album(const char *top,
                          const char *photo);

/** darktable keeps what it knows of a.cr2 in a.cr2.xmp, that of Lightroom is
 *  a.xmp. NULL, or why it must not write there: that file is not one of its own,
 *  or it cannot be read. An empty one is as none. */
const char *dt_app_resume_obstacle(const char *path);

typedef struct dt_app_frame_t
{
  double left, top, right, bottom; // 0 to 1, of the photo once turned
  double angle;                    // degrees, for the module ashift
} dt_app_frame_t;

/** the crop of Lightroom for darktable's modules, as develop/lightroom.c does.
 *  width and height: of the file, before orientation. FALSE if there is none. */
gboolean dt_app_resume_frame(const dt_app_lr_file_t *file,
                             const double width,
                             const double height,
                             const dt_image_orientation_t orientation,
                             dt_app_frame_t *frame);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
