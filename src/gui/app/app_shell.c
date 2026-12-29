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
#include "common/undo.h"
#include "gui/app/app_commands.h"
#include "gui/app/app_probe.h"
#include "gui/app/export/export_job.h"
#include "bauhaus/bauhaus.h"
#include "common/collection.h"
#include "common/image_cache.h"
#include "control/conf.h"
#include "control/control.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "dtgtk/thumbtable.h"
#include "gui/gtk.h"
#include "views/view.h"

#define RAIL_WIDTH 48
#define LEFT_WIDTH 204
#define RIGHT_WIDTH 300
#define RIGHT_MIN 270
#define RIGHT_MAX 380
#define NARROW 1400
#define WINDOW_WIDTH 1180
#define WINDOW_HEIGHT 740

typedef struct _tool_t
{
  dt_app_tool_t def;
  GtkWidget *button; // in a rail, NULL for the grid panel
  GtkWidget *page;   // what the stack holds, made with content
  GtkWidget *content;
} _tool_t;

static struct
{
  gboolean ready;
  GtkWidget *window, *advanced_bar, *top, *bottom, *center, *messages;
  GtkWidget *left_rail, *left_panel, *left_stack, *left_bar;
  GtkWidget *right_rail, *right_panel, *right_stack, *header;
  GList *tools;           // _tool_t, in the order of the rails
  char *right, *left, *bar; // ids of the open ones, NULL when closed
  _tool_t *live;          // the photo tool between its opened() and closed()
  _tool_t *live_left, *live_bar;
  gboolean full, film;
  gboolean left_folded;   // closed by a right panel, for want of room
  gboolean narrow;
  int drag_x;             // from the pointer to the left edge of the right panel
  guint update_id;
  gboolean photo_changed;
  uint64_t history;       // the one the tools know of
  dt_imgid_t shown_photo;
  dt_app_view_t shown_view;
} _s;

/* ---- on or off ---- */

static gboolean _advanced(void)
{
  return dt_conf_get_bool("app/advanced_mode");
}

gboolean dt_app_shell_active(void)
{
  return darktable.gui && !dt_gimpmode() && !_advanced();
}

gboolean dt_app_shell_ready(void)
{
  return _s.ready;
}

/* ---- tools ---- */

// kept for the next start; "" for a closed panel
static void _keep_open(void)
{
  dt_conf_set_string("app/open_right", _s.right ? _s.right : "");
  // folded for want of room is not closed
  dt_conf_set_string("app/open_left", _s.left ? _s.left : _s.left_folded ? "albums" : "");
}

// under 1400 px a photo tool takes the room of the albums; they come back by
// themselves with that room, or with their icon
static void _make_room(void)
{
  const gboolean wanted = _s.narrow && _s.right && dt_app_view() == DT_APP_PHOTO;
  if(wanted && _s.left)
  {
    dt_app_tool_close(_s.left);
    _s.left_folded = TRUE;
    _keep_open();
  }
  else if(!wanted && _s.left_folded)
  {
    _s.left_folded = FALSE;
    if(!_s.left) dt_app_tool_open("albums");
  }
}

static _tool_t *_tool(const char *id)
{
  for(const GList *l = _s.tools; id && l; l = g_list_next(l))
  {
    _tool_t *t = l->data;
    if(!g_strcmp0(t->def.id, id)) return t;
  }
  return NULL;
}

static gboolean _is_right(const _tool_t *t)
{
  return t->def.place == DT_APP_RIGHT || t->def.place == DT_APP_RIGHT_END;
}

static gboolean _is_sheet(const _tool_t *t)
{
  return t->def.place == DT_APP_LEFT_SHEET || t->def.place == DT_APP_LEFT_SHEET_END;
}

static char **_open_slot(const _tool_t *t)
{
  return _is_right(t) ? &_s.right
    : t->def.place == DT_APP_LEFT ? &_s.left
    : t->def.place == DT_APP_LEFT_BAR ? &_s.bar : NULL;
}

static void _set_open(char **slot,
                      const char *id)
{
  g_free(*slot);
  *slot = g_strdup(id);
}

static void _open_as_before(char **slot,
                            const char *conf,
                            const char *first_time)
{
  const char *id = dt_conf_key_exists(conf) ? dt_conf_get_string_const(conf) : first_time;
  const _tool_t *t = _tool(id);
  _set_open(slot, t && _open_slot(t) == slot ? id : NULL);
}

void dt_app_register_tool(const dt_app_tool_t *def)
{
  _tool_t *t = g_new0(_tool_t, 1);
  t->def = *def;
  _s.tools = g_list_append(_s.tools, t);
  dt_app_command_register(t->def.keys, t->def.id);
}

GtkWidget *dt_app_pad_new(void)
{
  GtkWidget *pad = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  dt_gui_add_class(pad, "app-pad");
  gtk_widget_show(pad);
  return pad;
}

static void _ensure_built(_tool_t *t)
{
  if(t->content || !t->def.build) return;
  t->content = t->def.build();
  // it has never been told of the photo already there
  _s.photo_changed = TRUE;
  gtk_widget_show_all(t->content);

  if(t->def.place == DT_APP_LEFT_BAR)
  {
    dt_gui_box_add(_s.left_bar, t->content);
    t->page = t->content;
    return;
  }

  GtkWidget *box = dt_gui_vbox();
  if(t->def.title)
  {
    GtkWidget *title = dt_app_text_new(t->def.title, DT_APP_TEXT_TITLE);
    dt_gui_add_class(title, "app-panel-title");
    gchar *name = g_strdup_printf("app-title-%s", t->def.id);
    gtk_widget_set_name(title, name);
    g_free(name);
    dt_gui_box_add(box, title);
  }
  dt_gui_box_add(box, t->content);
  gtk_widget_show(box);

  // one scrolled window each: a panel comes back where it was left
  t->page = gtk_scrolled_window_new(NULL, NULL);
  // a wide module must not push the panel over the photo
  gtk_widget_set_can_focus(t->page, FALSE);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(t->page), GTK_POLICY_EXTERNAL,
                                 GTK_POLICY_AUTOMATIC);
  gtk_container_add(GTK_CONTAINER(t->page), box);
  gtk_widget_show_all(t->page);
  gtk_stack_add_named(GTK_STACK(t->def.place == DT_APP_LEFT ? _s.left_stack : _s.right_stack),
                      t->page, t->def.id);
}

GtkWidget *dt_app_tool_widget(const char *id)
{
  const _tool_t *t = _tool(id);
  return t ? t->content : NULL;
}

void dt_app_tool_open(const char *id)
{
  _tool_t *t = _tool(id);
  if(!t) return;
  if(_is_sheet(t))
  {
    dt_app_sheet_open(id, NULL);
    return;
  }
  char **slot = _open_slot(t);
  if(!slot) return;

  _set_open(slot, id);
  _keep_open();
  if(slot == &_s.right)
  {
    _s.full = FALSE;
    if(dt_app_view() == DT_APP_GRID)
      dt_app_show(DT_APP_PHOTO);
    else
      _make_room();
  }
  dt_app_shell_queue();
}

void dt_app_tool_close(const char *id)
{
  const _tool_t *t = _tool(id);
  char **slot = t ? _open_slot(t) : NULL;
  if(!slot || g_strcmp0(*slot, id)) return;
  _set_open(slot, NULL);
  if(slot == &_s.left) _s.left_folded = FALSE;
  _keep_open();
  dt_app_shell_queue();
}

gboolean dt_app_tool_is_open(const char *id)
{
  const _tool_t *t = _tool(id);
  if(!t) return FALSE;
  if(_is_sheet(t)) return !g_strcmp0(dt_app_sheet_current(), id);
  char **slot = _open_slot(t);
  if(!slot || g_strcmp0(*slot, id) || !dt_app_shell_active()) return FALSE;
  return !_is_right(t) || dt_app_view() == DT_APP_PHOTO;
}

static void _rail_clicked(gpointer data)
{
  const _tool_t *t = data;
  if(!_is_sheet(t) && dt_app_tool_is_open(t->def.id))
    dt_app_tool_close(t->def.id);
  else
    dt_app_tool_open(t->def.id);
}

/* ---- from state to window ---- */

// ends the old one before starting the new one: both may want the same module
static void _switch_live(_tool_t **live,
                         _tool_t *next)
{
  if(*live == next) return;
  _tool_t *old = *live;
  *live = next;
  // the modes of the tool end before it does
  if(live == &_s.live) dt_app_canvas_set_tool(NULL);
  if(old && old->def.closed) old->def.closed();
  if(live == &_s.live && next) dt_app_canvas_set_tool(next->def.canvas);
  if(next && next->def.opened) next->def.opened();
}

void dt_app_shell_leave_photo(void)
{
  _switch_live(&_s.live, NULL);
}

static void _show_right(const gboolean photo)
{
  _tool_t *t = NULL;
  if(photo)
    t = _tool(_s.right);
  else
    for(const GList *l = _s.tools; l && !t; l = g_list_next(l))
      if(((_tool_t *)l->data)->def.place == DT_APP_GRID_PANEL) t = l->data;

  if(t)
  {
    _ensure_built(t);
    if(t->page) gtk_stack_set_visible_child(GTK_STACK(_s.right_stack), t->page);
  }
  gtk_widget_set_visible(_s.header, photo);
  gtk_widget_set_visible(_s.right_panel, t && !_s.full);
}

static void _update_photo(const dt_imgid_t imgid)
{
  const gboolean photo = dt_app_view() == DT_APP_PHOTO;
  for(const GList *l = _s.tools; l; l = g_list_next(l))
  {
    const _tool_t *t = l->data;
    if(!t->content || !t->def.photo_changed) continue;
    if(t->def.place == DT_APP_GRID_PANEL ? !photo : !_is_right(t) || photo)
      t->def.photo_changed(imgid);
  }
}

// after the photo itself was looked at
static void _update_history(const gboolean same_photo)
{
  const uint64_t history = dt_app_history_hash();
  if(history == _s.history) return;
  _s.history = history;
  if(!same_photo || !history) return;
  for(const GList *l = _s.tools; l; l = g_list_next(l))
  {
    const _tool_t *t = l->data;
    if(t->content && _is_right(t) && t->def.history_changed) t->def.history_changed();
  }
}

// the file on screen, or nothing: the name of the app is in the menu bar
static void _update_title(const dt_imgid_t imgid)
{
  gchar *name = NULL;
  if(_advanced())
    name = g_strdup("darktable");
  else if(dt_is_valid_imgid(imgid))
  {
    const dt_image_t *image = dt_image_cache_get(imgid, 'r');
    if(image) name = g_strdup(image->filename);
    dt_image_cache_read_release(image);
  }
  const char *shown = gtk_window_get_title(GTK_WINDOW(_s.window));
  if(g_strcmp0(shown, name ? name : ""))
    gtk_window_set_title(GTK_WINDOW(_s.window), name ? name : "");
  g_free(name);
}

static gboolean _update(gpointer data)
{
  _s.update_id = 0;
  const dt_view_t *view = dt_view_manager_get_current_view(darktable.view_manager);
  if(!view) return G_SOURCE_REMOVE; // quitting

  const gboolean active = dt_app_shell_active();
  const gboolean chrome = active && !_s.full;
  const gboolean photo = dt_app_in_darkroom();
  const gboolean known = photo || dt_app_view() == DT_APP_GRID;

  _update_title(photo ? dt_app_photo() : NO_IMGID);
  gtk_widget_set_visible(_s.advanced_bar, !active);
  gtk_widget_set_visible(_s.top, chrome);
  gtk_widget_set_visible(_s.bottom, chrome);
  gtk_widget_set_visible(_s.left_rail, chrome);
  gtk_widget_set_visible(_s.right_rail, chrome);
  if(!active)
  {
    gtk_widget_hide(_s.left_panel);
    gtk_widget_hide(_s.left_bar);
    gtk_widget_hide(_s.right_panel);
    _switch_live(&_s.live, NULL);
    _switch_live(&_s.live_left, NULL);
    _switch_live(&_s.live_bar, NULL);
    return G_SOURCE_REMOVE;
  }

  _tool_t *left = _tool(_s.left);
  if(left)
  {
    _ensure_built(left);
    if(left->page) gtk_stack_set_visible_child(GTK_STACK(_s.left_stack), left->page);
  }
  gtk_widget_set_visible(_s.left_panel, chrome && left);

  _tool_t *bar = _tool(_s.bar);
  if(bar) _ensure_built(bar);
  gtk_widget_set_visible(_s.left_bar, chrome && bar);

  if(known) _show_right(photo);

  const gboolean film = photo && chrome && _s.film;
  if(film != dt_ui_panel_visible(darktable.gui->ui, DT_UI_PANEL_BOTTOM))
    dt_ui_panel_show(darktable.gui->ui, DT_UI_PANEL_BOTTOM, film, FALSE);

  const int film_height =
    film ? dt_ui_panel_get_size(darktable.gui->ui, DT_UI_PANEL_BOTTOM) : 0;
  gtk_widget_set_margin_bottom(_s.messages, film_height + 12);

  const dt_imgid_t imgid = dt_app_photo();
  const gboolean same_photo = imgid == _s.shown_photo && _s.shown_view == DT_APP_PHOTO;
  if(_s.photo_changed || imgid != _s.shown_photo || dt_app_view() != _s.shown_view)
  {
    _s.photo_changed = FALSE;
    _s.shown_photo = imgid;
    _s.shown_view = dt_app_view();
    _update_photo(imgid);
    dt_app_header_update();
  }

  _switch_live(&_s.live_left, left);
  _switch_live(&_s.live_bar, bar);
  _switch_live(&_s.live, photo ? _tool(_s.right) : NULL);
  _update_history(photo && same_photo);
  dt_app_empty_update();

  for(const GList *l = _s.tools; l; l = g_list_next(l))
  {
    const _tool_t *t = l->data;
    if(!t->button) continue;
    const gboolean used = t->def.used && (photo || !_is_right(t)) && t->def.used(imgid);
    const gboolean lit = t->def.place == DT_APP_LEFT_BAR && used;
    dt_app_button_set_active(t->button, dt_app_tool_is_open(t->def.id) || lit);
    dt_app_button_set_dot(t->button, used && !lit);
  }
  dt_app_bars_update();
  return G_SOURCE_REMOVE;
}

void dt_app_shell_queue(void)
{
  // after darktable's own handlers of the same event, before the next drawing
  if(_s.ready && !_s.update_id)
    _s.update_id = g_idle_add_full(G_PRIORITY_HIGH_IDLE, _update, NULL, NULL);
}

void dt_app_refresh(void)
{
  dt_app_shell_queue();
}

void dt_app_photo_changed(void)
{
  _s.photo_changed = TRUE;
  dt_app_shell_queue();
}

void dt_app_shell_set_full(const gboolean full)
{
  _s.full = full;
  dt_app_shell_queue();
}

gboolean dt_app_shell_get_full(void)
{
  return _s.full;
}

void dt_app_shell_set_film(const gboolean film)
{
  _s.film = film;
  dt_conf_set_bool("app/film_strip", film);
  dt_app_shell_queue();
}

gboolean dt_app_shell_get_film(void)
{
  return _s.film;
}

static gboolean _escapes(const _tool_t *t)
{
  return t && t->content && t->def.escape && t->def.escape();
}

gboolean dt_app_shell_escape(void)
{
  if(dt_app_shape_cancel() || _escapes(_s.live) || _escapes(_s.live_bar)
     || _escapes(_s.live_left))
    return TRUE;
  // in the middle of a gesture, even one that Escape has just ended, nobody
  // means to leave
  if(darktable.control->button_down) return TRUE;
  if(dt_app_view() == DT_APP_GRID)
    for(const GList *l = _s.tools; l; l = g_list_next(l))
    {
      const _tool_t *t = l->data;
      if(t->def.place == DT_APP_GRID_PANEL && _escapes(t)) return TRUE;
    }
  if(_s.full)
  {
    dt_app_shell_set_full(FALSE);
    return TRUE;
  }
  if(dt_app_view() == DT_APP_PHOTO)
  {
    dt_app_show(DT_APP_GRID);
    return TRUE;
  }
  return FALSE;
}

/* ---- what darktable tells ---- */

static dt_imgid_t _opened = NO_IMGID;

static void _view_changed(gpointer instance,
                          dt_view_t *old_view,
                          dt_view_t *new_view,
                          gpointer data)
{
  // the modules are gone with the photo view: this one would be drawn at the
  // next visit, and crash, before the photo is computed (views/darkroom.c)
  if(darktable.develop && dt_app_view() == DT_APP_GRID) darktable.develop->cropping.exposer = NULL;
  if(dt_app_view() == DT_APP_GRID) _opened = NO_IMGID;
  if(dt_app_shell_active() && dt_app_view() == DT_APP_GRID) dt_app_grid_restore();
  _make_room();
  dt_app_photo_changed();
}

void dt_app_shell_photo_read(void)
{
  // the modules are not the same ones any more, even for the same photo
  _opened = NO_IMGID;
  // darktable records the settings it gives to a photo it opens as a step:
  // nobody asked for it, and undoing it would take all of them away
  if(dt_app_shell_active()) dt_undo_clear(darktable.undo, DT_UNDO_HISTORY);
  // keys and clicks that came during the reading pass before _update(): with
  // the values of the photo before, what they set would be refused and lost
  const _tool_t *settings = _tool("reglages");
  if(settings && settings->content && dt_app_in_darkroom())
    settings->def.photo_changed(darktable.develop->image_storage.id);
  // the values alone: the focus of its module waits for _update()
  if(_s.live && !strcmp(_s.live->def.id, "recadrer") && dt_app_in_darkroom())
    _s.live->def.history_changed();
}

static void _image_changed(gpointer instance,
                           gpointer data)
{
  // darktable also says so when only the size of the photo changed, by a crop
  // for instance (common/image.c, dt_image_update_final_size())
  const dt_imgid_t imgid = darktable.develop->image_storage.id;
  if(imgid == _opened) return;
  _opened = imgid;
  // the modules of the photo are not the same ones any more
  _switch_live(&_s.live, NULL);
  dt_app_photo_changed();
}

static void _photo_computed(gpointer instance,
                            gpointer data)
{
  dt_app_center_photo();
}

static void _something_changed(gpointer instance,
                               gpointer data)
{
  dt_app_refresh();
}

static void _selection_changed(gpointer instance,
                               gpointer data)
{
  dt_app_photo_changed();
}

static void _collection_changed(gpointer instance,
                                const dt_collection_change_t change,
                                const dt_collection_properties_t property,
                                gpointer imgs,
                                const int next,
                                gpointer data)
{
  dt_app_refresh();
}

static void _info_changed(gpointer instance,
                          gpointer imgs,
                          gpointer data)
{
  dt_app_refresh();
}

/* ---- advanced mode ---- */

gboolean dt_app_shell_allows_panel(const int panel)
{
  return !dt_app_shell_active()
         || (panel == DT_UI_PANEL_BOTTOM && _s.film && !_s.full && dt_app_in_darkroom());
}

void dt_app_set_advanced(const gboolean advanced)
{
  if(!_s.ready || advanced == _advanced()) return;
  dt_app_sheet_close();
  // while the frame still answers: tools give the modules back
  _switch_live(&_s.live, NULL);
  _s.full = FALSE;
  dt_conf_set_bool("app/advanced_mode", advanced);

  gchar *theme = dt_conf_get_string("ui_last/theme");
  dt_gui_load_theme(theme);
  g_free(theme);
  dt_bauhaus_load_theme();
  dt_gui_apply_theme();
  if(!advanced) dt_app_filter_set(NULL, 0, NULL);
  dt_ui_restore_panels(darktable.gui->ui);
  dt_thumbtable_full_redraw(dt_ui_thumbtable(darktable.gui->ui), TRUE);
  dt_control_queue_redraw();
  dt_app_photo_changed();
}

static void _leave_advanced(gpointer data)
{
  dt_app_set_advanced(FALSE);
}

static GtkWidget *_advanced_bar_new(void)
{
  GtkWidget *bar = dt_gui_hbox();
  gtk_widget_set_name(bar, "app-advanced-bar");
  GtkWidget *back = dt_app_primary_button_new("Revenir à l’app", _leave_advanced, NULL);
  gtk_widget_set_name(back, "app-leave-advanced");
  GtkWidget *text = dt_app_text_new("Mode avancé : l’interface de darktable",
                                    DT_APP_TEXT_NORMAL);
  // not in app.css, that is not used in this mode
  gtk_widget_set_margin_start(text, 14);
  gtk_widget_set_margin_end(back, 14);
  gtk_widget_set_margin_top(back, 4);
  gtk_widget_set_margin_bottom(back, 4);
  dt_gui_box_add(bar, text, back);
  gtk_widget_set_no_show_all(bar, TRUE);
  return bar;
}

/* ---- keyboard ---- */

gboolean dt_app_shell_key(GtkWidget *window,
                          GdkEvent *event,
                          gboolean *result)
{
  const GdkEventType type = gdk_event_get_event_type(event);
  guint keyval = 0;
  // the keyboard repeats a key held down: what Escape has just ended is not
  // what is under it. Also when it began in another window, that it closed
  static gboolean escape_down = FALSE;
  gboolean repeated = FALSE;
  if((type == GDK_KEY_PRESS || type == GDK_KEY_RELEASE) && gdk_event_get_keyval(event, &keyval)
     && keyval == GDK_KEY_Escape)
  {
    repeated = escape_down && type == GDK_KEY_PRESS;
    escape_down = type == GDK_KEY_PRESS;
  }

  if(!_s.ready || window != _s.window || !dt_app_shell_active()) return FALSE;

  if(type == GDK_FOCUS_CHANGE && !event->focus_change.in)
  {
    escape_down = FALSE;
    dt_app_canvas_release_key();
    dt_app_command_release_all();
  }
  if(type != GDK_KEY_PRESS && type != GDK_KEY_RELEASE) return FALSE;

  // from here on darktable's shortcuts are out of the way
  *result = TRUE;
  if(repeated) return TRUE;

  // before the grab: darktable takes one itself while a command makes it busy
  if(dt_app_command_wait(event)) return TRUE;

  // an open menu or list reads the keyboard itself
  GtkWidget *grab = gtk_grab_get_current();
  if(grab && grab != window)
  {
    *result = FALSE;
    return TRUE;
  }

  if(type == GDK_KEY_PRESS && dt_modifier_is(event->key.state, GDK_CONTROL_MASK)
     && gdk_keyval_to_lower(keyval) == GDK_KEY_q)
  {
    if(dt_app_export_may_quit()) dt_control_quit();
    return TRUE;
  }
  dt_app_sheet_keep_focus();
  GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(window));

  // the end of what was begun, wherever the focus went since
  if(type == GDK_KEY_RELEASE
     && (dt_app_canvas_key(keyval, FALSE) || dt_app_command_key(&event->key)))
    return TRUE;

  if(keyval == GDK_KEY_Tab || keyval == GDK_KEY_ISO_Left_Tab || keyval == GDK_KEY_KP_Tab)
  {
    // GTK moves the focus; inside a sheet it must not walk behind it
    *result = type == GDK_KEY_PRESS && dt_app_sheet_tab(keyval == GDK_KEY_ISO_Left_Tab);
    return TRUE;
  }

  if(focus && gtk_widget_get_realized(focus))
  {
    if(dt_gui_osx_edit_command(focus, event)) return TRUE;
    if(gtk_widget_event(focus, event)) return TRUE;
    // GTK leaves these to the window, whose own keys are not reached from here
    if(GTK_IS_BUTTON(focus) && (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter
                                || keyval == GDK_KEY_space))
    {
      if(type == GDK_KEY_PRESS) gtk_widget_activate(focus);
      return TRUE;
    }
    if(GTK_IS_EDITABLE(focus) || GTK_IS_TEXT_VIEW(focus))
    {
      if(type == GDK_KEY_PRESS && keyval == GDK_KEY_Escape) dt_app_release_focus();
      return TRUE;
    }
  }

  if(dt_app_sheet_current())
  {
    if(type == GDK_KEY_PRESS && keyval == GDK_KEY_Escape) dt_app_sheet_close();
    return TRUE;
  }

  if(type == GDK_KEY_PRESS && dt_app_canvas_key(keyval, TRUE)) return TRUE;
  if(type == GDK_KEY_PRESS && dt_app_command_key(&event->key)) return TRUE;
  if(type == GDK_KEY_PRESS && keyval == GDK_KEY_Escape) dt_app_shell_escape();
  return TRUE;
}

/* ---- sizes ---- */

static void _window_allocated(GtkWidget *widget,
                              GdkRectangle *allocation,
                              gpointer data)
{
  const gboolean narrow = allocation->width < NARROW;
  if(narrow == _s.narrow) return;
  _s.narrow = narrow;
  _make_room();
}

static int _right_width(void)
{
  const int width = dt_conf_get_int("app/right_width");
  return width ? CLAMP(width, RIGHT_MIN, RIGHT_MAX) : RIGHT_WIDTH;
}

// in the main window: the handle moves with the panel, and what the gesture
// tells is counted from the handle
static int _pointer_x(GtkGestureDrag *gesture)
{
  int x = 0;
  gdk_window_get_device_position(gtk_widget_get_window(_s.window),
                                 gtk_gesture_get_device(GTK_GESTURE(gesture)), &x, NULL, NULL);
  return x;
}

static void _handle_drag_begin(GtkGestureDrag *gesture,
                               const double x,
                               const double y,
                               gpointer data)
{
  dt_gui_claim(gesture);
  int left = 0;
  gtk_widget_translate_coordinates(_s.right_panel, _s.window, 0, 0, &left, NULL);
  _s.drag_x = left - _pointer_x(gesture);
}

static void _handle_drag_update(GtkGestureDrag *gesture,
                                const double dx,
                                const double dy,
                                gpointer data)
{
  const int right = gtk_widget_get_allocated_width(_s.window) - RAIL_WIDTH;
  const int width = CLAMP(right - _pointer_x(gesture) - _s.drag_x, RIGHT_MIN, RIGHT_MAX);
  dt_conf_set_int("app/right_width", width);
  gtk_widget_set_size_request(_s.right_panel, width, -1);
}

static void _handle_enter(GtkEventControllerMotion *controller,
                          const double x,
                          const double y,
                          gpointer data)
{
  dt_gui_cursor_set(dt_gui_get_widget(controller), "col-resize", G_STRFUNC);
}

static void _handle_leave(GtkEventControllerMotion *controller,
                          gpointer data)
{
  dt_gui_cursor_set(dt_gui_get_widget(controller), "default", G_STRFUNC);
}

/* ---- building ---- */

// darktable shows all of the window at once at the end of its start. What the
// frame hides must be hidden again before the window comes on screen: its
// smallest size is taken from what is visible then.
static void _shown(GtkWidget *widget,
                   gpointer data)
{
  // the first view may come after the window: it restores them itself
  if(dt_app_shell_active() && dt_view_manager_get_current_view(darktable.view_manager))
    dt_ui_restore_panels(darktable.gui->ui);
  _update(NULL);
}

static GtkWidget *_rail_new(const gboolean right,
                            const char *name)
{
  GtkWidget *rail = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_name(rail, name);
  gtk_widget_set_size_request(rail, RAIL_WIDTH, -1);
  dt_gui_add_class(rail, "app-rail-bar");
  GList *at_end = NULL;

  for(const GList *l = _s.tools; l; l = g_list_next(l))
  {
    _tool_t *t = l->data;
    if(t->def.place == DT_APP_GRID_PANEL || _is_right(t) != right) continue;
    t->button = dt_app_icon_button_new(t->def.icon, t->def.tooltip, _rail_clicked, t);
    dt_app_command_tooltip(t->button, t->def.id);
    gtk_widget_set_halign(t->button, GTK_ALIGN_CENTER);
    dt_gui_add_class(t->button, "app-rail-button");
    gchar *button_name = g_strdup_printf("app-tool-%s", t->def.id);
    gtk_widget_set_name(t->button, button_name);
    g_free(button_name);

    if(t->def.place == DT_APP_RIGHT_END || t->def.place == DT_APP_LEFT_SHEET_END)
    {
      at_end = g_list_prepend(at_end, t->button);
      continue;
    }
    if(t->def.separator)
    {
      GtkWidget *line = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
      dt_gui_add_class(line, "app-rail-line");
      gtk_widget_set_halign(line, GTK_ALIGN_CENTER);
      dt_gui_box_add(rail, line);
    }
    dt_gui_box_add(rail, t->button);
  }

  for(const GList *l = at_end; l; l = g_list_next(l))
    gtk_box_pack_end(GTK_BOX(rail), l->data, FALSE, FALSE, 0);
  g_list_free(at_end);
  return rail;
}

static GtkWidget *_stack_new(void)
{
  GtkWidget *stack = gtk_stack_new();
  // the widest of the hidden panels must not set the width of the open one
  gtk_stack_set_homogeneous(GTK_STACK(stack), FALSE);
  gtk_widget_set_vexpand(stack, TRUE);
  return stack;
}

static GtkWidget *_right_panel_new(void)
{
  _s.header = dt_app_header_new();
  gtk_widget_set_no_show_all(_s.header, TRUE);
  _s.right_stack = _stack_new();
  GtkWidget *box = dt_gui_vbox(_s.header, _s.right_stack);
  dt_gui_add_class(box, "app-panel");
  dt_gui_add_class(box, "app-right");

  GtkWidget *over = gtk_overlay_new();
  gtk_widget_set_name(over, "app-zone-right");
  gtk_container_add(GTK_CONTAINER(over), box);
  GtkWidget *handle = gtk_event_box_new();
  gtk_event_box_set_visible_window(GTK_EVENT_BOX(handle), FALSE);
  gtk_widget_set_name(handle, "app-right-handle");
  gtk_widget_set_size_request(handle, 6, -1);
  gtk_widget_set_halign(handle, GTK_ALIGN_START);
  gtk_widget_add_events(handle, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK
                                | GDK_BUTTON_MOTION_MASK);
  dt_gui_connect_drag(handle, _handle_drag_begin, NULL, _handle_drag_update, NULL);
  dt_gui_connect_motion(handle, NULL, _handle_enter, _handle_leave, NULL);
  gtk_overlay_add_overlay(GTK_OVERLAY(over), handle);
  gtk_widget_set_size_request(over, _right_width(), -1);
  // what is inside may expand, the panel may not
  gtk_widget_set_hexpand(over, FALSE);
  return over;
}

static void _set_minimum_size(void)
{
  // a screen smaller than the smallest window must still show all of it
  GdkRectangle area = { 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT };
  GdkMonitor *monitor = gdk_display_get_monitor(gdk_display_get_default(), 0);
  if(monitor) gdk_monitor_get_workarea(monitor, &area);
  const GdkGeometry geometry = { .min_width = MIN(WINDOW_WIDTH, area.width),
                                 .min_height = MIN(WINDOW_HEIGHT, area.height) };
  gtk_window_set_geometry_hints(GTK_WINDOW(_s.window), NULL,
                                (GdkGeometry *)&geometry, GDK_HINT_MIN_SIZE);
}

void dt_app_shell_init(void)
{
  if(dt_gimpmode()) return;

  dt_app_backup_library();
  _s.window = dt_ui_main_window(darktable.gui->ui);
  _s.film = !dt_conf_key_exists("app/film_strip") || dt_conf_get_bool("app/film_strip");
  _s.shown_photo = NO_IMGID;
  dt_app_photo_init();
  dt_app_commands_init();
  dt_app_register_all();
  // the search field starts empty: so must the filters
  if(!_advanced()) dt_app_filter_set(NULL, 0, NULL);
  dt_app_canvas_init();
  _open_as_before(&_s.left, "app/open_left", "albums");
  _open_as_before(&_s.right, "app/open_right", "retouche");

  GtkWidget *darktable_box = gtk_bin_get_child(GTK_BIN(_s.window));
  g_object_ref(darktable_box);
  gtk_container_remove(GTK_CONTAINER(_s.window), darktable_box);

  _s.advanced_bar = _advanced_bar_new();
  _s.top = dt_app_top_bar_new();
  gtk_widget_set_name(_s.top, "app-zone-top");

  _s.left_rail = _rail_new(FALSE, "app-zone-left-rail");
  _s.left_stack = _stack_new();
  _s.left_panel = dt_gui_hbox(_s.left_stack);
  gtk_widget_set_name(_s.left_panel, "app-zone-left");
  gtk_widget_set_size_request(_s.left_panel, LEFT_WIDTH, -1);
  gtk_widget_set_hexpand(_s.left_panel, FALSE);
  dt_gui_add_class(_s.left_panel, "app-panel");
  dt_gui_add_class(_s.left_panel, "app-left");

  _s.left_bar = dt_gui_vbox();
  gtk_widget_set_name(_s.left_bar, "app-zone-bar");
  _s.bottom = dt_app_bottom_bar_new();
  gtk_widget_set_name(_s.bottom, "app-zone-bottom");
  _s.center = dt_gui_vbox(_s.left_bar);
  // the messages sit over the photo, not over the panels
  GtkWidget *stage = gtk_overlay_new();
  gtk_container_add(GTK_CONTAINER(stage), darktable_box);
  gtk_overlay_add_overlay(GTK_OVERLAY(stage), dt_app_empty_new());
  _s.messages = dt_app_message_layer_new();
  gtk_overlay_add_overlay(GTK_OVERLAY(stage), _s.messages);
  gtk_overlay_set_overlay_pass_through(GTK_OVERLAY(stage), _s.messages, TRUE);
  gtk_box_pack_start(GTK_BOX(_s.center), stage, TRUE, TRUE, 0);
  dt_gui_box_add(_s.center, _s.bottom);
  gtk_widget_set_name(_s.center, "app-zone-center");
  gtk_widget_set_hexpand(_s.center, TRUE);
  g_object_unref(darktable_box);

  _s.right_panel = _right_panel_new();
  _s.right_rail = _rail_new(TRUE, "app-zone-right-rail");

  GtkWidget *middle = dt_gui_hbox(_s.left_rail, _s.left_panel, _s.center,
                                  _s.right_panel, _s.right_rail);
  gtk_widget_set_vexpand(middle, TRUE);

  GtkWidget *over = gtk_overlay_new();
  gtk_widget_set_name(over, "app");
  gtk_container_add(GTK_CONTAINER(over), dt_gui_vbox(_s.advanced_bar, _s.top, middle));
  gtk_overlay_add_overlay(GTK_OVERLAY(over), dt_app_sheet_layer_new());
  gtk_container_add(GTK_CONTAINER(_s.window), over);

  gtk_widget_show_all(over);
  GtkWidget *parts[] = { _s.top, _s.bottom, _s.left_rail, _s.left_panel, _s.left_bar,
                         _s.right_panel, _s.right_rail };
  for(int i = 0; i < G_N_ELEMENTS(parts); i++) gtk_widget_set_no_show_all(parts[i], TRUE);

  gtk_widget_hide(over);
  g_signal_connect(over, "show", G_CALLBACK(_shown), NULL);
  g_signal_connect(over, "size-allocate", G_CALLBACK(_window_allocated), NULL);
  _set_minimum_size();

  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_VIEWMANAGER_VIEW_CHANGED, _view_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_IMAGE_CHANGED, _image_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_HISTORY_CHANGE, _something_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_UI_PIPE_FINISHED, _photo_computed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_PREVIEW_PIPE_FINISHED, _photo_computed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_MODULE_REMOVE, _something_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_MODULE_MOVED, _something_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_HISTORY_INVALIDATED, _something_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_CONTROL_NAVIGATION_REDRAW, _something_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_SELECTION_CHANGED, _selection_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_COLLECTION_CHANGED, _collection_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_IMAGE_INFO_CHANGED, _info_changed, NULL);

  _s.ready = TRUE;
  dt_app_photo_changed();
  dt_app_probe_start();
}

/* ---- for tests ---- */

static void _describe_zone(GString *json,
                           const char *name,
                           GtkWidget *widget)
{
  GtkAllocation a = { 0 };
  if(widget && gtk_widget_get_mapped(widget))
  {
    a.width = gtk_widget_get_allocated_width(widget);
    a.height = gtk_widget_get_allocated_height(widget);
    gtk_widget_translate_coordinates(widget, _s.window, 0, 0, &a.x, &a.y);
  }
  g_string_append_printf(json, "\"%s\":[%d,%d,%d,%d],", name, a.x, a.y, a.width, a.height);
}

void dt_app_shell_describe(GString *json)
{
  int width = 0, height = 0;
  gtk_window_get_size(GTK_WINDOW(_s.window), &width, &height);
  g_string_append(json, "\"title\":");
  dt_app_probe_string(json, gtk_window_get_title(GTK_WINDOW(_s.window)));
  g_string_append_printf(json, ",\"window\":[%d,%d],\"advanced\":%s,\"full\":%s,\"zones\":{",
                         width, height, _advanced() ? "true" : "false",
                         _s.full ? "true" : "false");
  _describe_zone(json, "top", _s.top);
  _describe_zone(json, "left_rail", _s.left_rail);
  _describe_zone(json, "left", _s.left_panel);
  _describe_zone(json, "right", _s.right_panel);
  _describe_zone(json, "right_rail", _s.right_rail);
  _describe_zone(json, "bottom", _s.bottom);
  _describe_zone(json, "bar", _s.left_bar);
  _describe_zone(json, "advanced_bar", _s.advanced_bar);
  _describe_zone(json, "photo", dt_ui_center_base(darktable.gui->ui));
  _describe_zone(json, "film", dt_ui_panel_visible(darktable.gui->ui, DT_UI_PANEL_BOTTOM)
                 ? gtk_widget_get_parent(GTK_WIDGET(dt_ui_get_container(darktable.gui->ui,
                                         DT_UI_CONTAINER_PANEL_BOTTOM))) : NULL);
  static const struct { int panel; const char *name; } panels[] =
    { { DT_UI_PANEL_LEFT, "dt_left" }, { DT_UI_PANEL_RIGHT, "dt_right" },
      { DT_UI_PANEL_TOP, "dt_top" }, { DT_UI_PANEL_CENTER_TOP, "dt_center_top" },
      { DT_UI_PANEL_CENTER_BOTTOM, "dt_center_bottom" } };
  g_string_truncate(json, json->len - 1);
  g_string_append(json, "},\"darktable_panels\":{");
  for(int i = 0; i < G_N_ELEMENTS(panels); i++)
    g_string_append_printf(json, "%s\"%s\":%s", i ? "," : "", panels[i].name,
                           dt_ui_panel_visible(darktable.gui->ui, panels[i].panel)
                           ? "true" : "false");
  g_string_append(json, "},\"tools\":{");
  for(const GList *l = _s.tools; l; l = g_list_next(l))
  {
    const _tool_t *t = l->data;
    const gboolean shown = t->page && gtk_widget_get_mapped(t->page);
    const gboolean lit = t->button && dt_app_button_get_active(t->button);
    g_string_append_printf(json, "%s\"%s\":{\"open\":%s,\"shown\":%s,\"lit\":%s",
                           l == _s.tools ? "" : ",", t->def.id,
                           dt_app_tool_is_open(t->def.id) ? "true" : "false",
                           shown ? "true" : "false", lit ? "true" : "false");
    if(t->def.used)
      g_string_append_printf(json, ",\"used\":%s",
                             t->def.used(dt_app_photo()) ? "true" : "false");
    if(t->def.describe)
    {
      g_string_append_c(json, ',');
      t->def.describe(json);
    }
    g_string_append_c(json, '}');
  }
  g_string_append_c(json, '}');
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
