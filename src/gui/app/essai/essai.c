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

#include "control/conf.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"

/* a tool for the tests only (--conf app/essai=TRUE): it uses all that a photo
   tool may use, and says what it heard. A person never sees it. */

// its own icon: path data, as in app_icons.h
#define ICON "M4 4h16v16H4z M4 12h16 M12 4v16"

static GString *_events = NULL;
static int _drawn = 0;
static gboolean _no_cursor = FALSE;

static void _event(const char *name,
                   const dt_app_pointer_t *p,
                   const char *more)
{
  if(_events->len) g_string_append_c(_events, ',');
  g_string_append_printf(_events, "{\"name\":\"%s\",\"more\":\"%s\"", name, more ? more : "");
  if(p)
  {
    g_string_append_printf(_events, ",\"button\":%d,\"clicks\":%d,\"mods\":\"%s%s%s\","
                           "\"on_photo\":%s,\"u\":",
                           p->button, p->clicks, p->shift ? "shift " : "", p->alt ? "alt " : "",
                           p->command ? "command " : "", p->on_photo ? "true" : "false");
    dt_app_probe_number(_events, p->u);
    g_string_append(_events, ",\"v\":");
    dt_app_probe_number(_events, p->v);
    g_string_append(_events, ",\"scroll\":");
    dt_app_probe_number(_events, p->scroll);
  }
  g_string_append_c(_events, '}');
}

/* ---- the photo ---- */

// with Maj the event is left to darktable
static gboolean _pressed(const dt_app_pointer_t *p)
{
  _event("pressed", p, NULL);
  return !p->shift;
}

static gboolean _moved(const dt_app_pointer_t *p)
{
  if(p->button) _event("moved", p, NULL);
  dt_app_canvas_redraw();
  return FALSE;
}

static void _released(const dt_app_pointer_t *p)
{
  _event("released", p, NULL);
}

static gboolean _scrolled(const dt_app_pointer_t *p)
{
  _event("scrolled", p, NULL);
  return !p->shift;
}

static gboolean _key(const guint keyval,
                     const dt_app_key_state_t state,
                     const dt_app_pointer_t *p)
{
  if(keyval != GDK_KEY_v) return FALSE;
  _event(state == DT_APP_KEY_PRESSED ? "key" : state == DT_APP_KEY_RELEASED ? "key up"
         : "key again", p, "v");
  return TRUE;
}

static void _entered(void)
{
  _event("entered", NULL, NULL);
}

static void _left(void)
{
  _event("left", NULL, NULL);
}

static void _draw(cairo_t *cr,
                  const int width,
                  const int height,
                  const dt_app_pointer_t *p)
{
  _drawn++;
  float mark[2] = { 0.25f, 0.25f };
  if(!dt_app_photo_to_view(mark, 1)) return;
  cairo_set_source_rgb(cr, 1.0, 0.0, 1.0);
  cairo_rectangle(cr, mark[0] - 6, mark[1] - 6, 12, 12);
  cairo_fill(cr);
  if(!p) return;
  cairo_arc(cr, p->x, p->y, dt_app_length_to_view(p->u, p->v, 0.05f), 0.0, 2.0 * G_PI);
  cairo_stroke(cr);
}

static const char *_cursor(const dt_app_pointer_t *p)
{
  return _no_cursor ? "none" : "crosshair";
}

static const dt_app_canvas_t _canvas =
{
  .pressed = _pressed,
  .moved = _moved,
  .released = _released,
  .scrolled = _scrolled,
  .key = _key,
  .draw = _draw,
  .cursor = _cursor,
  .entered = _entered,
  .left = _left,
};

/* ---- a mode above it ---- */

static gboolean _above_pressed(const dt_app_pointer_t *p)
{
  _event("above pressed", p, NULL);
  return p->button == GDK_BUTTON_PRIMARY;
}

static gboolean _above_key(const guint keyval,
                           const dt_app_key_state_t state,
                           const dt_app_pointer_t *p)
{
  if(keyval != GDK_KEY_Return) return FALSE;
  if(state == DT_APP_KEY_PRESSED) _event("above key", p, "Return");
  return TRUE;
}

static const dt_app_canvas_t _above = { .pressed = _above_pressed, .key = _above_key };

/* ---- keys ---- */

static gboolean _next(void)
{
  _event("next", NULL, NULL);
  return TRUE;
}

static gboolean _hold(void)
{
  _event("hold", NULL, NULL);
  return TRUE;
}

static void _let_go(void)
{
  _event("let go", NULL, NULL);
}

static gboolean _space(void)
{
  _event("space", NULL, NULL);
  return TRUE;
}

static gboolean _other(void)
{
  _event("everywhere", NULL, NULL);
  return TRUE;
}

static const dt_app_key_t _keys[] =
{
  { "essai/suivant", "n", "Essai suivant", "essai", _next },
  { "essai/tenu", "o", "Essai tenu", "essai", _hold, _let_go },
  { "essai/espace", "space", "Essai balayé", "essai", _space },
  { "essai/partout", "<Alt>c", "Essai partout", "essai", _other, .everywhere = TRUE },
  { NULL }
};

/* ---- the tool ---- */

static GtkWidget *_build(void)
{
  GtkWidget *pad = dt_app_pad_new();
  dt_gui_add_class(pad, "app-essai");
  GtkWidget *text = dt_app_text_new("Outil de test", DT_APP_TEXT_NORMAL);
  gtk_widget_set_name(text, "app-essai-text");
  GtkWidget *slider = dt_app_slider_new("Température", 2000.0, 12000.0, 50.0, 5000.0, 0, FALSE, "K");
  gtk_widget_set_name(slider, "app-essai-slider");
  dt_app_slider_set_note(slider, "Réglé dans darktable");
  dt_gui_box_add(pad, text, slider);
  return pad;
}

static void _photo_changed(const dt_imgid_t imgid)
{
  _event("photo changed", NULL, NULL);
}

static void _history_changed(void)
{
  _event("history changed", NULL, NULL);
}

static gboolean _escape(void)
{
  if(!_no_cursor) return FALSE;
  _no_cursor = FALSE;
  dt_app_canvas_redraw();
  return TRUE;
}

static void _describe(GString *json)
{
  GdkCursor *cursor = gdk_window_get_cursor(gtk_widget_get_window(dt_ui_center(darktable.gui->ui)));
  g_string_append_printf(json, "\"drawn\":%d,\"no_cursor\":%s,\"events\":[%s]", _drawn,
                         cursor && gdk_cursor_get_cursor_type(cursor) == GDK_BLANK_CURSOR
                         ? "true" : "false", _events->str);
}

static void _probe(const char *argument,
                   GString *answer)
{
  gchar **words = g_strsplit(argument, " ", -1);
  if(!g_strcmp0(words[0], "clear"))
    g_string_truncate(_events, 0);
  else if(!g_strcmp0(words[0], "push"))
    dt_app_canvas_push(&_above);
  else if(!g_strcmp0(words[0], "pop"))
    dt_app_canvas_pop(&_above);
  else if(!g_strcmp0(words[0], "hide"))
  {
    _no_cursor = TRUE;
    dt_app_canvas_redraw();
  }
  else if(g_strv_length(words) == 3)
  {
    float point[2] = { g_ascii_strtod(words[1], NULL), g_ascii_strtod(words[2], NULL) };
    const float length = dt_app_length_to_view(point[0], point[1], 0.1f);
    if(!g_strcmp0(words[0], "view"))
      dt_app_photo_to_view(point, 1);
    else
      dt_app_view_to_photo(point, 1);
    g_string_append_c(answer, '[');
    dt_app_probe_number(answer, point[0]);
    g_string_append_c(answer, ',');
    dt_app_probe_number(answer, point[1]);
    g_string_append_c(answer, ',');
    dt_app_probe_number(answer, length);
    g_string_append_c(answer, ']');
  }
  g_strfreev(words);
}

void dt_app_essai_register(void)
{
  if(!dt_conf_key_exists("app/essai") || !dt_conf_get_bool("app/essai")) return;
  static const dt_app_tool_t tool =
  {
    .id = "essai",
    .title = "Essai",
    .tooltip = "Essai",
    .icon = ICON,
    .place = DT_APP_RIGHT,
    .build = _build,
    .photo_changed = _photo_changed,
    .history_changed = _history_changed,
    .escape = _escape,
    .describe = _describe,
    .keys = _keys,
    .canvas = &_canvas,
  };
  _events = g_string_new(NULL);
  dt_app_register_tool(&tool);
  dt_app_probe_connect("essai", _probe);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
