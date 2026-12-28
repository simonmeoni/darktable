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

G_BEGIN_DECLS

/* "Historique de la session": the states each photo went through since the app
   was started, whatever changed it. Kept in memory only. GUI thread. */

/** names the next step of the open photo, for a tool that knows better than
 *  the settings that changed: "Préréglage Film doux". Call it before the change
 *  is recorded; text is copied. */
void dt_app_session_label(const char *text);

typedef enum dt_app_session_step_t
{
  DT_APP_SESSION_NONE = 0,
  DT_APP_SESSION_OTHER,
  DT_APP_SESSION_CURRENT, // the photo is so now
} dt_app_session_step_t;

/** number 0 is the last one that was made; NONE after the first one */
dt_app_session_step_t dt_app_session_step(const int number,
                                          const char **label);

/** the photo as it was then: one step to undo */
void dt_app_session_go(const int number);

/** puts settings on the open photo, as one step of that name: those of a
 *  snapshot of dt_history_snapshot_undo_create(), of any photo. from NO_IMGID:
 *  those of a photo that was never touched. */
void dt_app_session_restore(const dt_imgid_t from,
                            const int snapshot,
                            const int history_end,
                            const char *label);

/** what is written in the photo view goes in the library now */
void dt_app_session_flush(void);

/** changed() is called when the steps are not the same ones any more */
void dt_app_session_register(void (*changed)(void));

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
