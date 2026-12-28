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

#include "gui/app/revue/revue_photo.h"

G_BEGIN_DECLS

/* the search and the choice of the sources, in darktable's threads. For the GUI
   thread, that is told of the end there too. It shows the progress, with
   "Arrêter". Quitting stops them. */

typedef struct dt_app_work_t
{
  dt_app_search_end_t end;
  dt_app_search_order_t order;
  /** of a search: what done() keeps, it sets to NULL */
  dt_app_defects_t *found;
  dt_app_picture_t *picture;
  /** of the sources: with their own points */
  dt_app_correction_t *corrections;
  int count;
  dt_app_patches_t *patches; // the same, to draw them
  GList *others;
  dt_hash_t stamp;

  void (*done)(struct dt_app_work_t *work);
  /** for who asked, to do with as it likes */
  gpointer data;
  void (*free_data)(gpointer data);

  // of the thread
  gint stop, left;
  guint progress;
} dt_app_work_t;

/** done() is always called, once, but if dt_app_work_leave() was. The history
 *  on screen is written in the database first, as the thread reads it there:
 *  darktable does it as well when a photo is left. */
dt_app_work_t *dt_app_work_search(const dt_imgid_t imgid,
                                  const dt_app_search_kind_t kind,
                                  void (*done)(dt_app_work_t *work));

/** picture is taken, and comes back in done(). corrections are copied. */
dt_app_work_t *dt_app_work_sources(const dt_imgid_t imgid,
                                   dt_app_picture_t *picture,
                                   const dt_app_correction_t *corrections,
                                   const int count,
                                   const char *text,
                                   void (*done)(dt_app_work_t *work));

/** what the sources depend on, as it is on screen: the corrections, and the
 *  modules before them or that move the photo. If it is not work->stamp any
 *  more, they were found for another photo than the one on screen. */
dt_hash_t dt_app_work_stamp(void);

/** asks it to end: done() is then told DT_APP_SEARCH_STOPPED */
void dt_app_work_stop(dt_app_work_t *work);

/** the same, and nothing is told: the photo is not there any more */
void dt_app_work_leave(dt_app_work_t *work);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
