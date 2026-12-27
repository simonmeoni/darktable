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

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>
#include <stdint.h>

G_BEGIN_DECLS

/* where photos can come from, and what is there. All of it only reads, and may
   last on a slow card: from another thread than the GUI's. */

/** a card in the list of sources */
typedef struct dt_app_card_t
{
  char *name; // "CANON_EOS"
  char *path;
} dt_app_card_t;

/** the cards of cameras now in the computer: mounted disks with a DCIM folder.
 *  A list of dt_app_card_t. */
GList *dt_app_import_cards(void);

/** the names of all the cards now in the computer, those without a DCIM folder
 *  included, in one text that changes when one comes or goes. To free. */
char *dt_app_import_card_names(void);

void dt_app_card_free(gpointer card);

/** the disks that are there, for the functions below: to call now and then, on
 *  the GUI thread */
void dt_app_import_look_at_disks(void);

typedef enum dt_app_disk_t
{
  DT_APP_DISK_ORDINARY = 0, // in the computer, an external SSD, on the network
  DT_APP_DISK_UNKNOWN,      // external, and the system does not say more
  // of a camera, or its media leaves its reader, or it can only be read:
  // nothing may be written there
  DT_APP_DISK_CARD,
} dt_app_disk_t;

/** what this folder is on */
dt_app_disk_t dt_app_import_disk(const char *path);

/** may a second copy go there? A USB stick is a usual place for it; the card
 *  of a camera is not, nor what can only be read. */
gboolean dt_app_import_takes_backup(const char *path);

/** the top folder of the disk path is on. To free. */
char *dt_app_import_top(const char *path);

/** is path in folder, or folder itself, once links are followed? */
gboolean dt_app_import_is_in(const char *path,
                             const char *folder);

/** can it be taken out of the computer, whatever it is? */
gboolean dt_app_import_is_removable(const char *path);

/** are these folders on the same disk? path may be still to make. */
gboolean dt_app_import_same_disk(const char *path,
                                 const char *other);

typedef struct dt_app_found_t
{
  char *path, *name;
  uint64_t size;
  int64_t mtime;
  gboolean known; // already in the library, by its name, date and size
  gboolean doubt; // but its file there was not the same: known is FALSE
  char **originals; // the files of the library it should be a copy of, or NULL
} dt_app_found_t;

typedef struct dt_app_scan_t
{
  GPtrArray *photos; // dt_app_found_t, in the order of the names
  int others;        // files that are not photos: films, sounds...
  GPtrArray *unread; // char *, from the folder: what could not be read there
  GPtrArray *folders; // char *, dt_app_import_key() of those read to the end
  GPtrArray *cards;  // char *, a folder of each card they are on
  GPtrArray *disks;  // the same for all that can be taken out, cards included
  gboolean unknown;  // there is a DT_APP_DISK_UNKNOWN
  gboolean error;    // the folder could not be opened
} dt_app_scan_t;

/** the photos of a folder and of all those inside it. stop may be NULL. */
dt_app_scan_t *dt_app_import_scan(const char *folder,
                                  gboolean (*stop)(gpointer data),
                                  gpointer data);

/** the same, without what is in the folder but */
dt_app_scan_t *dt_app_import_scan_but(const char *folder,
                                      const char *but,
                                      gboolean (*stop)(gpointer data),
                                      gpointer data);

void dt_app_scan_free(dt_app_scan_t *scan);

/** the file of the library was compared with this one, and is not the same */
void dt_app_import_set_doubt(const char *path,
                             const gboolean doubt);

/** what darktable remembers of an imported file, to know it again */
char *dt_app_import_mark(const char *name,
                         const int64_t mtime);

/** the same file, or folder: once the place of the card is taken off its
 *  beginning, whatever the card is called and wherever it is, as cameras give
 *  all their cards the same name. To free. */
char *dt_app_import_key(const char *path,
                        const uint64_t size,
                        const int64_t mtime);

/** the small picture in the file, upright, size pixels at most. NULL if there
 *  is none that can be read quickly. */
GdkPixbuf *dt_app_import_thumbnail(const char *path,
                                   const int size);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
