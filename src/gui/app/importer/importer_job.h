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

#include "gui/app/importer/importer_preset.h"
#include <glib.h>
#include <stdint.h>

G_BEGIN_DECLS

/* the import itself: one at a time, in a darktable job. Each photo is copied
   and verified (importer_copy.h), then added to the library, before the next
   one is begun. When it stops halfway it knows where it was. For the GUI
   thread. */

/** a photo of the card that is not in the order, as it is in the library */
typedef struct dt_app_import_known_t
{
  char *path;
  char **originals;    // files of the library to compare it with
} dt_app_import_known_t;

typedef struct dt_app_import_order_t
{
  GList *paths;        // char *, NULL: nothing to copy, known is compared
  char *source;        // the folder they are in
  char *top;           // of the disk source is on
  gboolean card;       // "Tu peux éjecter la carte" makes sense
  char *whole;         // the card that source is only a folder of, or NULL
  // photos of source that the user saw: path -> dt_app_import_key(), NULL: none
  GHashTable *seen;
  int others;          // files that are not photos, seen there
  GList *known;        // dt_app_import_known_t *, compared before saying it
  char **unread;       // names of what could not be read in source, or NULL
  int left_behind;     // files of the card that are not in the order
  gboolean copy;       // FALSE: they stay where they are
  char *folder;        // for the copies
  char *second_disk;   // the folder chosen for the second copies, NULL: none
  char *second_folder; // the one made in it for this import
  char *album, *style; // NULL: none
} dt_app_import_order_t;

typedef enum dt_app_import_phase_t
{
  DT_APP_IMPORT_NONE = 0,
  DT_APP_IMPORT_RUNNING,
  DT_APP_IMPORT_FINISHED,    // failed photos are in failures
  // stopped halfway: dt_app_import_resume()
  DT_APP_IMPORT_STOPPED,
  DT_APP_IMPORT_FULL,
  DT_APP_IMPORT_SOURCE_GONE,
  DT_APP_IMPORT_NOT_WRITTEN,
} dt_app_import_phase_t;

typedef struct dt_app_import_state_t
{
  dt_app_import_phase_t phase;
  int total, done;     // done: copied, verified and in the library
  int failed;
  int unsure;          // photos known to the library that has no such file
  int plain;           // in the library, without the preset: they cannot be read
  int unread;          // files and folders that could not be read
  // at the last look at the card, before it may go
  int elsewhere;       // photos the user did not see, that the library has not
  int others;          // other files not seen
  gboolean wide;       // some that miss are not in source, but in order->whole
  gboolean comparing;  // running, all is copied: those of the library are read
  double fraction;
  uint64_t missing;    // bytes
  gboolean second;     // it is the folder of the second copies that refused
} dt_app_import_state_t;

/** takes the order. changed() is called on the GUI thread, now and then */
void dt_app_import_start(dt_app_import_order_t *order,
                         void (*changed)(void));

/** goes on with what is not done, failed photos included */
void dt_app_import_resume(void);

/** the photo being copied is given up, those done stay */
void dt_app_import_stop(void);

/** back to DT_APP_IMPORT_NONE, if it is not running */
void dt_app_import_forget(void);

dt_app_import_state_t dt_app_import_state(void);

/** the last order, NULL if none */
const dt_app_import_order_t *dt_app_import_order(void);

/** one line for each failed photo, or for what stopped it. To free. */
char *dt_app_import_detail(void);

/** is this one, of dt_app_import_missing(), known to be safe in the library since
 *  dt_app_import_start() or _resume()? Its copy was compared with it. */
gboolean dt_app_import_is_safe(const char *key);

/** once it is finished: the keys of what is not safe, one for each line of
 *  dt_app_import_detail(). To free with g_strfreev(). */
char **dt_app_import_missing(void);

/** the photos of the last import in the grid: its album, or its folder */
void dt_app_import_show(void);

void dt_app_import_order_free(dt_app_import_order_t *order);

/** adds a file to the library, with its album and its preset (or NULL). From
 *  another thread than the GUI's. FALSE if it cannot be opened. run: the
 *  photos whose presets are undone together. *plain, may be NULL: whether it
 *  could not be read for its preset. */
gboolean dt_app_import_add(const char *path,
                           const char *source,
                           const char *album,
                           const char *style,
                           dt_app_preset_run_t **run,
                           gboolean *plain);

/** where dt_app_copy_t.journal is for one kind of import. To free. */
char *dt_app_import_journal(const char *kind);

/** after dt_app_import_add(): the grid and the lists look again */
void dt_app_import_refresh(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
