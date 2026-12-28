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

#include "develop/develop.h"
#include "gui/app/prereglages/prereglages_store.h"

G_BEGIN_DECLS

/* puts a preset on a photo that is not open: in a develop of its own, for the
   preview under the pointer, the photos of the grid and those that arrive. The
   photo on screen goes through reglages_modules.h, in prereglages_photo.c. */

/** adds a translation to the history of dev, in memory only. amount: see
 *  dt_app_translation_mix() */
void dt_app_translation_put(dt_develop_t *dev,
                            const dt_app_translation_t *t,
                            const double amount);

/** reads a photo of the library and its history, as an export does. NULL when
 *  the file is absent or cannot be read: nothing was changed. Not on the GUI
 *  thread. */
dt_develop_t *dt_app_develop_open(const dt_imgid_t imgid);

/** the same in two steps, for a transaction of the caller: only the second one
 *  belongs in it, the first one may read the file. The raw has to be read */
dt_develop_t *dt_app_develop_prepare(const dt_imgid_t imgid);
void dt_app_develop_read(dt_develop_t *dev);

/** writes the history in the library, says that the photo was changed. All of
 *  it or nothing, if the app is killed */
void dt_app_develop_write(dt_develop_t *dev);

/** the same in a transaction of the caller */
void dt_app_develop_write_rows(dt_develop_t *dev);

void dt_app_develop_close(dt_develop_t *dev);

/** a preset on a photo of the library. FALSE: see dt_app_develop_open(). Also
 *  the function dt_app_preset_apply_with() asks for; data is a dt_app_preset_t */
gboolean dt_app_preset_put(const dt_imgid_t imgid,
                           gpointer data);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
