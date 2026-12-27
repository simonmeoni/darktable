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
#include "gui/app/revue/revue_search.h"

G_BEGIN_DECLS

/* the search in a photo, as it comes to the retouch module: full size, after
   the correction of the lens and the rotation, before the crop and any
   correction. */

typedef enum dt_app_search_kind_t
{
  DT_APP_SEARCH_SCAN = 0, // spots, hairs and scratches of a film
  DT_APP_SEARCH_SENSOR,   // dust of the sensor
  DT_APP_SEARCH_SKIN,     // spots of the skin
} dt_app_search_kind_t;

typedef enum dt_app_search_end_t
{
  DT_APP_SEARCH_DONE = 0,
  DT_APP_SEARCH_STOPPED,
  DT_APP_SEARCH_UNREADABLE, // the file is not there, or is damaged
  DT_APP_SEARCH_FAILED,     // no memory
} dt_app_search_end_t;

typedef struct dt_app_search_order_t
{
  dt_imgid_t imgid;
  dt_app_search_kind_t kind;
  /** leaves out what is not in a zone. u, v are as below; called by the thread
   *  of the search. NULL: the whole photo. */
  gboolean (*inside)(gpointer data,
                     const float u,
                     const float v);
  gpointer data;
} dt_app_search_order_t;

/** a raw is searched for the dust of its sensor, any other for that of a scan */
dt_app_search_kind_t dt_app_search_kind_for(const dt_imgid_t imgid);

/** from any thread but the one of the interface: it takes seconds. For the photo
 *  on screen, call dt_dev_write_history() first: the history of the database is
 *  what is read.
 *
 *  The places found are not those of revue_search.h: x, y and the points are u,
 *  v of the original photo, and contrast apart the other lengths are a part of
 *  its smallest side, as in app_shell.h. So they stay right whatever is
 *  cropped or turned later. box is empty.
 *
 *  watch may be asked by another thread, never by two at once. found is to free
 *  with dt_app_defects_free(), NULL unless DONE. */
dt_app_search_end_t dt_app_search_photo(const dt_app_search_order_t *order,
                                        const dt_app_search_watch_t *watch,
                                        dt_app_defects_t **found);

/** the smallest score that is proposed */
float dt_app_search_threshold(const dt_app_search_kind_t kind,
                              const float sensitivity);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
