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

#include "common/history.h"

G_BEGIN_DECLS

/* all that settings are in the library, and the file .xmp beside the photo: to
   put a photo back exactly as it was. From any thread.

   Each thumbnail that is made writes the history of its photo again, from its
   own thread: all is read and written under dt_lock_image(). */

typedef struct dt_app_state_t
{
  guint64 settings; // see dt_app_state_hash()
  int snapshot, history_end;
  int32_t flags;
  GTimeSpan changed;
  GList *tags;
  dt_history_hash_values_t hash;
  gboolean file;  // FALSE: the .xmp is made again from the library
  char *xmp;      // NULL: there was none
  gsize xmp_size;
} dt_app_state_t;

/** to be given back to dt_app_state_clear() */
dt_app_state_t dt_app_state_read(const dt_imgid_t imgid);

/** the thumbnail, and the photo view if the photo is there, follow */
void dt_app_state_write(const dt_imgid_t imgid,
                        const dt_app_state_t *state);

/** the same, unless the settings are not those of expected any more: then
 *  nothing is written, and FALSE */
gboolean dt_app_state_replace(const dt_imgid_t imgid,
                              const dt_app_state_t *expected,
                              const dt_app_state_t *state);

void dt_app_state_clear(const dt_imgid_t imgid,
                        dt_app_state_t *state);

/** a number for the settings of a photo in the library: the same one means the
 *  same settings. Not that of dt_app_history_hash(). */
guint64 dt_app_state_hash(const dt_imgid_t imgid);

/** the settings of a photo were changed in the library: marks it as changed
 *  now, its .xmp, its size and its thumbnail follow */
void dt_app_state_changed(const dt_imgid_t imgid);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
