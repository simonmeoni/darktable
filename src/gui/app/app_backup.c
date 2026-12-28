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

void dt_app_backup_library(void)
{
  char *last = dt_conf_key_exists(VERSION_KEY) ? dt_conf_get_string(VERSION_KEY) : g_strdup("");
  const gboolean same = !strcmp(last, darktable_package_version);
  g_free(last);
  // the old copies are removed when the app closes, by darktable
  // not written, on a full disk: tried again at the next start
  if(same || (_has_photos() && !dt_database_snapshot(darktable.db))) return;
  dt_conf_set_string(VERSION_KEY, darktable_package_version);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
