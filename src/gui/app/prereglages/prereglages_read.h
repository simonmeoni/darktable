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

/* reads the files of Lightroom: presets (.xmp, .lrtemplate) and the settings of
   a photo (.xmp beside it, or the packet inside). Nothing of a file is ever run,
   nothing outside of it is opened, and nothing is written. No interface here,
   any thread. */

/** one setting, as it is in the file */
typedef struct dt_app_lr_entry_t
{
  char *name;  // "Contrast2012"
  char *value; // "+12", "True"; for a list or a structure, what it holds in short
  gboolean structure;
} dt_app_lr_entry_t;

typedef enum dt_app_lr_curve_t
{
  DT_APP_LR_CURVE_ALL = 0,
  DT_APP_LR_CURVE_RED,
  DT_APP_LR_CURVE_GREEN,
  DT_APP_LR_CURVE_BLUE,
  DT_APP_LR_CURVES
} dt_app_lr_curve_t;

typedef struct dt_app_lr_file_t
{
  char *title;                       // NULL: the file gives none
  GPtrArray *entries;                // dt_app_lr_entry_t, each name once
  GArray *curve[DT_APP_LR_CURVES];   // float, x and y in turn, 0 to 255
  char *extension;                   // of the photo this .xmp is for: "CR2", or NULL
  gboolean by_darktable;             // darktable wrote it
} dt_app_lr_file_t;

typedef enum dt_app_lr_error_t
{
  DT_APP_LR_OK = 0,
  DT_APP_LR_UNREADABLE, // absent, not allowed, a folder...
  DT_APP_LR_EMPTY,
  DT_APP_LR_TOO_BIG,
  DT_APP_LR_ENCODING,
  DT_APP_LR_DAMAGED,
  DT_APP_LR_FORBIDDEN,  // it holds what such a file never does: entities, code
  DT_APP_LR_NO_SETTINGS, // a good file, of something else
  DT_APP_LR_NOT_WRITTEN, // our copy of it could not be made
  DT_APP_LR_NOT_LOOKED   // a photo of a kind whose inside is not read here
} dt_app_lr_error_t;

/** a preset: 4 MB at most */
#define DT_APP_LR_PRESET_MAX (4 * 1024 * 1024)
/** the settings of a photo, whose brush strokes take place */
#define DT_APP_LR_PHOTO_MAX (32 * 1024 * 1024)

/** the content of a preset; name gives its kind by its extension. NULL and
 *  error, that may not be NULL. */
dt_app_lr_file_t *dt_app_lr_parse(const char *data,
                                  const gsize size,
                                  const char *name,
                                  dt_app_lr_error_t *error);

/** a preset or an .xmp from the disk */
dt_app_lr_file_t *dt_app_lr_read(const char *path,
                                 const gsize max,
                                 dt_app_lr_error_t *error);

/** the settings inside a photo: JPEG, TIFF, DNG and the raws made as a TIFF.
 *  DT_APP_LR_NO_SETTINGS if there are none, DT_APP_LR_NOT_LOOKED for the other
 *  kinds. */
dt_app_lr_file_t *dt_app_lr_read_inside(const char *path,
                                        dt_app_lr_error_t *error);

/** a whole file, if it is a plain one of max bytes at most. To g_free(). */
char *dt_app_lr_load(const char *path,
                     const gsize max,
                     gsize *size,
                     dt_app_lr_error_t *error);

const dt_app_lr_entry_t *dt_app_lr_entry(const dt_app_lr_file_t *file,
                                         const char *name);

void dt_app_lr_file_free(dt_app_lr_file_t *file);

/** after the name of the file: "fichier illisible", "fichier vide"... */
const char *dt_app_lr_error_text(const dt_app_lr_error_t error);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
