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
   photo view.

   What is looked for is what the frame shows, but its zone is that of the whole
   photo, without its crop nor what straightens it: it stays right when the
   frame changes. The border of a scan that is cropped out is never in it. What is asked for while something is
   looked for comes after it. An undo gives up the last one. */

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
  gboolean rest; // for a zone that is all but that
  int tag, how, to; // for the one who asks, given back as they are
} dt_app_find_request_t;

typedef enum dt_app_find_end_t
{
  DT_APP_FIND_FOUND = 0,
  DT_APP_FIND_NOTHING, // there is no such thing in the photo
  DT_APP_FIND_FAILED,  // it was told here
  DT_APP_FIND_DROPPED, // undone, or the photo is not shown any more
} dt_app_find_end_t;

/** form: to be taken, NULL if end is not DT_APP_FIND_FOUND. Always called once
 *  for each request that began, but after dt_app_find_cancel(). */
typedef void (*dt_app_found_t)(const dt_app_find_request_t *request,
                               const dt_app_find_end_t end,
                               dt_masks_form_t *form);

/** FALSE: it could not begin, it was told. The same one is not made twice at a
 *  time. */
gboolean dt_app_find(const dt_app_find_request_t *request,
                     dt_app_found_t found);

/** forgets what is to answer to found, which is not called: all, or if is_over
 *  is not NULL, only the requests that it says TRUE for. FALSE: there was nothing */
gboolean dt_app_find_cancel(dt_app_found_t found,
                            gboolean (*is_over)(const dt_app_find_request_t *request));

gboolean dt_app_finding(void);

/** its pixels are not beside the photo any more: it has no effect */
gboolean dt_app_find_is_lost(const dt_masks_form_t *form);

/** where that object was clicked, FALSE if it is not one */
gboolean dt_app_find_place(const dt_masks_form_t *form,
                           float *u,
                           float *v);

/** what that shape was found as, FALSE for one that was not found here */
gboolean dt_app_find_kind(const dt_masks_form_t *form,
                          dt_app_find_t *what);

/** for the tests: each search takes that much more, in ms */
void dt_app_find_slow(const int more);

/** gives back the memory that is kept for the next time */
void dt_app_find_forget(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
