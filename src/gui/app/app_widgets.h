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

#include "gui/app/app_icons.h"
#include "gui/app/app_slider.h"

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* the pieces every panel of the app is made of. Their look is in
   data/themes/app.css, under the class names given here. All of them are
   returned already shown; the texts are French and shown as they are. */

/* ---- colors and icons ---- */

/** a color of data/themes/app.css (@define-color), so none is written twice:
 *  app_photo, app_panel, app_card, app_hover, app_rail, app_rail_fill,
 *  app_muted, app_text, app_active, app_attention, app_white. */
void dt_app_set_source_color(cairo_t *cr,
                             GtkWidget *widget,
                             const char *name,
                             const double alpha);

/** draws an icon of app_icons.h in a size x size box, in the current source */
void dt_app_icon_paint(cairo_t *cr,
                       const char *path,
                       const double x,
                       const double y,
                       const double size);

/** the icon as a widget, in the text color of what it is put in */
GtkWidget *dt_app_icon_new(const char *path,
                           const int size);

void dt_app_icon_set(GtkWidget *icon,
                     const char *path);

/* ---- text ---- */

typedef enum dt_app_text_t
{
  DT_APP_TEXT_NORMAL = 0,
  DT_APP_TEXT_MUTED,     // help and notes, #a6a6a6
  DT_APP_TEXT_TITLE,     // panel title, 15 px
  DT_APP_TEXT_SECTION,   // 14 px
  DT_APP_TEXT_ATTENTION, // coral: a result to compute again, an error
} dt_app_text_t;

/** wraps in the width of the panel */
GtkWidget *dt_app_text_new(const char *text,
                           const dt_app_text_t kind);

/* ---- buttons ---- */

/** handler of the buttons and of the menu rows */
typedef void (*dt_app_action_t)(gpointer data);

GtkWidget *dt_app_button_new(const char *label,
                             dt_app_action_t action,
                             gpointer data);

/** the one main button of a panel or of a sheet: light, dark text */
GtkWidget *dt_app_primary_button_new(const char *label,
                                     dt_app_action_t action,
                                     gpointer data);

/** tooltip is also the name read by a screen reader: always give one */
GtkWidget *dt_app_icon_button_new(const char *path,
                                  const char *tooltip,
                                  dt_app_action_t action,
                                  gpointer data);

/** the light "active" look of any of the buttons above */
void dt_app_button_set_active(GtkWidget *button,
                              const gboolean active);

gboolean dt_app_button_get_active(GtkWidget *button);

/** the small dot: this tool was used on this photo */
void dt_app_button_set_dot(GtkWidget *button,
                           const gboolean dot);

/** a row of buttons, 7 px between them; end the list with NULL */
GtkWidget *dt_app_row_new(GtkWidget *first, ...) G_GNUC_NULL_TERMINATED;

/* ---- choices ---- */

/** index is the choice just made; not called by the _set functions */
typedef void (*dt_app_choice_t)(const int index,
                                gpointer data);

/** two to four words in a dark capsule, one is active */
GtkWidget *dt_app_segmented_new(const char *const *labels,
                                const int n,
                                const int active,
                                dt_app_choice_t chosen,
                                gpointer data);

typedef struct dt_app_tile_t
{
  const char *icon;    // path of app_icons.h
  const char *label;
  const char *tooltip; // NULL: the label
} dt_app_tile_t;

/** the tool tiles, icon above its word, three in a row.
 *  active: -1 for none. */
GtkWidget *dt_app_tiles_new(const dt_app_tile_t *tiles,
                            const int n,
                            const int active,
                            dt_app_choice_t chosen,
                            gpointer data);

/** for both of the above */
void dt_app_choice_set(GtkWidget *choice,
                       const int index);

int dt_app_choice_get(GtkWidget *choice);

/** one of its buttons */
GtkWidget *dt_app_choice_button(GtkWidget *choice,
                                const int index);

/** a drop-down list */
GtkWidget *dt_app_list_new(const char *const *labels,
                           const int n,
                           const int active,
                           dt_app_choice_t chosen,
                           gpointer data);

void dt_app_list_set(GtkWidget *list,
                     const int index);

/** checked is TRUE or FALSE */
GtkWidget *dt_app_check_new(const char *label,
                            const gboolean checked,
                            dt_app_choice_t toggled,
                            gpointer data);

void dt_app_check_set(GtkWidget *check,
                      const gboolean checked);

/* ---- section ---- */

typedef enum dt_app_eye_t
{
  DT_APP_EYE_NONE = 0, // no eye on this section
  DT_APP_EYE_IDLE,     // nothing set in it: pale
  DT_APP_EYE_USED,     // something set, and shown on the photo
  DT_APP_EYE_OFF,      // something set, hidden for now
} dt_app_eye_t;

/** a title with a chevron over a body that folds. Put the content in
 *  dt_app_section_body(). Whether it is open is kept from one photo to
 *  another and from one run to another, under id ("reglages/lumiere"). */
GtkWidget *dt_app_section_new(const char *id,
                              const char *title,
                              const gboolean open_at_first);

GtkWidget *dt_app_section_body(GtkWidget *section);

void dt_app_section_set_open(GtkWidget *section,
                             const gboolean open);

gboolean dt_app_section_get_open(GtkWidget *section);

/** a click on the eye calls action; it is up to it to call
 *  dt_app_section_set_eye() again with what comes out */
void dt_app_section_connect_eye(GtkWidget *section,
                                dt_app_action_t action,
                                gpointer data);

void dt_app_section_set_eye(GtkWidget *section,
                            const dt_app_eye_t eye);

/* ---- card ---- */

/** a dark vertical box, for the thing one acts on. hot: coral outline, for
 *  the chosen spot or a result to compute again, and nothing else. */
GtkWidget *dt_app_card_new(void);

void dt_app_card_set_hot(GtkWidget *card,
                         const gboolean hot);

/* ---- context menu ---- */

typedef struct dt_app_menu_t dt_app_menu_t;

/** title may be NULL. The menu frees itself when it closes. */
dt_app_menu_t *dt_app_menu_new(const char *title);

/** note is the muted text at the right end, or NULL.
 *  action NULL: the row is shown but cannot be chosen. */
void dt_app_menu_add(dt_app_menu_t *menu,
                     const char *label,
                     const char *note,
                     dt_app_action_t action,
                     gpointer data);

void dt_app_menu_add_separator(dt_app_menu_t *menu);

/** opens at (x, y) of widget; a negative x means under the whole widget */
void dt_app_menu_popup(dt_app_menu_t *menu,
                       GtkWidget *widget,
                       const int x,
                       const int y);

/** calls handler on a right click (two finger or Control click on a Mac) and
 *  on the menu key. handler builds a menu and pops it up at (x, y). */
typedef void (*dt_app_menu_handler_t)(GtkWidget *widget,
                                      const int x,
                                      const int y,
                                      gpointer data);

void dt_app_connect_menu(GtkWidget *widget,
                         dt_app_menu_handler_t handler,
                         gpointer data);

/* ---- keyboard focus ---- */

/** gives the keyboard back to the photo, after typing in a field */
void dt_app_release_focus(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
