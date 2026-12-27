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

void dt_app_card_free(gpointer card);

/** is this folder on the card of a camera? Nothing may be written there. */
gboolean dt_app_import_on_card(const char *path);

typedef struct dt_app_found_t
{
  char *path, *name;
  uint64_t size;
  int64_t mtime;
  gboolean known; // already in the library, and its file is still there
} dt_app_found_t;

typedef struct dt_app_scan_t
{
  GPtrArray *photos; // dt_app_found_t, in the order of the names
  int others;        // files that are not photos: films, sounds...
  gboolean card;     // some of them are on the card of a camera
  gboolean error;    // the folder could not be opened
} dt_app_scan_t;

/** the photos of a folder and of all those inside it. stop may be NULL. */
dt_app_scan_t *dt_app_import_scan(const char *folder,
                                  gboolean (*stop)(gpointer data),
                                  gpointer data);

void dt_app_scan_free(dt_app_scan_t *scan);

/** what darktable remembers of an imported file, to know it again */
char *dt_app_import_mark(const char *name,
                         const int64_t mtime);

/** the small picture in the file, upright, size pixels at most. NULL if there
 *  is none that can be read quickly. */
GdkPixbuf *dt_app_import_thumbnail(const char *path,
                                   const int size);

G_END_DECLS

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
