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

#include "gui/app/app_shell.h"

G_BEGIN_DECLS

/* the keys, for the frame. A tool only fills a table: see dt_app_key_t. */

/** tool: whose keys they are, NULL for the frame */
void dt_app_command_register(const dt_app_key_t *keys,
                             const char *tool);

/** answers TRUE when a command is still at work: the key is kept, and comes
 *  again once it is over */
gboolean dt_app_command_wait(const GdkEvent *event);

/** answers TRUE when the event belongs to a command */
gboolean dt_app_command_key(const GdkEventKey *event);

/** forgets the held keys */
void dt_app_command_release_all(void);

/** a line of the list of shortcuts: only keys that do something are there */
typedef struct dt_app_key_row_t
{
  const char *label, *group;
  GList *keys; // char *, "Cmd Z"
} dt_app_key_row_t;

GList *dt_app_command_rows(void);
void dt_app_command_rows_free(GList *rows);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
