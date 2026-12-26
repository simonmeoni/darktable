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
#include "gui/app/app_widgets.h"
#include "gui/gtk.h"

G_BEGIN_DECLS

/* The frame of the app and what a tool needs from it.

   The frame is wrapped around darktable's own window content: a bar above, a
   rail of icons and a panel at each side, a bar below. The grid is
   darktable's lighttable, the photo view its darkroom. "Advanced mode" hides
   the frame and gives darktable's interface back as it is.

   How to write a tool, here "versions":

   1. everything goes in src/gui/app/versions/, its unit tests in
      src/tests/unittests/app/versions/test_*.c: new files are found by
      themselves, no CMakeLists.txt to edit, only src/ to include from
      ("gui/app/app_shell.h"). Headers are private to the directory.
   2. src/gui/app/versions/versions.c already exists. Its only public
      function, dt_app_versions_register(), is called once at startup and
      describes the tool with dt_app_register_tool().
   3. build() is called once, the first time the panel is opened, and its
      widget is kept until the app quits: that is how scroll and open sections
      stay from one photo to another. So build() must not read the photo;
      photo_changed() does.
   4. texts are French, written directly in the code. Pieces to build with are
      in app_widgets.h, a darktable module can be used through app_module.h.
   5. the look is in data/themes/app.css. A tool that needs a rule of its own
      adds it at the end of that file, prefixed with ".app-<id>".

   Everything here is for the GUI thread, but the functions that say
   otherwise. Slow work goes in a darktable job (dt_control_add_job()) with a
   dt_app_progress_start() message. */

/* ---- tools ---- */

typedef enum dt_app_place_t
{
  DT_APP_RIGHT = 0, // icon in the right rail, panel at the right, photo view
  DT_APP_RIGHT_END, // the same, icon at the bottom of the rail
  DT_APP_LEFT,      // icon in the left rail, panel at the left
  DT_APP_LEFT_BAR,  // icon in the left rail, a bar above the photos
  DT_APP_LEFT_SHEET,     // icon in the left rail, opens the sheet of the same id
  DT_APP_LEFT_SHEET_END, // the same, icon at the bottom of the rail
  DT_APP_GRID_PANEL,     // the panel at the right of the grid: no icon
} dt_app_place_t;

/** every function may be NULL */
typedef struct dt_app_tool_t
{
  const char *id;      // "versions": also its name for tests and conf keys
  const char *title;   // written at the top of its panel, NULL for none
  const char *tooltip; // "Retouche (T)"
  const char *icon;    // path of app_icons.h
  dt_app_place_t place;
  gboolean separator;  // a line in the rail before the icon

  /** the content of the panel, without its title and without scrolling:
   *  usually a dt_gui_vbox() of dt_app_pad_new() and dt_app_section_new() */
  GtkWidget *(*build)(void);

  /** the panel is now on screen and a photo is loaded (photo tools). Also
   *  called when the photo view comes back with this tool still open. */
  void (*opened)(void);
  /** called for every opened(), before the photo view is left */
  void (*closed)(void);
  /** another photo, or the same one after undo, redo or paste: read the
   *  values again. Called for each tool already built, open or not. For
   *  DT_APP_GRID_PANEL: the selection changed, imgid is the first one. */
  void (*photo_changed)(const dt_imgid_t imgid);
  /** the dot on the icon: was this tool used on this photo? Called often, on
   *  the GUI thread: look at the history in memory, not in the database.
   *  DT_APP_LEFT_BAR: is a filter on? The icon then stays lit. */
  gboolean (*used)(const dt_imgid_t imgid);
  /** Escape: leave a state inside the tool (a review, a drawing) and answer
   *  TRUE, or FALSE to let the app go back to the grid */
  gboolean (*escape)(void);
  /** for tests: append "key":value pairs to the state, see app_probe.h */
  void (*describe)(GString *json);
} dt_app_tool_t;

/** t is copied, the strings are not. Order of the calls = order in the rail:
 *  it is set in app_tools.c. */
void dt_app_register_tool(const dt_app_tool_t *t);

/** a box with the margins of a panel, 8 px between the widgets */
GtkWidget *dt_app_pad_new(void);

/** what a tool that is not written yet shows: "À venir." */
GtkWidget *dt_app_soon_new(void);

/** opens a tool, going to the photo view if it needs it */
void dt_app_tool_open(const char *id);

/** closes the panel on that side */
void dt_app_tool_close(const char *id);

/** is its panel on screen? */
gboolean dt_app_tool_is_open(const char *id);

/** the content made by build(), NULL if not built yet */
GtkWidget *dt_app_tool_widget(const char *id);

/* ---- sheets: modal windows inside the app ---- */

typedef struct dt_app_sheet_t
{
  const char *id;
  const char *title;
  gboolean wide; // 840 px instead of 520
  /** called once, the first time it is opened */
  GtkWidget *(*build)(void);
  /** the buttons at the bottom right, in a dt_app_row_new(); NULL: "Fermer" */
  GtkWidget *(*build_footer)(void);
  /** data is the one given to dt_app_sheet_open() */
  void (*opened)(gpointer data);
  void (*closed)(void);
} dt_app_sheet_t;

void dt_app_register_sheet(const dt_app_sheet_t *s);

/** one sheet at a time: the one already open is closed */
void dt_app_sheet_open(const char *id,
                       gpointer data);

/** also done by Escape and by a click outside */
void dt_app_sheet_close(void);

/** the title may tell what the sheet is about: "Exporter 24 photos" */
void dt_app_sheet_set_title(const char *id,
                            const char *title);

/** id of the open sheet, NULL if none */
const char *dt_app_sheet_current(void);

/* ---- the photo and the photos ---- */

typedef enum dt_app_view_t
{
  DT_APP_GRID = 0,
  DT_APP_PHOTO,
} dt_app_view_t;

dt_app_view_t dt_app_view(void);

/** to the photo: opens the first selected one. To the grid: same place. */
void dt_app_show(const dt_app_view_t view);

void dt_app_open_photo(const dt_imgid_t imgid);

/** the photo on screen, or the first selected one of the grid; NO_IMGID */
dt_imgid_t dt_app_photo(void);

/** the photos an action is for: the one on screen, or all the selected ones
 *  of the grid. Free with g_list_free(). */
GList *dt_app_photos(void);

/** next (1) or previous (-1) photo; stops at both ends */
void dt_app_step_photo(const int step);

/** full photo or 1:1 around the middle of the view */
void dt_app_set_detail(const gboolean detail);

gboolean dt_app_get_detail(void);

/** to call after a change the frame cannot know of: it looks again, a little
 *  later, at the dots of the icons, the stars and the undo buttons */
void dt_app_refresh(void);

/** calls photo_changed() of every built tool, a little later. The frame does
 *  it itself for another photo, for undo and for redo. */
void dt_app_photo_changed(void);

/* ---- filters of the grid ---- */

/** a filter of the app, one per name: "nom", "note"... property and text as
 *  in darktable's collections (dt_collection_properties_t). text NULL or ""
 *  removes it. Filters of the app replace those of advanced mode. */
void dt_app_filter_set(const char *name,
                       const int property,
                       const char *text);

/* ---- messages at the bottom of the photo ---- */

/** says what was just done; goes away by itself. From any thread. */
void dt_app_toast(const char *text);

/** stays until its button or its cross is clicked, for "Original
 *  introuvable" + "Retrouver". attention: coral text. button may be NULL. */
void dt_app_message(const char *text,
                    const gboolean attention,
                    const char *button,
                    dt_app_action_t action,
                    gpointer data);

/** a failed computation: coral text, "Réessayer" if retry is given, and
 *  "Copier le détail" if detail is given */
void dt_app_error(const char *text,
                  const char *detail,
                  dt_app_action_t retry,
                  gpointer data);

/** "Recherche des poussières…" with its progress and, if stop is given, an
 *  "Arrêter" button. stop runs on the GUI thread and only asks the work to
 *  end; the message leaves with dt_app_progress_end(). Returns its number.
 *  These three functions may be called from any thread. */
guint dt_app_progress_start(const char *text,
                            dt_app_action_t stop,
                            gpointer data);

/** 0 to 1, or negative when it is not known */
void dt_app_progress_set(const guint id,
                         const double fraction);

void dt_app_progress_end(const guint id);

/* ---- advanced mode ---- */

/** TRUE: darktable's interface, with a strip on top to come back. The choice
 *  is kept (conf app/advanced_mode). */
void dt_app_set_advanced(const gboolean advanced);

/* ---- for darktable's own files only ---- */

/** the app's frame is in use: not in advanced mode, not in a plug-in */
gboolean dt_app_shell_active(void);

/** wraps the main window, once darktable's widgets are all made */
void dt_app_shell_init(void);

/** which of darktable's panels may show inside the frame */
gboolean dt_app_shell_allows_panel(const int panel);

/** a key of the main window. TRUE: result is what the dispatcher returns. */
gboolean dt_app_shell_key(GtkWidget *window,
                          GdkEvent *event,
                          gboolean *result);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
