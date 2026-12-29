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

#include "gui/app/versions/versions_dev.h"

G_BEGIN_DECLS

/** puts the settings on photos of the grid, one after the other, with a message
 *  that can stop it. All of them are one step to undo. photos is taken. GUI
 *  thread. */
void dt_app_paste_start(GList *photos,
                        const dt_app_copied_t *copied);

/** the same for one photo that the person has left before the end of what was
 *  asked for there: it waits for its turn, and is never refused. GUI thread. */
void dt_app_paste_left(const dt_imgid_t imgid,
                       const dt_app_copied_t *copied);

/** the same at once for the open photo, as an ordinary step of its own after
 *  what was done to it: in the library too when it returns. seen: what the scan
 *  is, for a copy that has the negative of another photo in it. FALSE: that
 *  photo is not ready, nothing was done. GUI thread. */
gboolean dt_app_paste_open(const dt_app_copied_t *copied,
                           const dt_app_negative_seen_t *seen);

gboolean dt_app_paste_running(void);

/** what changes the open photo as a whole waits for the end of a paste, that
 *  may write it too: TRUE, and says so */
gboolean dt_app_paste_refuses(void);

/** another tool is writing photos of the grid: pastes, and what
 *  dt_app_paste_refuses() is asked for, wait for its end. why is said to the
 *  person, NULL: it is over. unfinished is what is said when quitting. Both
 *  are static strings. GUI thread. */
void dt_app_paste_hold(const char *why,
                       const char *unfinished);

/** what quitting now would cut, in French: a paste, or the tool that holds
 *  them. NULL: nothing. GUI thread. */
const char *dt_app_paste_unfinished(void);

/** says that the last one was cut by the end of the app; once, at its start */
void dt_app_paste_tell_interrupted(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
