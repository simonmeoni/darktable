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

#include "develop/imageop.h"

G_BEGIN_DECLS

/* what the other tools may ask to the masks. Their own files are private. */

/** all the instances of the masks have a name that starts so */
#define DT_APP_MASK_PREFIX "Masque · "

/** an instance of a module that belongs to a mask of the app, whatever its name
 *  is now. The settings of the whole photo must leave it alone. GUI thread,
 *  photo view. */
gboolean dt_app_masques_is_ours(const dt_iop_module_t *module);

/* To paste masks on another photo. A zone drawn by hand is only right on its own
   photo; one that the app found (sky, subject, background) can be looked for
   again. Those made of nothing else are copied, by what they are and not by
   their pixels; an object too is left out, for it was found at a place. GUI
   thread, photo view. */

typedef struct dt_app_masks_copy_t dt_app_masks_copy_t;

/** of the photo shown. NULL: it has none that can be made again. left_out: how
 *  many masks it has beside; may be NULL */
dt_app_masks_copy_t *dt_app_masks_copy(int *left_out);
int dt_app_masks_copy_count(const dt_app_masks_copy_t *copy);
void dt_app_masks_copy_free(dt_app_masks_copy_t *copy);

/** made: how many are now on the photo. absent: how many were not found there,
 *  or need the model that is not downloaded */
typedef void (*dt_app_masks_remade_t)(const int made,
                                      const int absent,
                                      gpointer data);

/** looks for them on the photo shown, away from the GUI thread, and adds them
 *  with their settings, in one undo step. The copy is not needed any more once
 *  this returns. FALSE: it could not begin, one is already on for instance.
 *  done is not called if the photo changes, if it is undone or if the search
 *  fails, which is told on the screen: nothing is added then. */
gboolean dt_app_masks_remake(const dt_app_masks_copy_t *copy,
                             dt_app_masks_remade_t done,
                             gpointer data);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
