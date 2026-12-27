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

/* the albums of the library: reading them, and changing them in steps that
   Cmd Z takes back exactly, the order made by hand included. For the GUI
   thread, but dt_app_album_photos(). No photo and no file is touched here,
   only their .xmp, that names the albums. */

typedef struct dt_app_album_t
{
  guint id;         // of its tag
  char *tag;        // "albums|Séries|Mer d’hiver"
  int count;
  dt_imgid_t cover; // its first photo, or NO_IMGID
} dt_app_album_t;

/** all of them: those without a folder first, then folder after folder, by
 *  name. Free with g_list_free_full(list, dt_app_album_free). */
GList *dt_app_albums(void);
void dt_app_album_free(gpointer album);

/** NULL if there is none any more */
dt_app_album_t *dt_app_album_get(const guint id);

/** ids of its photos in the order of the album, whatever the grid hides.
 *  From any thread. */
GList *dt_app_album_photos(const guint id);

/** the same list without the saved versions of a photo, that are hidden rows of
 *  the library: a list may be older than they are. Takes the list. */
GList *dt_app_without_versions(GList *photos);

/** the name of its folder in "Exports": never that of another album. To free. */
char *dt_app_album_export_folder(const guint id);

/** the one the grid shows, 0 for none */
guint dt_app_album_shown(void);
void dt_app_album_show(const guint id);

/** makes an album with these photos. 0, and why in French, if it cannot be. */
guint dt_app_album_create(const char *text,
                          const GList *photos,
                          const char **why);

/** FALSE, and why, if it cannot be. The same name is no change, and TRUE. */
gboolean dt_app_album_rename(const guint id,
                             const char *text,
                             const char **why);

void dt_app_album_delete(const guint id);

/** how many were not in it yet, or were */
int dt_app_album_add(const guint id,
                     const GList *photos);
int dt_app_album_remove(const guint id,
                        const GList *photos);

/** around a drag in the grid, where darktable changes the order by itself:
 *  what it did becomes a step of ours */
void dt_app_album_order_begin(void);
gboolean dt_app_album_order_end(void);

/** the order by hand is that of the album on screen, whoever chose it. TRUE
 *  if the grid had to be read again. */
gboolean dt_app_album_follow(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
