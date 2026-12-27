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

#include "develop/masks.h"

G_BEGIN_DECLS

/* looks for things in the photo shown, away from the GUI thread, and gives them
   back as a shape of darktable stored as pixels (DT_MASKS_OBJECT): the 5.8.0
   reads it. The pixels are in the .dtdata file next to the photo. GUI thread,
   photo view. */

typedef enum dt_app_find_t
{
  DT_APP_FIND_SUBJECT = 0,
  DT_APP_FIND_SKY,
  DT_APP_FIND_OBJECT, // at a point
  DT_APP_FIND_SKIN,
  DT_APP_FINDS
} dt_app_find_t;

typedef struct dt_app_find_request_t
{
  dt_app_find_t what;
  float u, v; // DT_APP_FIND_OBJECT only
} dt_app_find_request_t;

/** form: to be taken, or NULL if there is no such thing in the photo. Not called
 *  when the photo has changed, nor after a failure, which is told here. */
typedef void (*dt_app_found_t)(const dt_app_find_request_t *request,
                               dt_masks_form_t *form,
                               gpointer data);

/** FALSE: it could not begin, one is already on for instance */
gboolean dt_app_find(const dt_app_find_request_t *request,
                     dt_app_found_t found,
                     gpointer data);

gboolean dt_app_finding(void);

/** what that shape was found as, FALSE for one that was not found here */
gboolean dt_app_find_kind(const dt_masks_form_t *form,
                          dt_app_find_t *what);

/** gives back the memory that is kept for the next time */
void dt_app_find_forget(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
