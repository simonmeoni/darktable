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

#include "common/darktable.h"

G_BEGIN_DECLS

/* the preset of an import. dt_styles_apply_to_image() records one step to undo
   for each photo: here the photos of an import are one step, that gives back
   what they were, and the same again. In a job. */

typedef struct dt_app_preset_run_t dt_app_preset_run_t;

/** before the name of a preset of the app (gui/app/prereglages/), where the name
 *  of a style is expected: a style may have the same name */
#define DT_APP_PRESET_OWN "\x1f"

/** applies a style, or a preset of the app, to a photo. *run is made when
 *  needed. FALSE if the photo cannot be read */
gboolean dt_app_preset_apply(dt_app_preset_run_t **run,
                             const char *style,
                             const dt_imgid_t imgid);

/** the same with settings that are not in a style. put() writes the history of
 *  the photo, or answers FALSE before it has changed anything: that photo is
 *  then not in the run. put_open() does it to the open photo as by hand, on the
 *  GUI thread, FALSE: not now; NULL: put() does that one there too, and the
 *  photo view reads it again. Not from the GUI thread. */
gboolean dt_app_preset_apply_with(dt_app_preset_run_t **run,
                                  const dt_imgid_t imgid,
                                  gboolean (*put)(const dt_imgid_t imgid,
                                                  gpointer data),
                                  gboolean (*put_open)(gpointer data),
                                  gpointer data);

/** makes one step of all the photos of the run, those applied later included */
void dt_app_preset_record(dt_app_preset_run_t *run);

/** what the caller holds; the step to undo keeps what it needs */
void dt_app_preset_forget(dt_app_preset_run_t *run);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
