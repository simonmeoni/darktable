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
   5. the common look is in data/themes/app.css. The rules of one tool go in
      src/gui/app/versions/versions.css, that is found by itself and loaded
      after it: begin each rule with "#app .app-versions" (and give that class
      to the content; a menu is not in #app), use the colors app.css defines
      (@app_muted...). For bold text take DT_APP_TEXT_TITLE and the like: the
      weight depends on the font that was found (app_font.c).
   6. an icon of its own is a #define of the tool: any "icon" argument takes
      SVG path data, as those of app_icons.h.
   7. its keys are a table of the tool, see dt_app_key_t: they work, and are
      listed in the "Raccourcis" sheet, by themselves.

   src/gui/app/essai/ is a small tool that uses all of this. It is only there
   for the tests, with --conf app/essai=TRUE. */

/* ---- keys ---- */

/** one key of a tool. The table ends with a zeroed line. */
typedef struct dt_app_key_t
{
  /** "retouche/tache-suivante": a person can change the key with the conf
   *  app/keys/<id>; also for dt_app_command_run() */
  const char *id;
  /** as GTK writes it: "n", "<Shift>n", "<Primary>z" (Cmd on a Mac),
   *  "<Alt>c" (Option), "Return", "BackSpace", "slash", "Left", "space".
   *  A digit works without Shift on a French keyboard too. "space" is Space
   *  pressed and released: held, it moves the photo. */
  const char *key;
  /** its line in the list of shortcuts, in French. Lines of the same label
   *  and group are one line with several keys. NULL: not listed. */
  const char *label;
  /** the screen they are for, a heading in the list: "Masques". The lines of
   *  a group stay together, in the order of the first ones. */
  const char *group;
  /** TRUE: done. FALSE: not for me now, the next one with that key is asked.
   *  NULL for a line about the mouse: see shown */
  gboolean (*press)(void);
  /** for a key that acts while it is held: called when it goes up, or when
   *  the window loses the keyboard. The list then says "V maintenu". */
  void (*release)(void);
  gboolean repeat;     // press() again and again while it is down
  /** also when the tool is not open. Otherwise the same key may belong to
   *  several tools. */
  gboolean everywhere;
  /** what the list writes in place of the key: "Option + molette" */
  const char *shown;
} dt_app_key_t;

/* The open tool is asked first, then the keys marked everywhere, then those of
   the frame: G D E T M C, arrows, Z F H Y, 0 to 5, P X U, Cmd Z, Cmd Maj Z.
   Letters typed in a field never get here. */

/* ---- the photo as a place to click and draw ---- */

/* Two systems of coordinates:

   - x, y: pixels of the view, as cairo and GTK count them. 0, 0 is the top
     left corner of the area where the photo is shown, gray border included.
   - u, v: a place in the original photo, 0 to 1 over its width and over its
     height, BEFORE any distortion: 0, 0 is the first pixel of the file, and
     lens correction, rotation, perspective, crop and flip all come after. A
     point keeps its u, v whatever is done there, and those are the
     coordinates of the points of darktable's masks. They go under 0 and over
     1 out of the photo.

   A length (the radius of a circle...) is a fraction of the smallest side of
   the original, as in darktable's masks. */

typedef struct dt_app_pointer_t
{
  double x, y;
  float u, v;
  gboolean on_photo; // not on the border, nor on what the crop has cut
  int button;        // GDK_BUTTON_PRIMARY..., 0 when none is down
  int clicks;        // 1, 2 for a double click, 3: pressed() only
  double scroll;     // scrolled() only: 1.0 is one notch up, a trackpad gives fractions
  double pressure;   // of a pen, 0 to 1. 1 for a mouse
  gboolean shift, alt, command; // Maj, Option, Cmd (Ctrl elsewhere)
} dt_app_pointer_t;

typedef enum dt_app_key_state_t
{
  DT_APP_KEY_PRESSED = 0,
  DT_APP_KEY_REPEATED, // still down
  DT_APP_KEY_RELEASED, // also when the window loses the keyboard
} dt_app_key_state_t;

/** what the open photo tool hears. Every function may be NULL. Those that
 *  return a gboolean answer TRUE when the event is used: nobody else hears it,
 *  neither the handlers under this one nor darktable, so no pan, no zoom, no
 *  double click. While Space is held, the photo moves and nothing is heard. */
typedef struct dt_app_canvas_t
{
  /** a double click comes as clicks 1, released(), clicks 2, released() */
  gboolean (*pressed)(const dt_app_pointer_t *p);
  /** with the button down, only for the handler that used pressed(), wherever
   *  the pointer goes. Otherwise for every move over the photo. */
  gboolean (*moved)(const dt_app_pointer_t *p);
  /** always after a used pressed() */
  void (*released)(const dt_app_pointer_t *p);
  gboolean (*scrolled)(const dt_app_pointer_t *p);
  /** any key, before the tables of dt_app_key_t; keyval is lower case. p is
   *  where the pointer is. A used press is always followed by its release. */
  gboolean (*key)(const guint keyval,
                  const dt_app_key_state_t state,
                  const dt_app_pointer_t *p);
  void (*entered)(void);
  void (*left)(void);
  /** over the photo, in x, y. p is NULL when the pointer is elsewhere. Keep
   *  it quick: it is called for each redraw. */
  void (*draw)(cairo_t *cr,
               const int width,
               const int height,
               const dt_app_pointer_t *p);
  /** a CSS cursor name ("crosshair"), "none" for a cursor that draw() makes,
   *  NULL to leave the choice to the handler under this one */
  const char *(*cursor)(const dt_app_pointer_t *p);
  /** ends at once a gesture that is still open and records it: called before an
   *  undo, a redo, a sheet, and when the photo view is left. May be NULL. */
  void (*settle)(void);
} dt_app_canvas_t;

/** puts a handler above the one of the open tool, for a mode of it such as a
 *  review; it is asked first and drawn last. Taken away by pop, or by itself
 *  when the tool closes or the photo changes. c must stay valid until then. */
void dt_app_canvas_push(const dt_app_canvas_t *c);

/** takes away that handler and those pushed above it */
void dt_app_canvas_pop(const dt_app_canvas_t *c);

/** draw() and cursor() are to be called again */
void dt_app_canvas_redraw(void);

/** count pairs of x, y become u, v in place; FALSE (and nothing changed) when
 *  no photo is computed yet */
gboolean dt_app_view_to_photo(float *points,
                              const size_t count);

/** and the other way */
gboolean dt_app_photo_to_view(float *points,
                              const size_t count);

/** a length of the photo in pixels of the view, around the point u, v: the
 *  distortions may make it change from place to place */
float dt_app_length_to_view(const float u,
                            const float v,
                            const float length);

/* Everything here is for the GUI thread, but the functions that say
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
  /** the history of the photo is not the same any more, whoever changed it:
   *  this tool, another one, darktable, undo, redo. Called once for several
   *  changes in a row, for each photo tool already built, open or not. Not
   *  called for another photo: that is photo_changed(). */
  void (*history_changed)(void);
  /** the dot on the icon: was this tool used on this photo? Called often, on
   *  the GUI thread: look at the history in memory, not in the database.
   *  DT_APP_LEFT_BAR: is a filter on? The icon then stays lit. */
  gboolean (*used)(const dt_imgid_t imgid);
  /** Escape: leave a state inside the tool (a review, a drawing) and answer
   *  TRUE, or FALSE to let the app go back to the grid. The open photo tool is
   *  asked first, then the open ones at the left; in the grid, its panel. A
   *  darktable shape being drawn is canceled before that. */
  gboolean (*escape)(void);
  /** for tests: append "key":value pairs to the state, see app_probe.h */
  void (*describe)(GString *json);
  /** its keys: a static table */
  const dt_app_key_t *keys;
  /** photo tools: the mouse and the drawing on the photo while it is open */
  const dt_app_canvas_t *canvas;
} dt_app_tool_t;

/** t is copied, the strings are not. Order of the calls = order in the rail:
 *  it is set in app_tools.c. */
void dt_app_register_tool(const dt_app_tool_t *t);

/** a box with the margins of a panel, 8 px between the widgets */
GtkWidget *dt_app_pad_new(void);

/** what a tool that is not written yet shows: "À venir." */
GtkWidget *dt_app_soon_new(void);

/** does what the key of that id does; FALSE if nobody took it */
gboolean dt_app_command_run(const char *id);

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

/** darktable remembers for good that it could not read a photo: forgets it, and
 *  reads it again if its file is there. From any thread. */
void dt_app_photo_retry(const dt_imgid_t imgid);

/** a file or a folder that another program asks to open. TRUE if it is on the
 *  card of a camera: the import sheet opens on its folder instead, soon. The
 *  library would have a photo that goes with the card, and its .xmp on it. */
gboolean dt_app_import_from_card(const char *path);

/** the photo on screen, or the first selected one of the grid; NO_IMGID */
dt_imgid_t dt_app_photo(void);

/** the photos an action is for: the one on screen (the next one as soon as it
 *  is asked for, even if it is still being read), or all the selected ones of
 *  the grid. Free with g_list_free(). */
GList *dt_app_photos(void);

/** next (1) or previous (-1) photo; stops at both ends */
void dt_app_step_photo(const int step);

/** what follows "filename" where photos are sorted by it: photo_2 before
 *  photo_10 in the app, nothing in the interface of darktable */
const char *dt_app_name_order(void);

/** in the grid only: a row, a page, to an end. FALSE in the photo view.
 *  move: a dt_thumbtable_move_t (dtgtk/thumbtable.h) */
gboolean dt_app_grid_move(const int move);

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

/** the whole library, as "Toutes les photos" does, and the grid */
void dt_app_show_all_photos(void);

/** a filter of the app, one per name: "nom", "note"... property and text as
 *  in darktable's collections (dt_collection_properties_t). text NULL or ""
 *  removes it. Filters of the app replace those of advanced mode. */
void dt_app_filter_set(const char *name,
                       const int property,
                       const char *text);

/* ---- messages at the bottom of the photo ---- */

/* the functions that show one return its number, never 0, for
   dt_app_message_end() */

/** says what was just done; goes away by itself. From any thread. */
guint dt_app_toast(const char *text);

/** stays until its button or its cross is clicked, for "Original
 *  introuvable" + "Retrouver". attention: coral text. button may be NULL. */
guint dt_app_message(const char *text,
                     const gboolean attention,
                     const char *button,
                     dt_app_action_t action,
                     gpointer data);

/** the same in coral, in front of the sheet if one is open */
guint dt_app_question(const char *text,
                      const char *button,
                      dt_app_action_t action,
                      gpointer data);

/** takes a message back. Nothing if it was closed since, or id is 0. From any
 *  thread. */
void dt_app_message_end(const guint id);

/** FALSE once it was closed, by whoever did it */
gboolean dt_app_message_is_open(const guint id);

/** a failed computation: coral text, "Réessayer" if retry is given, and
 *  "Copier le détail" if detail is given */
guint dt_app_error(const char *text,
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

/** CSS rules for the font of the system; to free */
gchar *dt_app_font_css(void);

/** wraps the main window, once darktable's widgets are all made */
void dt_app_shell_init(void);

/** the darkroom has written its photo and asks for another one, that comes once
 *  the pipes are free */
void dt_app_shell_photo_asked(void);

/** it is about to forget it: what was done to it since is written too */
void dt_app_shell_photo_leaves(void);

/** a job is writing the settings of that photo: it is not to be read before the
 *  end. Any thread. */
gboolean dt_app_shell_photo_waits(const dt_imgid_t imgid);

/** the photo view has just read a photo, the same one again included: to call
 *  before anybody is told, and before any key can come */
void dt_app_shell_photo_read(void);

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
