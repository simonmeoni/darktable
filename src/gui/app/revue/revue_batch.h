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

/* the same corrections on other photos of the sensor: at the same places of the
   raw image, each with a source of its own there. The photos are closed, one
   may be on screen. GUI thread; the work is done in darktable's threads. */

typedef struct dt_app_batch_photo_t
{
  dt_imgid_t imgid;
  char *name;
  gboolean unreadable;
  int already;  // places that a correction of the photo covers
  /** at the other places, with their own points. found is FALSE for one that
   *  has nothing clean around */
  dt_app_correction_t *list;
  gboolean *refused;
  int count;
  uint32_t *pixels; // of each one before, then after: size x size
  guint64 settings; // those the sources were found for
} dt_app_batch_photo_t;

typedef struct dt_app_batch_t
{
  GPtrArray *photos; // dt_app_batch_photo_t
  dt_app_correction_t *places;
  int places_count, size;
  gboolean stopped;
  void (*ready)(struct dt_app_batch_t *batch);

  // of the thread
  gint stop;
  guint progress;
} dt_app_batch_t;

/** looks for the sources and draws what they give, and changes no photo.
 *  imgids is taken, places are copied; size: of a picture of before or after.
 *  ready() gets the batch, to give to one of the two below. */
void dt_app_batch_prepare(GList *imgids,
                          const dt_app_correction_t *places,
                          const int count,
                          const int size,
                          void (*ready)(dt_app_batch_t *batch));

/** before and after, of one photo */
const uint32_t *dt_app_batch_pixels(const dt_app_batch_t *batch,
                                    const int photo,
                                    const int index);

void dt_app_batch_free(dt_app_batch_t *batch);

/** makes those that are not refused, in one step to undo for all the photos.
 *  batch is taken. To ask first: dt_app_batch_refuses(). */
void dt_app_batch_apply(dt_app_batch_t *batch);

/** a series is prepared or made */
gboolean dt_app_batch_running(void);

/** exports, prints or another writer of closed photos run: a series would wait
 *  for them */
gboolean dt_app_batch_must_wait(void);

/** the same, and says so */
gboolean dt_app_batch_refuses(void);

/** as "Arrêter" */
void dt_app_batch_stop(void);

/** says that the last one was cut by the end of the app; once, at its start */
void dt_app_batch_tell_interrupted(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
