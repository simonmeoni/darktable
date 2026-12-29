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

/* between the files of the frame. Tools include app_shell.h, not this. */

/** makes the window show what the state says, a little later */
void dt_app_shell_queue(void);

gboolean dt_app_shell_ready(void);

/** the photo alone on the screen */
void dt_app_shell_set_full(const gboolean full);
gboolean dt_app_shell_get_full(void);

void dt_app_shell_set_film(const gboolean film);
gboolean dt_app_shell_get_film(void);

/** Escape, once fields and sheets had their turn */
gboolean dt_app_shell_escape(void);

/** an open tool of the photo view goes back to the module it borrowed */
void dt_app_shell_leave_photo(void);

void dt_app_shell_describe(GString *json);

/** app_tools.c: every tool, in the order of the rails */
void dt_app_register_all(void);

/** app_bars.c */
GtkWidget *dt_app_top_bar_new(void);
GtkWidget *dt_app_bottom_bar_new(void);
void dt_app_bars_update(void);
/** before / after is on */
gboolean dt_app_comparing(void);
/** and it was asked to be without the retouch rather than with the original */
gboolean dt_app_bars_compare_plain(void);

/** app_header.c: histogram and capture data, above every photo tool */
GtkWidget *dt_app_header_new(void);
void dt_app_header_update(void);

/** app_sheet.c, app_message.c: layers of the window's overlay */
GtkWidget *dt_app_sheet_layer_new(void);
GtkWidget *dt_app_message_layer_new(void);
GtkWidget *dt_app_message_front_new(void);
/** a question goes in front of the sheet, and back */
void dt_app_message_sheet_changed(const gboolean open);
/** Tab stays inside the open sheet */
gboolean dt_app_sheet_tab(const gboolean backwards);
/** a click made while the sheet opens still reaches what is behind, that takes
 *  the focus: gives it back to the sheet. Nothing when none is open */
void dt_app_sheet_keep_focus(void);

/** app_backup.c: a copy of the library, the first time a version of the app opens
 *  it. The window is not there yet */
void dt_app_backup_library(void);

/** app_photo.c */
void dt_app_photo_init(void);
gboolean dt_app_in_darkroom(void);
/** the grid is about to be left, or is back */
void dt_app_grid_remember(void);
void dt_app_grid_restore(void);
typedef enum dt_app_sort_t { DT_APP_SORT_ALBUM = 0, DT_APP_SORT_NAME, DT_APP_SORT_RATING } dt_app_sort_t;
void dt_app_sort_set(const dt_app_sort_t sort);
dt_app_sort_t dt_app_sort_get(void);
void dt_app_thumb_size_set(const int size);
int dt_app_thumb_size_get(void);
void dt_app_rate(const int stars);
int dt_app_rating(const dt_imgid_t imgid);
typedef enum dt_app_flag_t { DT_APP_FLAG_NONE = 0, DT_APP_FLAG_KEPT, DT_APP_FLAG_REJECTED } dt_app_flag_t;
void dt_app_flag(const dt_app_flag_t flag);
dt_app_flag_t dt_app_flag_of(const dt_imgid_t imgid);
void dt_app_undo(void);
/** an undo or a redo is under way, and lets GTK handle what waits */
gboolean dt_app_undoing(void);
void dt_app_redo(void);
gboolean dt_app_can_undo(void);
gboolean dt_app_can_redo(void);

/** the whole photo is asked for, but darktable shows it to one side */
void dt_app_center_photo(void);
/** a darktable shape is being drawn; cancel lets it go */
gboolean dt_app_shape_armed(void);
gboolean dt_app_shape_cancel(void);
/** a number for the whole history of the open photo, 0 if there is none: the
 *  same one means the same settings, to the last bit */
uint64_t dt_app_history_hash(void);

/** app_empty.c: what an empty grid says */
GtkWidget *dt_app_empty_new(void);
void dt_app_empty_update(void);

/** app_canvas.c */
void dt_app_canvas_init(void);
/** the handler of the open tool, NULL when none is: forgets the others */
void dt_app_canvas_set_tool(const dt_app_canvas_t *c);
gboolean dt_app_canvas_key(const guint keyval,
                           const gboolean down);
void dt_app_canvas_release_key(void);
/** ends the gestures that are still open, see settle() */
void dt_app_canvas_settle(void);
/** how many times a button was pressed over the photo, whoever used it */
int dt_app_canvas_presses(void);
/** where the developed photo is in the view */
gboolean dt_app_photo_shown(GdkRectangle *shown);

/** app_commands.c: the commands the frame does itself */
void dt_app_commands_init(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
