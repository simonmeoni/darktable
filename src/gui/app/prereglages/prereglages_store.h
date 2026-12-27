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

#include "gui/app/prereglages/prereglages_translate.h"

G_BEGIN_DECLS

/* the presets there are: ours, and those that came from Lightroom.

   A preset of Lightroom is a copy of its file, in a folder of the app, under
   the name it is shown with. It is translated again at each start. Not a style
   of darktable: a temperature depends on the camera of each photo, a style would
   have to choose one, and it would keep neither the report nor what we do not
   translate yet. The database is not touched.

   Any thread. A preset does not change once made, and stays there while
   somebody holds it. */

typedef struct dt_app_preset_t
{
  char *name;
  char *path; // of our copy; NULL for one of ours
  dt_app_translation_t *t;
  int holders;
} dt_app_preset_t;

dt_app_preset_t *dt_app_preset_ref(dt_app_preset_t *preset);
void dt_app_preset_unref(dt_app_preset_t *preset);

/** where the copies are. To be called first; reads those there are. */
void dt_app_presets_open(const char *folder);
void dt_app_presets_close(void);

/** all of them: ours in their order, then the others by name. To
 *  g_ptr_array_unref(), which lets go of the presets. */
GPtrArray *dt_app_presets_list(void);

/** NULL if there is none of that name. To unref. */
dt_app_preset_t *dt_app_presets_find(const char *name);

/** keeps a copy of a file and adds its preset, under another name if there is
 *  one with its own already. NULL and error: nothing is kept. To unref. */
dt_app_preset_t *dt_app_presets_import(const char *path,
                                       dt_app_lr_error_t *error);

/** the same with the content of a file */
dt_app_preset_t *dt_app_presets_add(const char *data,
                                    const gsize size,
                                    const char *file_name,
                                    dt_app_lr_error_t *error);

/** puts it aside, until the next start */
gboolean dt_app_presets_remove(dt_app_preset_t *preset);

/** brings it back, with another name if its own was taken since */
gboolean dt_app_presets_bring_back(dt_app_preset_t *preset);

gboolean dt_app_presets_is_file(const char *path);

/** the files of presets in a folder and all those inside it, by name.
 *  whole: FALSE if there were more than 5000, or folders too deep. To
 *  g_ptr_array_unref(). */
GPtrArray *dt_app_presets_in_folder(const char *folder,
                                    gboolean *whole);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
