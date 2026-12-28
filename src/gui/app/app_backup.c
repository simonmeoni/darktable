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

#include "gui/app/app_internal.h"
#include "common/database.h"
#include "common/debug.h"
#include "control/conf.h"

#include <glib/gstdio.h>
#include <sys/stat.h>

#define VERSION_KEY "app/library_version"

/* darktable copies its library once a week, when it closes, and when the format
   changes: a new version of the app may come between two copies */

static gboolean _has_photos(void)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT id FROM main.images LIMIT 1", -1, &stmt, NULL);
  const gboolean any = sqlite3_step(stmt) == SQLITE_ROW;
  sqlite3_finalize(stmt);
  return any;
}

static void _remove(const char *path)
{
  // Windows removes no file that is read only
  g_chmod(path, S_IRUSR | S_IWUSR);
  g_unlink(path);
}

// names of the copies of the library, "library.db-snp-20261231120000"
static GHashTable *_copies(char **dir,
                           char **start)
{
  const char *library = dt_database_get_path(darktable.db);
  *dir = g_path_get_dirname(library);
  char *name = g_path_get_basename(library);
  *start = g_strconcat(name, "-snp-", NULL);
  g_free(name);
  GHashTable *copies = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
  GDir *all = g_dir_open(*dir, 0, NULL);
  for(const char *f = all ? g_dir_read_name(all) : NULL; f; f = g_dir_read_name(all))
    if(g_str_has_prefix(f, *start)) g_hash_table_add(copies, g_strdup(f));
  if(all) g_dir_close(all);
  return copies;
}

// the library and its data are two files: one without the other is no copy, and
// one more would come with each start
static gboolean _snapshot(void)
{
  char *dir = NULL, *start = NULL;
  GHashTable *before = _copies(&dir, &start);
  // asked before, as darktable does: the new copy comes on top of those kept
  char **old = dt_database_snaps_to_remove(darktable.db);
  const gboolean done = dt_database_snapshot(darktable.db);
  if(!done)
  {
    g_free(dir);
    g_free(start);
    GHashTable *after = _copies(&dir, &start);
    GHashTableIter each;
    gpointer name;
    g_hash_table_iter_init(&each, after);
    while(g_hash_table_iter_next(&each, &name, NULL))
      if(!g_hash_table_contains(before, name))
      {
        char *path = g_build_filename(dir, name, NULL);
        _remove(path);
        g_free(path);
      }
    g_hash_table_destroy(after);
    g_strfreev(old);
    // what is begun, "-tmp-", is always in this list
    old = dt_database_snaps_to_remove(darktable.db);
  }
  for(int i = 0; old && old[i]; i++)
    if(done || strstr(old[i], ".db-tmp-")) _remove(old[i]);
  g_strfreev(old);
  g_hash_table_destroy(before);
  g_free(dir);
  g_free(start);
  return done;
}

void dt_app_backup_library(void)
{
  char *last = dt_conf_key_exists(VERSION_KEY) ? dt_conf_get_string(VERSION_KEY) : g_strdup("");
  const gboolean same = !strcmp(last, darktable_package_version);
  g_free(last);
  // not written, on a full disk: tried again at the next start
  if(same || (_has_photos() && !_snapshot())) return;
  dt_conf_set_string(VERSION_KEY, darktable_package_version);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
