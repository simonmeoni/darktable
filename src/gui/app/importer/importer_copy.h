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
#include <sys/types.h>

G_BEGIN_DECLS

/* copies photos and proves it. No interface here, and no darktable.

   - the source is only ever opened for reading
   - a copy is written under a hidden name of its own, read again from the disk
     and compared with the source by SHA-256; it gets its name only then. So a
     file under a photo's name is always a whole, verified one
   - a file that is already there is never written to, renamed nor erased: if
     it has the same content it is the copy, otherwise the new one is called
     IMG_1_1.CR2
   - a failure leaves nothing behind but the verified copies */

#define DT_APP_COPY_FOLDERS 2 // the library and the second copy

typedef enum dt_app_copy_status_t
{
  DT_APP_COPY_DONE = 0,    // each copy was read again: same content
  // for this photo only
  DT_APP_COPY_UNREADABLE,  // the source cannot be read to its end
  DT_APP_COPY_DIFFERENT,   // what the disk gave back is not what was written
  // for all of them: nothing more can be copied for now
  DT_APP_COPY_STOPPED,
  DT_APP_COPY_FULL,        // see missing
  DT_APP_COPY_SOURCE_GONE, // the card was taken out
  DT_APP_COPY_NOT_WRITTEN, // the folder is not there any more, or refuses
} dt_app_copy_status_t;

typedef struct dt_app_copy_t
{
  // to fill in before
  const char *root;                          // the card: gone when it is empty
  const char *folders[DT_APP_COPY_FOLDERS];  // they exist
  int n_folders;
  /** bytes still to be written in each folder, this photo included. Too many
   *  for the disk: DT_APP_COPY_FULL before anything is written. */
  uint64_t need[DT_APP_COPY_FOLDERS];
  gboolean (*stop)(gpointer data);           // asked often, NULL: never
  void (*progress)(const double fraction,    // of this photo, reading back included
                   gpointer data);
  gpointer data;
  const char *journal;                       // file where the hidden names are kept, or NULL
  ssize_t (*write)(int fd, const void *buffer, size_t count); // for tests, NULL: write()

  // the answer for the last photo
  char *paths[DT_APP_COPY_FOLDERS];          // of its verified copies, or NULL
  gboolean found[DT_APP_COPY_FOLDERS];       // it was already there
  char *checksum;                            // SHA-256 of the source
  uint64_t missing;                          // bytes, for DT_APP_COPY_FULL
  int failed_folder;                         // the one that refused, or -1
  char *detail;                              // of a failure, for "Copier le détail"

  // private
  GHashTable *names[DT_APP_COPY_FOLDERS];
  GPtrArray *left;
  char *stem;
  int number[DT_APP_COPY_FOLDERS];
} dt_app_copy_t;

/** may last: not for the GUI thread */
dt_app_copy_status_t dt_app_copy_photo(dt_app_copy_t *copy,
                                       const char *source);

/** erases what an earlier run, killed while it wrote, left in any folder.
 *  Only files that the journal knows; folders are not needed. */
void dt_app_copy_clean(dt_app_copy_t *copy);

/** what it leaves in copy; the struct itself belongs to the caller */
void dt_app_copy_clear(dt_app_copy_t *copy);

/** for need[]: the size of the source, or 0 when a file of that name and size
 *  is already in the folder */
uint64_t dt_app_copy_bytes(const char *source,
                           const char *folder);

/** is path in folder, or folder itself, once links are followed? path
 *  may still be to make; both are absolute */
gboolean dt_app_copy_is_inside(const char *path,
                               const char *folder);

/** is one of the others, NULL-terminated, a copy of source? By their content:
 *  DT_APP_COPY_DONE if so, or _DIFFERENT, _UNREADABLE (the source), _STOPPED.
 *  Nothing is written. */
dt_app_copy_status_t dt_app_copy_compare(const char *source,
                                         char **others,
                                         gboolean (*stop)(gpointer data),
                                         void (*progress)(const double fraction, gpointer data),
                                         gpointer data);

/** the card was taken out */
gboolean dt_app_copy_is_gone(const char *root);

/** SHA-256 of a file, NULL if it cannot be read. To free. */
char *dt_app_copy_checksum(const char *path);

/** "3,2 Go", as a Mac counts */
char *dt_app_copy_size_text(const uint64_t bytes);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
