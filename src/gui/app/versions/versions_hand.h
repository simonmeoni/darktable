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

/* A job that reads the history of a photo, changes it and writes it back would
   lose what the photo view does to the same photo meanwhile, or have its own
   work lost. The GUI thread, that opens the photos, gives each one to the job
   before it is read: the one that is open is never given, and one that a job has
   is not opened before it is given back. */

typedef enum dt_app_hand_t
{
  DT_APP_HAND_LATER, // it cannot be said yet: ask again
  DT_APP_HAND_GIVEN, // nobody else writes it before dt_app_hand_back()
  DT_APP_HAND_OPEN,  // it was open, and open() has dealt with it
} dt_app_hand_t;

/** open() is called on the GUI thread if the photo is open; FALSE: not now. Not
 *  to be called while another photo is held. When the app quits, a photo that
 *  was open is given once the photo view has written it. */
dt_app_hand_t dt_app_hand_ask(const dt_imgid_t imgid,
                              gboolean (*open)(gpointer data),
                              gpointer data);

/** the same, for as long as it takes: never DT_APP_HAND_LATER */
dt_app_hand_t dt_app_hand_wait(const dt_imgid_t imgid,
                               gboolean (*open)(gpointer data),
                               gpointer data);

void dt_app_hand_back(const dt_imgid_t imgid);

/** GUI thread */
gboolean dt_app_hand_is_open(const dt_imgid_t imgid);

/** for the tests: how long each photo waits between its reading and its
 *  writing, and the wait itself, that a job calls there */
void dt_app_hand_slowly(const int ms);
void dt_app_hand_pause(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
