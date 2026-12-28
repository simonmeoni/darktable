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

#include "common/colorspaces.h"
#include "gui/app/export/export_names.h"
#include "gui/app/export/export_pixels.h"

G_BEGIN_DECLS

/* exports photos in the background, one order after the other. The pictures
   are those of darktable's own export and of its own TIFF, JPEG and PNG
   writers; what is ours is around them: a photo that fails does not stop the
   others, and a file is counted only once it was read again whole and got a
   name that was free. */

typedef enum dt_app_export_metadata_t
{
  DT_APP_EXPORT_METADATA_TITLE = 0, // title and author, nothing else
  DT_APP_EXPORT_METADATA_NO_PLACE,  // all but what says where it was taken
  DT_APP_EXPORT_METADATA_NONE,
  DT_APP_EXPORT_METADATA_ALL,
} dt_app_export_metadata_t;

typedef struct dt_app_export_settings_t
{
  dt_app_export_format_t format;
  dt_app_export_size_t size;
  dt_colorspaces_color_profile_type_t profile;
  char *icc;            // name in <config>/color/out, for DT_COLORSPACE_FILE
  dt_app_export_sharpen_t sharpen;
  dt_app_export_metadata_t metadata;
  gboolean xmp;         // the settings of the photo beside it
  char *pattern;        // "{nom}_tirage"
  gboolean number;      // in the order of the list
} dt_app_export_settings_t;

/** starts at once, or after those already asked. photos: ids, copied, as they
 *  are at that moment. what: "Mer d’hiver", or NULL for chosen photos. GUI
 *  thread. */
void dt_app_export_start(const GList *photos,
                         const char *what,
                         const char *folder,
                         const dt_app_export_settings_t *settings);

/** why its original cannot be read, in French; NULL if it can. From any thread. */
const char *dt_app_export_original_problem(const dt_imgid_t imgid,
                                           char **detail);

/** of the finished photo, from its settings in the library. The size that
 *  darktable remembers (dt_image_get_final_size()) is that of the whole photo
 *  while a crop tool is open, and stays so. May have to read the photo: not for
 *  the GUI thread. 0 x 0 when it cannot be known. */
void dt_app_export_photo_size(const dt_imgid_t imgid,
                              int *width,
                              int *height);

/** or printing, those that wait too. GUI thread. */
gboolean dt_app_export_is_running(void);

/** before the app quits: FALSE while photos are exported, printed or imported, or
 *  closed ones are changed (dt_app_paste_unfinished()), and says it with a button
 *  to quit all the same. GUI thread. */
gboolean dt_app_export_may_quit(void);

/** one of them ended: the question says what is left, or goes away once all is
 *  done. GUI thread. */
void dt_app_export_question_ends(void);

/** its strings are its own */
void dt_app_export_settings_copy(dt_app_export_settings_t *to,
                                 const dt_app_export_settings_t *from);
void dt_app_export_settings_clear(dt_app_export_settings_t *settings);

/** for the tests */
void dt_app_export_describe(GString *json);

/** erases what a run that was killed left hidden, in the background */
void dt_app_export_clean_later(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
