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
#include "gui/gtk.h"

typedef struct _sheet_t
{
  dt_app_sheet_t def;
  GtkWidget *box, *title;
  GtkWidget *focus; // the last one inside, a weak pointer
} _sheet_t;

static GList *_sheets = NULL;
static _sheet_t *_open = NULL;
static GtkWidget *_layer = NULL, *_place = NULL, *_front = NULL;

static _sheet_t *_sheet(const char *id)
{
  for(const GList *l = _sheets; l; l = g_list_next(l))
  {
    _sheet_t *s = l->data;
    if(!g_strcmp0(s->def.id, id)) return s;
  }
  return NULL;
}

void dt_app_register_sheet(const dt_app_sheet_t *def)
{
  _sheet_t *s = g_new0(_sheet_t, 1);
  s->def = *def;
  _sheets = g_list_append(_sheets, s);
}

static void _close_clicked(gpointer data)
{
  dt_app_sheet_close();
}

static void _ensure_built(_sheet_t *s)
{
  if(s->box) return;
  s->title = dt_app_text_new(s->def.title, DT_APP_TEXT_NORMAL);
  dt_gui_add_class(s->title, "app-sheet-title");

  GtkWidget *body = dt_gui_vbox(s->def.build());
  dt_gui_add_class(body, "app-sheet-body");
  GtkWidget *scrolled = gtk_scrolled_window_new(NULL, NULL);
  gtk_widget_set_can_focus(scrolled, FALSE);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  // as high as its content, scrolling only when the window is too low
  gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scrolled), TRUE);
  gtk_container_add(GTK_CONTAINER(scrolled), body);

  GtkWidget *buttons = s->def.build_footer
    ? s->def.build_footer()
    : dt_app_row_new(dt_app_button_new("Fermer", _close_clicked, NULL), NULL);
  gtk_widget_set_halign(buttons, GTK_ALIGN_END);
  gtk_widget_set_hexpand(buttons, TRUE);
  GtkWidget *footer = dt_gui_hbox(buttons);
  dt_gui_add_class(footer, "app-sheet-footer");

  s->box = dt_gui_vbox(s->title, scrolled, footer);
  dt_gui_add_class(s->box, "app-sheet");
  gtk_widget_set_size_request(s->box, s->def.wide ? 840 : 520, -1);
  gchar *name = g_strdup_printf("app-sheet-%s", s->def.id);
  gtk_widget_set_name(s->box, name);
  g_free(name);
  gtk_widget_show_all(s->box);
  gtk_widget_set_no_show_all(s->box, TRUE);
  gtk_widget_hide(s->box);
  dt_gui_box_add(_place, s->box);
}

static void _remember_focus(_sheet_t *s,
                            GtkWidget *focus)
{
  if(focus == s->focus) return;
  if(s->focus) g_object_remove_weak_pointer(G_OBJECT(s->focus), (gpointer *)&s->focus);
  s->focus = focus;
  if(focus) g_object_add_weak_pointer(G_OBJECT(focus), (gpointer *)&s->focus);
}

void dt_app_sheet_keep_focus(void)
{
  if(!_open) return;
  GtkWindow *window = GTK_WINDOW(dt_ui_main_window(darktable.gui->ui));
  GtkWidget *focus = gtk_window_get_focus(window);
  if(!focus) return;
  if(gtk_widget_is_ancestor(focus, _open->box))
    _remember_focus(_open, focus);
  else
    gtk_window_set_focus(window, _open->focus);
}

void dt_app_sheet_open(const char *id,
                       gpointer data)
{
  _sheet_t *s = _sheet(id);
  if(!s || !_layer) return;
  if(_open) dt_app_sheet_close();
  // it may be about the photo as it is now
  dt_app_canvas_settle();
  _ensure_built(s);
  _open = s;
  gtk_widget_show(s->box);
  gtk_widget_show(_layer);
  dt_app_message_sheet_changed(TRUE);
  dt_app_release_focus();
  _remember_focus(s, NULL);
  if(s->def.opened) s->def.opened(data);
  dt_app_sheet_keep_focus();
  dt_app_refresh();
}

void dt_app_sheet_close(void)
{
  if(!_open) return;
  _sheet_t *s = _open;
  _open = NULL;
  dt_app_message_sheet_changed(FALSE);
  gtk_widget_hide(_layer);
  gtk_widget_hide(s->box);
  dt_app_release_focus();
  if(s->def.closed) s->def.closed();
  dt_app_refresh();
}

void dt_app_sheet_set_title(const char *id,
                            const char *title)
{
  _sheet_t *s = _sheet(id);
  if(!s) return;
  _ensure_built(s);
  gtk_label_set_text(GTK_LABEL(s->title), title);
}

const char *dt_app_sheet_current(void)
{
  return _open ? _open->def.id : NULL;
}

gboolean dt_app_sheet_tab(const gboolean backwards)
{
  if(!_open) return FALSE;
  const GtkDirectionType direction = backwards ? GTK_DIR_TAB_BACKWARD : GTK_DIR_TAB_FORWARD;
  if(!gtk_widget_child_focus(_open->box, direction))
  {
    // past the last one: round to the first
    gtk_window_set_focus(GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)), NULL);
    gtk_widget_child_focus(_open->box, direction);
  }
  gtk_window_set_focus_visible(GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)), TRUE);
  return TRUE;
}

static gboolean _is_inside(GtkWidget *widget,
                           const double x,
                           const double y)
{
  int wx = 0, wy = 0;
  gtk_widget_translate_coordinates(_layer, widget, x, y, &wx, &wy);
  return wx >= 0 && wy >= 0 && wx < gtk_widget_get_allocated_width(widget)
         && wy < gtk_widget_get_allocated_height(widget);
}

static void _layer_pressed(GtkGestureSingle *gesture,
                           const int n_press,
                           const double x,
                           const double y,
                           gpointer data)
{
  // claimed, inside or outside: nothing behind may hear it
  dt_gui_claim(gesture);
  if(_open && !_is_inside(_open->box, x, y) && !_is_inside(_front, x, y)) dt_app_sheet_close();
}

static gboolean _swallow_scroll(GtkWidget *widget,
                                GdkEvent *event,
                                gpointer data)
{
  return TRUE;
}

GtkWidget *dt_app_sheet_layer_new(void)
{
  _place = dt_gui_vbox();
  gtk_widget_set_halign(_place, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(_place, GTK_ALIGN_CENTER);
  gtk_widget_show(_place);
  _front = dt_app_message_front_new();
  GtkWidget *over = gtk_overlay_new();
  gtk_container_add(GTK_CONTAINER(over), _place);
  gtk_overlay_add_overlay(GTK_OVERLAY(over), _front);
  gtk_widget_show(over);

  // its own window, for nothing behind the sheet to be clicked or scrolled
  _layer = gtk_event_box_new();
  gtk_widget_set_name(_layer, "app-sheet-layer");
  gtk_widget_add_events(_layer, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK
                                | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
  gtk_container_add(GTK_CONTAINER(_layer), over);
  dt_gui_connect_click(_layer, _layer_pressed, NULL, NULL);
  g_signal_connect(_layer, "scroll-event", G_CALLBACK(_swallow_scroll), NULL);
  gtk_widget_set_no_show_all(_layer, TRUE);
  return _layer;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
