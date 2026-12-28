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

#include <glib.h>
#include <stdint.h>

G_BEGIN_DECLS

/* gives a name to exported files, once they are whole. No interface here, and
   no darktable.

   - a file is first written in a hidden folder beside its place; it gets its
     name only when nothing is left to do to it
   - a file that is already there is never written to, renamed nor erased: the
     new one is called MER_0412_tirage_1.tif
   - the hidden folders are written in a journal: what a run that was killed
     left there is erased by the next one, and nothing else ever is */

/** makes folder if needed, and a hidden one in it. NULL, and errno in error,
 *  if it cannot be written. To free. */
char *dt_app_export_hidden_new(const char *folder,
                               const char *journal,
                               int *error);

/** erases it, with what is left in it */
void dt_app_export_hidden_end(const char *hidden,
                              const char *journal);

/** the same for all the hidden folders of the journal */
void dt_app_export_clean(const char *journal);

/** the files of hidden take their place in folder, all with the same name:
 *  files[i] becomes "name" + endings[i], or "name_1" + endings[i] for all of
 *  them if one of these is taken. The last one is the photo: it comes when the
 *  others are there. NULL-terminated. Returns the path of the photo, NULL and
 *  errno in error if it cannot be. To free. */
char *dt_app_export_publish(const char *const *files,
                            const char *folder,
                            const char *name,
                            const char *const *endings,
                            int *error);

/** bytes free in folder or in the first one above it that exists;
 *  G_MAXUINT64 when nobody knows */
uint64_t dt_app_export_space(const char *folder);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
