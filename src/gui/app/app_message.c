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

#define TOAST_MS 4000

/* one pill per message, the newest at the bottom. They sit over the photo, at
   the middle of the space the panels leave. */

typedef struct _progress_t
{
  guint id;
  GtkWidget *pill, *bar;
} _progress_t;

static GtkWidget *_layer = NULL;
static GtkWidget *_front = NULL; // the same in the layer of the sheets, for a question
static GtkWidget *_toast = NULL;
static guint _toast_id = 0;
static GList *_running = NULL; // _progress_t, GUI thread only
static gint _last_id = 0;
static guint _toast_number = 0;

// those that were sent and not closed, from any thread: id -> pill, NULL while
// it is on its way
static GMutex _messages_mutex;
static GHashTable *_messages = NULL;

typedef enum _kind_t
{
  _TOAST,
  _MESSAGE,
  _TAKE_BACK,
  _START,
  _SET,
  _END
} _kind_t;

typedef struct _order_t
{
  _kind_t kind;
  char *text, *detail, *button;
  gboolean attention;
  gboolean front;
  dt_app_action_t action;
  gpointer data;
  guint id;
  double fraction;
} _order_t;

static void _order_free(gpointer data)
{
  _order_t *o = data;
  g_free(o->text);
  g_free(o->detail);
  g_free(o->button);
  g_free(o);
}

static GtkWidget *_pill_new(GtkWidget *layer,
                            const char *text,
                            const gboolean attention)
{
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  dt_gui_add_class(row, "app-message");
  gtk_widget_set_name(row, "app-message");
  gtk_widget_set_halign(row, GTK_ALIGN_CENTER);
  GtkWidget *label = gtk_label_new(text);
  gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_MIDDLE);
  if(attention) dt_gui_add_class(label, "app-attention");
  dt_gui_box_add(row, label);
  gtk_box_pack_end(GTK_BOX(layer), row, FALSE, FALSE, 0);
  gtk_box_reorder_child(GTK_BOX(layer), row, 0);
  return row;
}

// FALSE: it was closed already
static gboolean _forget_message(const guint id)
{
  g_mutex_lock(&_messages_mutex);
  const gboolean open = id && _messages && g_hash_table_remove(_messages, GUINT_TO_POINTER(id));
  g_mutex_unlock(&_messages_mutex);
  return open;
}

static void _forget_toast(void)
{
  _forget_message(_toast_number);
  _toast_number = 0;
  if(_toast_id) g_source_remove(_toast_id);
  _toast_id = 0;
  if(_toast) gtk_widget_destroy(_toast);
  _toast = NULL;
}

static gboolean _toast_over(gpointer data)
{
  _toast_id = 0;
  _forget_toast();
  return G_SOURCE_REMOVE;
}

static gboolean _destroy(gpointer pill)
{
  gtk_widget_destroy(pill);
  return G_SOURCE_REMOVE;
}

static void _close_pill(gpointer pill)
{
  // called by a button of the pill itself
  _forget_message(GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(pill), "app-message-id")));
  gtk_widget_hide(pill);
  g_idle_add(_destroy, pill);
}

typedef struct _pill_action_t
{
  GtkWidget *pill;
  dt_app_action_t action;
  gpointer data;
} _pill_action_t;

static void _act_and_close(gpointer data)
{
  _pill_action_t *a = data;
  _close_pill(a->pill);
  if(a->action) a->action(a->data);
}

static void _copy_detail(gpointer data)
{
  gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), data, -1);
  dt_app_toast("Détail copié");
}

static void _show_message(_order_t *o)
{
  _forget_toast();
  GtkWidget *pill = _pill_new(o->front && dt_app_sheet_current() ? _front : _layer, o->text,
                              o->attention);
  g_object_set_data(G_OBJECT(pill), "app-message-id", GUINT_TO_POINTER(o->id));
  g_object_set_data(G_OBJECT(pill), "app-front", GINT_TO_POINTER(o->front));
  g_mutex_lock(&_messages_mutex);
  g_hash_table_insert(_messages, GUINT_TO_POINTER(o->id), pill);
  g_mutex_unlock(&_messages_mutex);
  if(o->button)
  {
    _pill_action_t *a = g_new0(_pill_action_t, 1);
    a->pill = pill;
    a->action = o->action;
    a->data = o->data;
    g_object_set_data_full(G_OBJECT(pill), "app-action", a, g_free);
    GtkWidget *button = dt_app_button_new(o->button, _act_and_close, a);
    gtk_widget_set_name(button, "app-message-button");
    dt_gui_box_add(pill, button);
  }
  if(o->detail)
  {
    gchar *detail = g_strdup(o->detail);
    g_object_set_data_full(G_OBJECT(pill), "app-detail", detail, g_free);
    dt_gui_box_add(pill, dt_app_button_new("Copier le détail", _copy_detail, detail));
  }
  GtkWidget *close = dt_app_icon_button_new(DT_APP_ICON_FLAG_REJECT, "Fermer", _close_pill, pill);
  dt_gui_box_add(pill, close);
  gtk_widget_show_all(pill);
}

static _progress_t *_find(const guint id)
{
  for(const GList *l = _running; l; l = g_list_next(l))
    if(((_progress_t *)l->data)->id == id) return l->data;
  return NULL;
}

static void _start(const _order_t *o)
{
  _forget_toast();
  _progress_t *p = g_new0(_progress_t, 1);
  p->id = o->id;
  p->pill = _pill_new(_layer, o->text, FALSE);
  p->bar = gtk_progress_bar_new();
  gtk_widget_set_valign(p->bar, GTK_ALIGN_CENTER);
  gtk_widget_set_size_request(p->bar, 120, -1);
  dt_gui_box_add(p->pill, p->bar);
  if(o->action)
  {
    GtkWidget *stop = dt_app_button_new("Arrêter", o->action, o->data);
    gtk_widget_set_name(stop, "app-stop");
    dt_gui_box_add(p->pill, stop);
  }
  gtk_widget_show_all(p->pill);
  _running = g_list_prepend(_running, p);
}

static gboolean _run(gpointer data)
{
  _order_t *o = data;
  if(!_layer) return G_SOURCE_REMOVE;
  _progress_t *p = o->id ? _find(o->id) : NULL;
  GtkWidget *pill = NULL;

  switch(o->kind)
  {
    case _TOAST:
      _forget_toast();
      _toast_number = o->id;
      _toast = _pill_new(_layer, o->text, FALSE);
      gtk_widget_show_all(_toast);
      _toast_id = g_timeout_add(TOAST_MS, _toast_over, NULL);
      break;
    case _MESSAGE:
      _show_message(o);
      break;
    case _TAKE_BACK:
      if(o->id == _toast_number)
      {
        _forget_toast();
        break;
      }
      g_mutex_lock(&_messages_mutex);
      if(_messages) pill = g_hash_table_lookup(_messages, GUINT_TO_POINTER(o->id));
      g_mutex_unlock(&_messages_mutex);
      if(pill) _close_pill(pill);
      break;
    case _START:
      _start(o);
      break;
    case _SET:
      if(!p) break;
      if(o->fraction < 0.0)
        gtk_progress_bar_pulse(GTK_PROGRESS_BAR(p->bar));
      else
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(p->bar), MIN(o->fraction, 1.0));
      break;
    case _END:
      if(!p) break;
      _running = g_list_remove(_running, p);
      _close_pill(p->pill);
      g_free(p);
      break;
  }
  return G_SOURCE_REMOVE;
}

static void _send(_order_t *o)
{
  // an idle keeps the order of the calls, whatever thread they come from
  g_idle_add_full(G_PRIORITY_DEFAULT, _run, o, _order_free);
}

// for a toast or a message: its number
static guint _send_message(_order_t *o)
{
  const guint id = o->id = g_atomic_int_add(&_last_id, 1) + 1;
  g_mutex_lock(&_messages_mutex);
  if(!_messages) _messages = g_hash_table_new(g_direct_hash, g_direct_equal);
  g_hash_table_insert(_messages, GUINT_TO_POINTER(id), NULL);
  g_mutex_unlock(&_messages_mutex);
  _send(o);
  return id;
}

void dt_app_message_end(const guint id)
{
  if(!id) return;
  _order_t *o = g_new0(_order_t, 1);
  o->kind = _TAKE_BACK;
  o->id = id;
  _send(o);
}

gboolean dt_app_message_is_open(const guint id)
{
  g_mutex_lock(&_messages_mutex);
  const gboolean open = id && _messages && g_hash_table_contains(_messages, GUINT_TO_POINTER(id));
  g_mutex_unlock(&_messages_mutex);
  return open;
}

guint dt_app_toast(const char *text)
{
  _order_t *o = g_new0(_order_t, 1);
  o->kind = _TOAST;
  o->text = g_strdup(text);
  return _send_message(o);
}

static guint _message(const char *text,
                      const gboolean attention,
                      const gboolean front,
                      const char *button,
                      dt_app_action_t action,
                      gpointer data)
{
  _order_t *o = g_new0(_order_t, 1);
  o->kind = _MESSAGE;
  o->text = g_strdup(text);
  o->attention = attention;
  o->front = front;
  o->button = g_strdup(button);
  o->action = action;
  o->data = data;
  return _send_message(o);
}

guint dt_app_message(const char *text,
                     const gboolean attention,
                     const char *button,
                     dt_app_action_t action,
                     gpointer data)
{
  return _message(text, attention, FALSE, button, action, data);
}

guint dt_app_question(const char *text,
                      const char *button,
                      dt_app_action_t action,
                      gpointer data)
{
  return _message(text, TRUE, TRUE, button, action, data);
}

guint dt_app_error(const char *text,
                   const char *detail,
                   dt_app_action_t retry,
                   gpointer data)
{
  _order_t *o = g_new0(_order_t, 1);
  o->kind = _MESSAGE;
  o->text = g_strdup(text);
  o->detail = g_strdup(detail);
  o->attention = TRUE;
  o->button = retry ? g_strdup("Réessayer") : NULL;
  o->action = retry;
  o->data = data;
  return _send_message(o);
}

guint dt_app_progress_start(const char *text,
                            dt_app_action_t stop,
                            gpointer data)
{
  _order_t *o = g_new0(_order_t, 1);
  o->kind = _START;
  o->text = g_strdup(text);
  o->action = stop;
  o->data = data;
  o->id = g_atomic_int_add(&_last_id, 1) + 1;
  const guint id = o->id;
  _send(o);
  return id;
}

void dt_app_progress_set(const guint id,
                         const double fraction)
{
  _order_t *o = g_new0(_order_t, 1);
  o->kind = _SET;
  o->id = id;
  o->fraction = fraction;
  _send(o);
}

void dt_app_progress_end(const guint id)
{
  _order_t *o = g_new0(_order_t, 1);
  o->kind = _END;
  o->id = id;
  _send(o);
}

GtkWidget *dt_app_message_layer_new(void)
{
  _layer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_name(_layer, "app-messages");
  gtk_widget_set_halign(_layer, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(_layer, GTK_ALIGN_END);
  return _layer;
}

static void _move_question(GtkWidget *pill,
                           gpointer data)
{
  GtkWidget *to = data;
  if(!g_object_get_data(G_OBJECT(pill), "app-front")) return;
  g_object_ref(pill);
  gtk_container_remove(GTK_CONTAINER(gtk_widget_get_parent(pill)), pill);
  gtk_box_pack_end(GTK_BOX(to), pill, FALSE, FALSE, 0);
  gtk_box_reorder_child(GTK_BOX(to), pill, 0);
  g_object_unref(pill);
}

void dt_app_message_sheet_changed(const gboolean open)
{
  if(_layer && _front)
    gtk_container_foreach(GTK_CONTAINER(open ? _layer : _front), _move_question,
                          open ? _front : _layer);
}

// the fields and buttons of a sheet that was just shown would be clicked first
static void _front_allocated(GtkWidget *widget,
                             GdkRectangle *allocation,
                             gpointer data)
{
  if(gtk_widget_get_realized(widget)) gdk_window_raise(gtk_widget_get_window(widget));
}

GtkWidget *dt_app_message_front_new(void)
{
  _front = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_name(_front, "app-messages-front");
  gtk_widget_set_halign(_front, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(_front, GTK_ALIGN_END);
  gtk_widget_set_margin_bottom(_front, 12);
  gtk_widget_show(_front);
  g_signal_connect(_front, "size-allocate", G_CALLBACK(_front_allocated), NULL);
  return _front;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
