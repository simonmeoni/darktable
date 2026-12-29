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

#include "gui/app/app_probe.h"
#include "gui/app/app_commands.h"
#include "gui/app/app_internal.h"
#include "common/collection.h"
#include "common/database.h"
#include "control/conf.h"
#include "control/control.h"
#include "develop/develop.h"
#include "develop/masks.h"
#include "dtgtk/thumbtable.h"
#include "gui/app/versions/versions_compare.h"
#include "gui/gtk.h"

#include <errno.h>
#include <fcntl.h>
#include <glib/gstdio.h>
#include <signal.h>
#include <stdio.h>
#include <unistd.h>

#define SETTLE_MS 300     // nothing asked for during that time: it is ready
#define READY_MAX_MS 60000

typedef struct _probe_t
{
  const char *name;
  dt_app_probe_t run;
} _probe_t;

static GList *_probes = NULL;

// one command at a time: the reader waits for the answer before the next line
static struct
{
  GMutex mutex;
  GCond cond;
  gboolean done;
  gint64 started, calm_since;
} _wait;

static void _done(void)
{
  g_mutex_lock(&_wait.mutex);
  _wait.done = TRUE;
  g_cond_signal(&_wait.cond);
  g_mutex_unlock(&_wait.mutex);
}

static void _say(const char *command,
                 const char *answer)
{
  // one write: other threads print too
  gchar *line = g_strdup_printf("[app] %s%s%s\n", command, answer[0] ? " " : "", answer);
  fputs(line, stdout);
  fflush(stdout);
  g_free(line);
}

void dt_app_probe_connect(const char *name,
                          dt_app_probe_t probe)
{
  _probe_t *p = g_new0(_probe_t, 1);
  p->name = name;
  p->run = probe;
  _probes = g_list_append(_probes, p);
}

void dt_app_probe_number(GString *json,
                         const double value)
{
  char text[G_ASCII_DTOSTR_BUF_SIZE];
  g_string_append(json, g_ascii_formatd(text, sizeof(text), "%.5f", value));
}

void dt_app_probe_string(GString *json,
                         const char *text)
{
  g_string_append_c(json, '"');
  for(const char *c = text; *c; c++)
  {
    if(*c == '"' || *c == '\\') g_string_append_c(json, '\\');
    g_string_append_c(json, g_ascii_iscntrl(*c) ? ' ' : *c);
  }
  g_string_append_c(json, '"');
}

/* ---- widgets ---- */

typedef struct _search_t
{
  const char *name;
  GtkWidget *found;
} _search_t;

static void _find(GtkWidget *widget,
                  gpointer data)
{
  _search_t *s = data;
  if(s->found) return;
  if(!g_strcmp0(gtk_widget_get_name(widget), s->name) && gtk_widget_get_mapped(widget))
  {
    s->found = widget;
    return;
  }
  if(GTK_IS_CONTAINER(widget)) gtk_container_forall(GTK_CONTAINER(widget), _find, data);
}

static GtkWidget *_widget(const char *name)
{
  _search_t s = { .name = name };
  _find(dt_ui_main_window(darktable.gui->ui), &s);
  return s.found;
}

static GdkRectangle _place_of(GtkWidget *widget)
{
  GdkRectangle r = { 0, 0, gtk_widget_get_allocated_width(widget),
                     gtk_widget_get_allocated_height(widget) };
  gtk_widget_translate_coordinates(widget, dt_ui_main_window(darktable.gui->ui),
                                   0, 0, &r.x, &r.y);
  return r;
}

/* ---- commands ---- */

static void _show(const char *argument, GString *answer)
{
  dt_app_show(!g_strcmp0(argument, "photo") ? DT_APP_PHOTO : DT_APP_GRID);
}

static void _tool(const char *argument, GString *answer)
{
  dt_app_tool_open(argument);
}

static void _close(const char *argument, GString *answer)
{
  dt_app_tool_close(argument);
}

static void _sheet(const char *argument, GString *answer)
{
  if(argument[0] && g_strcmp0(argument, "-"))
    dt_app_sheet_open(argument, NULL);
  else
    dt_app_sheet_close();
}

// as a click that arrives while a sheet opens
static void _focus_behind(const char *argument, GString *answer)
{
  gtk_widget_grab_focus(dt_ui_center(darktable.gui->ui));
}

static void _run(const char *argument, GString *answer)
{
  g_string_append(answer, dt_app_command_run(argument) ? "ok" : "refused");
}

// through GTK, as a real key: pressed, then released
static void _key(const char *argument, GString *answer)
{
  guint keyval = 0;
  GdkModifierType mods = 0;
  gtk_accelerator_parse(argument, &keyval, &mods);
  GdkDisplay *display = gdk_display_get_default();
  GdkKeymapKey *keys = NULL;
  int n = 0;
  if(!keyval
     || !gdk_keymap_get_entries_for_keyval(gdk_keymap_get_for_display(display), keyval, &keys, &n))
  {
    g_string_append(answer, "no such key");
    return;
  }
  for(int i = 0; i < 2; i++)
  {
    GdkEvent *event = gdk_event_new(i ? GDK_KEY_RELEASE : GDK_KEY_PRESS);
    event->key.window = g_object_ref(gtk_widget_get_window(dt_ui_main_window(darktable.gui->ui)));
    event->key.send_event = TRUE;
    event->key.time = gtk_get_current_event_time();
    event->key.state = mods;
    event->key.keyval = keyval;
    event->key.hardware_keycode = keys[0].keycode;
    event->key.group = keys[0].group;
    event->key.string = g_strdup("");
    gdk_event_set_device(event, gdk_seat_get_keyboard(gdk_display_get_default_seat(display)));
    gtk_main_do_event(event);
    gdk_event_free(event);
  }
  g_free(keys);
}

static void _advanced(const char *argument, GString *answer)
{
  dt_app_set_advanced(!g_strcmp0(argument, "on"));
}

static void _click(const char *argument, GString *answer)
{
  GtkWidget *widget = _widget(argument);
  if(GTK_IS_BUTTON(widget) && gtk_widget_is_sensitive(widget))
    gtk_button_clicked(GTK_BUTTON(widget));
  else
    g_string_append(answer, widget ? "not a button, or off" : "not on screen");
}

// where a script has no mouse: a click on the photo itself
static void _press(const char *argument, GString *answer)
{
  char *end = NULL;
  const double u = g_ascii_strtod(argument, &end), v = g_ascii_strtod(end, NULL);
  GdkRectangle shown = { 0 };
  dt_app_photo_shown(&shown);
  if(shown.width <= 0)
  {
    g_string_append(answer, "no photo");
    return;
  }
  const double x = shown.x + u * shown.width, y = shown.y + v * shown.height;
  dt_control_mouse_moved(x, y, 1.0, 0);
  dt_control_button_pressed(x, y, 1.0, GDK_BUTTON_PRIMARY, GDK_BUTTON_PRESS, 0);
  dt_control_button_released(x, y, GDK_BUTTON_PRIMARY, GDK_BUTTON1_MASK);
}

static void _where(const char *argument, GString *answer)
{
  GtkWidget *widget = _widget(argument);
  if(!widget)
  {
    g_string_append(answer, "null");
    return;
  }
  const GdkRectangle r = _place_of(widget);
  g_string_append_printf(answer, "[%d,%d,%d,%d]", r.x, r.y, r.width, r.height);
}

static void _state(const char *argument, GString *answer)
{
  const dt_imgid_t imgid = dt_app_photo();
  GList *photos = dt_app_photos();
  const dt_thumbtable_t *table = dt_ui_thumbtable(darktable.gui->ui);
  const dt_develop_t *dev = darktable.develop;
  const gboolean photo = dt_app_in_darkroom();
  GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)));
  g_string_append_printf
    (answer, "{\"view\":\"%s\",\"photo\":%d,\"photos\":%d,\"stars\":%d,\"flag\":%d,"
     "\"detail\":%s,\"undo\":%s,\"redo\":%s,\"sheet\":\"%s\",\"focus\":\"%s\","
     "\"grid\":[%d,%d],\"count\":%d,\"before_after\":%s,"
     "\"columns\":%d,\"sort\":%d,\"marks\":%s,\"module\":\"%s\",\"history\":%d,",
     dt_app_view() == DT_APP_PHOTO ? "photo" : "grid", imgid, g_list_length(photos),
     dt_app_rating(imgid), dt_app_flag_of(imgid), dt_app_get_detail() ? "true" : "false",
     dt_app_can_undo() ? "true" : "false", dt_app_can_redo() ? "true" : "false",
     dt_app_sheet_current() ? dt_app_sheet_current() : "",
     focus ? gtk_widget_get_name(focus) : "",
     table->offset, table->thumbs_area.y, dt_collection_get_count(darktable.collection),
     dt_app_comparing() ? "true" : "false",
     table->thumbs_per_row, dt_app_sort_get(),
     photo && dev->form_visible && dev->form_visible->points ? "true" : "false",
     photo && dev->gui_module ? dev->gui_module->op : "", photo ? dev->history_end : 0);
  g_list_free(photos);
  g_string_append_printf(answer, "\"compare\":\"%s\",", dt_app_comparing() ? "original"
                         : !dt_app_compares_without_retouch() ? ""
                         : dt_app_versions_compare_ready() ? "retouche" : "calcul");
  g_string_append(answer, "\"zoom\":[");
  dt_app_probe_number(answer, photo ? dev->full.zoom_x : 0.0f);
  g_string_append_c(answer, ',');
  dt_app_probe_number(answer, photo ? dev->full.zoom_y : 0.0f);
  g_string_append_printf(answer, "],\"history_hash\":\"%" G_GINT64_MODIFIER "x\",\"armed\":%s,",
                         dt_app_history_hash(), dt_app_shape_armed() ? "true" : "false");

  GdkRectangle shown = { 0 };
  dt_app_photo_shown(&shown);
  const GdkRectangle center = _place_of(dt_ui_center(darktable.gui->ui));
  g_string_append_printf(answer, "\"shown\":[%d,%d,%d,%d],\"names\":[", center.x + shown.x,
                         center.y + shown.y, shown.width, shown.height);
  for(const GList *l = photo ? NULL : table->list; l; l = g_list_next(l))
  {
    const dt_thumbnail_t *thumb = l->data;
    if(!thumb->w_ext || !gtk_widget_get_mapped(thumb->w_ext)) continue;
    const GdkRectangle name = _place_of(thumb->w_ext), cell = _place_of(thumb->w_main);
    g_string_append_printf
      (answer, "%s{\"cut\":%s,\"fits\":%s}", l == table->list ? "" : ",",
       pango_layout_is_ellipsized(gtk_label_get_layout(GTK_LABEL(thumb->w_ext))) ? "true" : "false",
       name.x >= cell.x && name.x + name.width <= cell.x + cell.width ? "true" : "false");
  }
  g_string_append(answer, "],\"keys\":[");
  GList *rows = dt_app_command_rows();
  for(const GList *l = rows; l; l = g_list_next(l))
  {
    const dt_app_key_row_t *row = l->data;
    g_string_append(answer, l == rows ? "{\"label\":" : ",{\"label\":");
    dt_app_probe_string(answer, row->label);
    g_string_append(answer, ",\"group\":");
    dt_app_probe_string(answer, row->group ? row->group : "");
    g_string_append(answer, ",\"keys\":[");
    for(const GList *k = row->keys; k; k = g_list_next(k))
    {
      if(k != row->keys) g_string_append_c(answer, ',');
      dt_app_probe_string(answer, k->data);
    }
    g_string_append(answer, "]}");
  }
  dt_app_command_rows_free(rows);
  g_string_append(answer, "],");
  dt_app_shell_describe(answer);
  g_string_append_c(answer, '}');
}

/* On a Mac darktable shows the photo in a layer of the system, over a window
   that has a hole there: a capture would miss it (gui/presenter.c). "cairo on"
   has it drawn with the rest, "cairo off" goes back to what a person sees. */
static void _cairo(const char *argument, GString *answer)
{
  dt_conf_set_bool("ui_last/display_force_cairo", !g_strcmp0(argument, "on"));
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_PREFERENCES_CHANGE);
}

// all the texts of a widget, one after the other
static void _add_text(GtkWidget *widget, gpointer answer)
{
  if(GTK_IS_LABEL(widget) || GTK_IS_ENTRY(widget))
    g_string_append_printf(answer, "%s ", GTK_IS_LABEL(widget)
                                            ? gtk_label_get_text(GTK_LABEL(widget))
                                            : gtk_entry_get_text(GTK_ENTRY(widget)));
  else if(GTK_IS_CONTAINER(widget))
    gtk_container_forall(GTK_CONTAINER(widget), _add_text, answer);
}

static void _text(const char *argument, GString *answer)
{
  GtkWidget *widget = _widget(argument);
  if(widget) _add_text(widget, answer);
}

static void _tooltip(const char *argument, GString *answer)
{
  GtkWidget *widget = _widget(argument);
  gchar *text = widget ? gtk_widget_get_tooltip_text(widget) : NULL;
  g_string_append(answer, text ? text : "");
  g_free(text);
}

static void _log(const char *argument, GString *answer)
{
  GList *lines = dt_control_log_history_get_entries();
  for(const GList *l = lines; l; l = g_list_next(l))
    g_string_append_printf(answer, "%s; ", (const char *)l->data);
  g_list_free_full(lines, g_free);
}

// the font the system gave for the text of a label, not the one asked for
static void _font(const char *argument, GString *answer)
{
  GtkWidget *widget = _widget(argument);
  while(GTK_IS_CONTAINER(widget))
  {
    // the first text of a button
    GList *children = gtk_container_get_children(GTK_CONTAINER(widget));
    widget = children ? children->data : NULL;
    g_list_free(children);
  }
  if(!GTK_IS_LABEL(widget))
  {
    g_string_append(answer, "null");
    return;
  }
  PangoLayoutIter *iter = pango_layout_get_iter(gtk_label_get_layout(GTK_LABEL(widget)));
  const PangoLayoutRun *run = pango_layout_iter_get_run_readonly(iter);
  if(run && run->item->analysis.font)
  {
    PangoFontDescription *font = pango_font_describe(run->item->analysis.font);
    gchar *text = pango_font_description_to_string(font);
    g_string_append_printf(answer, "%s: family \"%s\", weight %d, \"%s\"", argument,
                           pango_font_description_get_family(font),
                           pango_font_description_get_weight(font), text);
    g_free(text);
    pango_font_description_free(font);
  }
  pango_layout_iter_free(iter);
}

// how many colors there are in the middle of a place, up to 256: 1 or 2 when
// no photo is there
static int _colors(cairo_surface_t *surface,
                   const GdkRectangle place)
{
  GHashTable *found = g_hash_table_new(g_direct_hash, g_direct_equal);
  const uint8_t *data = cairo_image_surface_get_data(surface);
  const int stride = cairo_image_surface_get_stride(surface);
  for(int y = place.y + place.height / 3; y < place.y + 2 * place.height / 3; y += 2)
    for(int x = place.x + place.width / 3; x < place.x + 2 * place.width / 3; x += 2)
      if(g_hash_table_size(found) < 256)
        g_hash_table_add(found, GUINT_TO_POINTER(((const guint32 *)(data + y * stride))[x]
                                                 & 0xffffff));
  const int count = g_hash_table_size(found);
  g_hash_table_destroy(found);
  return count;
}

// the window as GTK draws it, whatever the size of the screen or what covers it
static void _capture(const char *argument, GString *answer)
{
  GtkWidget *window = dt_ui_main_window(darktable.gui->ui);
  // a widget still waiting for its place cannot be drawn
  gtk_container_check_resize(GTK_CONTAINER(window));
  const int width = gtk_widget_get_allocated_width(window);
  const int height = gtk_widget_get_allocated_height(window);
  cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
  cairo_t *cr = cairo_create(surface);
  gtk_widget_draw(window, cr);
  cairo_destroy(cr);
  const cairo_status_t status = cairo_surface_write_to_png(surface, argument);
  const int colors = _colors(surface, _place_of(dt_ui_center(darktable.gui->ui)));
  cairo_surface_destroy(surface);
  if(status == CAIRO_STATUS_SUCCESS)
    g_string_append_printf(answer, "%s %dx%d center: %d colors", argument, width, height, colors);
  else
    g_string_append_printf(answer, "failed: %s", cairo_status_to_string(status));
}

// what the tools write at the bottom of the photo
static void _toast(const char *argument, GString *answer)
{
  dt_app_toast(argument);
}

static void _stopped(gpointer data)
{
  _say("stopped", "");
}

static void _progress(const char *argument, GString *answer)
{
  static guint id = 0;
  if(!g_strcmp0(argument, "end"))
    dt_app_progress_end(id);
  else if(g_ascii_isdigit(argument[0]))
    dt_app_progress_set(id, g_ascii_strtod(argument, NULL));
  else
    id = dt_app_progress_start(argument, _stopped, NULL);
}

static void _error(const char *argument, GString *answer)
{
  dt_app_error(argument, "probe", _stopped, NULL);
}

static void _quit(const char *argument, GString *answer)
{
  dt_control_quit();
}

/* ---- waiting ---- */

static gboolean _busy(void)
{
  // darktable already runs idles while it shows its splash screen
  if(!gtk_widget_get_mapped(dt_ui_main_window(darktable.gui->ui))) return TRUE;
  if(dt_app_view() == DT_APP_PHOTO)
  {
    const dt_develop_t *dev = darktable.develop;
    if(!dt_app_in_darkroom() || !dev->full.pipe || !dev->preview_pipe
       || dev->full.pipe->status != DT_DEV_PIXELPIPE_VALID
       || dev->preview_pipe->status != DT_DEV_PIXELPIPE_VALID)
      return TRUE;
  }
  return FALSE;
}

static gboolean _check_ready(gpointer data)
{
  const gint64 now = g_get_monotonic_time();
  if(_busy()) _wait.calm_since = now;
  const gboolean late = now - _wait.started > READY_MAX_MS * 1000;
  if(!late && now - _wait.calm_since < SETTLE_MS * 1000) return G_SOURCE_CONTINUE;
  _say("ready", late ? "late" : "");
  _done();
  return G_SOURCE_REMOVE;
}

static gboolean _slept(gpointer data)
{
  _say("sleep", "");
  _done();
  return G_SOURCE_REMOVE;
}

#ifndef _WIN32
static dt_atomic_int _rows_left;

// between two rows of the same statement or of two: nothing else is as exact
static void _row_written(void *data,
                         int what,
                         const char *base,
                         const char *table,
                         sqlite3_int64 rowid)
{
  if(g_strcmp0(base, "main")) return;
  if(dt_atomic_sub_int(&_rows_left, 1) != 1) return;
  // not stdout: nobody reads it before the end
  fprintf(stderr, "[app] killed-at %s\n", table);
  kill(getpid(), SIGKILL);
}

// the app is killed at the nth row written in the library from now on. 0:
// not any more; the answer is how many are left
static void _kill_at_row(const char *argument,
                         GString *answer)
{
  g_string_append_printf(answer, "%d", dt_atomic_get_int(&_rows_left));
  const int n = atoi(argument);
  dt_atomic_set_int(&_rows_left, n);
  sqlite3_update_hook(dt_database_get(darktable.db), n > 0 ? _row_written : NULL, NULL);
}
#endif

static gboolean _run_line(gpointer data)
{
  gchar **words = g_strsplit(data, " ", 2);
  const char *argument = words[0] && words[1] ? words[1] : "";

  if(!g_strcmp0(words[0], "ready"))
  {
    _wait.started = _wait.calm_since = g_get_monotonic_time();
    g_timeout_add(50, _check_ready, NULL);
  }
  else if(!g_strcmp0(words[0], "sleep"))
    g_timeout_add(MAX((guint)(1000 * g_ascii_strtod(argument, NULL)), 1), _slept, NULL);
  else
  {
    const _probe_t *probe = NULL;
    for(const GList *l = _probes; l && !probe; l = g_list_next(l))
      if(!g_strcmp0(((_probe_t *)l->data)->name, words[0])) probe = l->data;
    GString *answer = g_string_new(NULL);
    if(probe)
      probe->run(argument, answer);
    else
      g_string_append(answer, "unknown");
    _say(words[0] ? words[0] : "", answer->str);
    g_string_free(answer, TRUE);
    _done();
  }
  g_strfreev(words);
  return G_SOURCE_REMOVE;
}

static void _run_and_wait(const char *line)
{
  g_mutex_lock(&_wait.mutex);
  _wait.done = FALSE;
  g_idle_add_full(G_PRIORITY_DEFAULT, _run_line, g_strdup(line), g_free);
  while(!_wait.done) g_cond_wait(&_wait.cond, &_wait.mutex);
  g_mutex_unlock(&_wait.mutex);
}

static gpointer _read(gpointer data)
{
  gchar *path = data;
  // opening a FIFO waits for a writer: not a thing to do on the GUI thread.
  // no stdio either: a FILE stays locked while it is being read, and
  // fflush(NULL) in another thread would then wait for it, for ever
  const int fd = g_open(path, O_RDONLY, 0);
  if(fd < 0) g_warning("[app] cannot read '%s': %s", path, g_strerror(errno));
  GString *line = g_string_new(NULL);
  char c;
  while(fd >= 0 && read(fd, &c, 1) == 1)
  {
    if(c != '\n')
    {
      g_string_append_c(line, c);
      continue;
    }
    g_strstrip(line->str);
    if(line->str[0] && line->str[0] != '#') _run_and_wait(line->str);
    g_string_truncate(line, 0);
  }
  if(fd >= 0) close(fd);
  g_string_free(line, TRUE);
  g_free(path);
  return NULL;
}

static gboolean _started(gpointer data)
{
  g_thread_unref(g_thread_new("app-probe", _read, data));
  return G_SOURCE_REMOVE;
}

void dt_app_probe_start(void)
{
  if(!dt_conf_key_exists("app/probe")) return;
  gchar *path = dt_conf_get_string("app/probe");
  if(!path || !path[0])
  {
    g_free(path);
    return;
  }

  static const _probe_t own[] =
  {
    { "show", _show }, { "tool", _tool }, { "close", _close }, { "sheet", _sheet },
    { "focus-behind", _focus_behind },
    { "run", _run }, { "key", _key }, { "click", _click }, { "advanced", _advanced }, { "state", _state },
    { "press", _press }, { "where", _where }, { "capture", _capture },
    { "cairo", _cairo }, { "font", _font }, { "text", _text }, { "log", _log }, { "toast", _toast },
    { "progress", _progress }, { "error", _error }, { "quit", _quit },
    { "tooltip", _tooltip },
#ifndef _WIN32
    { "kill-at-row", _kill_at_row },
#endif
  };
  for(int i = 0; i < G_N_ELEMENTS(own); i++) dt_app_probe_connect(own[i].name, own[i].run);
  // once the window is up: idles run only then
  g_idle_add(_started, path);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
