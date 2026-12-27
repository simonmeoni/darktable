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

#include "control/signal.h"
#include "gui/app/app_module.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/recadrer/recadrer_modules.h"

#include <math.h>
#include <string.h>

#define REACH 22.0       // px around a side or a corner
#define TURN 0.05        // degrees for each pixel of a drag beside the frame
#define PATIENCE_MS 1000 // a photo that does not come
#define WATCH_MS 150

typedef enum _tilt_t
{
  TILT_ANGLE = 0,
  TILT_VERTICAL,
  TILT_HORIZONTAL,
  TILTS
} _tilt_t;

static const struct
{
  const char *label, *name;
  double max, step;
  int digits;
  const char *unit;
} _tilts[TILTS] =
{
  { "Redresser", "app-recadrer-redresser", 15.0, 0.1, 1, "°" },
  { "Verticale", "app-recadrer-verticale", 100.0, 1.0, 0, NULL },
  { "Horizontale", "app-recadrer-horizontale", 100.0, 1.0, 0, NULL },
};

static struct
{
  GtkWidget *panel;
  GtkWidget *formats[DT_APP_FORMATS];
  GtkWidget *mirror;
  GtkWidget *sliders[TILTS];
  gboolean open, loaded;
  dt_app_geometry_t g;

  // the photo does not follow every move: see _move()
  gboolean late;
  gint64 asked; // us, 0 when the photo is up to date
  guint watch_id;

  // the drag on the photo
  gboolean held;
  int grip;
  double x, y, width, height; // of the photo when it began
  double from_x, from_y;
  double angle;
  dt_app_frame_t start;
} _r;

static void _show(void);

static double *_tilt(const _tilt_t i)
{
  dt_app_tilt_t *t = &_r.g.tilt;
  return i == TILT_ANGLE ? &t->angle : i == TILT_VERTICAL ? &t->vertical : &t->horizontal;
}

/* ---- to the photo ---- */

static void _write(const guint32 what)
{
  _r.late = FALSE;
  _r.asked = g_get_monotonic_time();
  if(!dt_app_geometry_write(&_r.g, what)) _r.asked = 0;
}

static void _end(void)
{
  if(_r.late && _r.loaded) _write(DT_APP_GEOMETRY_TILT);
  _r.late = FALSE;
  dt_app_geometry_end();
}

// a choice made at once: one undo step
static void _write_now(const guint32 what)
{
  _end();
  _write(what);
  _end();
  _show();
  dt_app_canvas_redraw();
}

static gboolean _button_down(void)
{
  GdkSeat *seat = gdk_display_get_default_seat(gdk_display_get_default());
  GdkDevice *pointer = gdk_seat_get_pointer(seat);
  GdkWindow *window = gtk_widget_get_window(_r.panel);
  GdkModifierType state = 0;
  if(pointer && window) gdk_window_get_device_position(window, pointer, NULL, NULL, &state);
  return (state & GDK_BUTTON1_MASK) != 0;
}

static gboolean _watch(gpointer data)
{
  if(_button_down())
  {
    if(_r.late && g_get_monotonic_time() - _r.asked > PATIENCE_MS * 1000)
      _write(DT_APP_GEOMETRY_TILT);
    return G_SOURCE_CONTINUE;
  }
  _r.watch_id = 0;
  _end();
  return G_SOURCE_REMOVE;
}

// darktable starts the photo again at each change: one at a time goes to it,
// the next one when that photo is there
static void _move(void)
{
  _r.late = TRUE;
  // a slider brought back to where it started does not say that it is done
  if(!_r.watch_id) _r.watch_id = g_timeout_add(WATCH_MS, _watch, NULL);
  if(!_r.asked) _write(DT_APP_GEOMETRY_TILT);
}

static void _computed(gpointer instance,
                      gpointer data)
{
  _r.asked = 0;
  if(_r.late && _r.loaded) _write(DT_APP_GEOMETRY_TILT);
  else if(_r.loaded && !_r.held) dt_app_geometry_measure(&_r.g);
  if(_r.open) dt_app_canvas_redraw();
}

/* ---- the panel ---- */

static void _show(void)
{
  for(int f = 0; f < DT_APP_FORMATS; f++)
    dt_app_button_set_active(_r.formats[f], f == (int)_r.g.format);
  dt_app_button_set_active(_r.mirror, dt_app_geometry_is_mirrored(&_r.g));
  for(int i = 0; i < TILTS; i++)
  {
    dt_app_slider_set(_r.sliders[i], CLAMP(*_tilt(i), -_tilts[i].max, _tilts[i].max));
    dt_app_slider_set_note(_r.sliders[i], _r.g.elsewhere ? "Réglé dans darktable" : NULL);
  }
}

static void _slider_changed(GtkWidget *slider,
                            gpointer data)
{
  if(!_r.loaded) return;
  *_tilt(GPOINTER_TO_INT(data)) = dt_app_slider_get(slider);
  _move();
}

static void _slider_done(GtkWidget *slider,
                         gpointer data)
{
  if(_r.loaded) _end();
}

static double _ratio(void)
{
  return dt_app_format_ratio(_r.g.format, _r.g.turned, _r.g.aspect);
}

static void _format_chosen(gpointer data)
{
  if(!_r.loaded) return;
  _r.g.format = GPOINTER_TO_INT(data);
  // free: the frame stays where it is
  if(_r.g.format != DT_APP_FORMAT_FREE) _r.g.frame = dt_app_frame_biggest(_ratio());
  _write_now(DT_APP_GEOMETRY_FRAME);
}

static void _turn(gpointer data)
{
  if(!_r.loaded) return;
  if(_r.g.format == DT_APP_FORMAT_FREE)
  {
    dt_app_toast("Choisis d’abord un format");
    return;
  }
  _r.g.turned = !_r.g.turned;
  _r.g.frame = dt_app_frame_biggest(_ratio());
  _write_now(DT_APP_GEOMETRY_FRAME);
}

static void _mirror(gpointer data)
{
  if(!_r.loaded) return;
  _end();
  // ashift works before the mirror: what it does stays as it is, and what is
  // seen of it changes side, as the frame does
  float rotation, vertical, horizontal;
  dt_app_tilt_to_module(&_r.g.tilt, _r.g.orientation, &rotation, &vertical, &horizontal);
  _r.g.orientation = dt_app_orientation_mirrored(_r.g.orientation);
  dt_app_tilt_from_module(rotation, vertical, horizontal, _r.g.orientation, &_r.g.tilt);
  _r.g.frame = dt_app_frame_mirrored(&_r.g.frame);
  _write_now(DT_APP_GEOMETRY_MIRROR | DT_APP_GEOMETRY_FRAME);
}

static void _reset(gpointer data)
{
  if(!_r.loaded) return;
  dt_app_geometry_reset(&_r.g);
  _write_now(DT_APP_GEOMETRY_ALL);
}

static void _done(gpointer data)
{
  dt_app_tool_open("reglages");
}

static GtkWidget *_named(GtkWidget *widget,
                         const char *name)
{
  gtk_widget_set_name(widget, name);
  return widget;
}

static GtkWidget *_slider(const _tilt_t i)
{
  _r.sliders[i] = dt_app_slider_new(_tilts[i].label, -_tilts[i].max, _tilts[i].max,
                                    _tilts[i].step, 0.0, _tilts[i].digits, TRUE, _tilts[i].unit);
  g_signal_connect(_r.sliders[i], "value-changed", G_CALLBACK(_slider_changed),
                   GINT_TO_POINTER(i));
  g_signal_connect(_r.sliders[i], "value-committed", G_CALLBACK(_slider_done), NULL);
  return _named(_r.sliders[i], _tilts[i].name);
}

static GtkWidget *_build(void)
{
  static const char *const labels[DT_APP_FORMATS] = { "Libre", "3:2", "4:5", "1:1", "16:9" };
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_UI_PIPE_FINISHED, _computed, NULL);
  _r.panel = dt_gui_vbox();
  dt_gui_add_class(_r.panel, "app-recadrer");

  GtkWidget *pad = dt_app_pad_new();
  for(int f = 0; f < DT_APP_FORMATS; f++)
  {
    _r.formats[f] = dt_app_button_new(labels[f], _format_chosen, GINT_TO_POINTER(f));
    gchar *name = g_strdup_printf("app-recadrer-format-%d", f);
    gtk_widget_set_name(_r.formats[f], name);
    g_free(name);
  }
  GtkWidget *turn = dt_app_button_new("Portrait / paysage", _turn, NULL);
  _r.mirror = dt_app_button_new("Retourner", _mirror, NULL);
  dt_gui_box_add
    (pad,
     dt_app_row_new(_r.formats[0], _r.formats[1], _r.formats[2], _r.formats[3], _r.formats[4],
                    NULL),
     dt_app_row_new(_named(turn, "app-recadrer-tourner"),
                    _named(_r.mirror, "app-recadrer-retourner"), NULL),
     _slider(TILT_ANGLE),
     dt_app_text_new("Glisse un coin ou un bord. Glisse dans le cadre pour le déplacer.",
                     DT_APP_TEXT_MUTED));

  GtkWidget *section = dt_app_section_new("recadrer/perspective", "Perspective", TRUE);
  dt_gui_box_add(dt_app_section_body(section), _slider(TILT_VERTICAL), _slider(TILT_HORIZONTAL));

  GtkWidget *bottom = dt_app_pad_new();
  GtkWidget *reset = dt_app_button_new("Tout remettre à zéro", _reset, NULL);
  GtkWidget *done = dt_app_primary_button_new("Terminé", _done, NULL);
  dt_gui_box_add(bottom, dt_app_row_new(_named(reset, "app-recadrer-zero"),
                                        _named(done, "app-recadrer-termine"), NULL));
  dt_gui_box_add(_r.panel, pad, section, bottom);
  return _r.panel;
}

/* ---- the frame on the photo ---- */

static gboolean _place(void)
{
  return dt_app_geometry_place(&_r.x, &_r.y, &_r.width, &_r.height);
}

static int _grip_at(const dt_app_pointer_t *p)
{
  return dt_app_frame_grip(&_r.g.frame, _r.width, _r.height, p->x - _r.x, p->y - _r.y, REACH);
}

static gboolean _pressed(const dt_app_pointer_t *p)
{
  if(p->button != GDK_BUTTON_PRIMARY) return FALSE;
  // used in any case: a click here must not zoom
  if(!_r.loaded || !_place()) return TRUE;
  _end();
  _r.held = TRUE;
  _r.grip = _grip_at(p);
  _r.start = _r.g.frame;
  _r.from_x = p->x;
  _r.from_y = p->y;
  _r.angle = _r.g.tilt.angle;
  return TRUE;
}

static gboolean _moved(const dt_app_pointer_t *p)
{
  if(!_r.held) return TRUE;
  if(_r.grip != DT_APP_GRIP_NONE)
  {
    _r.g.frame = dt_app_frame_drag(&_r.start, _r.grip, (p->x - _r.from_x) / _r.width,
                                   (p->y - _r.from_y) / _r.height, _ratio());
    dt_app_canvas_redraw();
    return TRUE;
  }
  // beside the frame the photo turns, with the hand
  const double way = _r.from_y < _r.y + _r.height / 2.0 ? 1.0 : -1.0;
  const double angle =
    round(CLAMP(_r.angle + (p->x - _r.from_x) * TURN * way, -15.0, 15.0) * 10.0) / 10.0;
  if(angle == _r.g.tilt.angle) return TRUE;
  _r.g.tilt.angle = angle;
  _move();
  _show();
  return TRUE;
}

static void _released(const dt_app_pointer_t *p)
{
  if(!_r.held) return;
  _r.held = FALSE;
  if(_r.grip != DT_APP_GRIP_NONE && memcmp(&_r.start, &_r.g.frame, sizeof(_r.start)))
    _write(DT_APP_GEOMETRY_FRAME);
  _end();
  dt_app_canvas_redraw();
}

static const char *_cursor(const dt_app_pointer_t *p)
{
  if(!_r.loaded || (!_r.held && !_place())) return NULL;
  switch(_r.held ? _r.grip : _grip_at(p))
  {
    case DT_APP_GRIP_NONE:   return "grab";
    case DT_APP_GRIP_INSIDE: return "move";
    case DT_APP_GRIP_LEFT:
    case DT_APP_GRIP_RIGHT:  return "ew-resize";
    case DT_APP_GRIP_TOP:
    case DT_APP_GRIP_BOTTOM: return "ns-resize";
    case DT_APP_GRIP_LEFT | DT_APP_GRIP_TOP:
    case DT_APP_GRIP_RIGHT | DT_APP_GRIP_BOTTOM: return "nwse-resize";
    default:                 return "nesw-resize";
  }
}

static void _draw(cairo_t *cr,
                  const int width,
                  const int height,
                  const dt_app_pointer_t *p)
{
  double px, py, pw, ph;
  if(!_r.loaded || !dt_app_geometry_whole_is_shown() || !dt_app_geometry_place(&px, &py, &pw, &ph))
    return;
  GtkWidget *widget = _r.panel;
  const dt_app_frame_t *f = &_r.g.frame;
  const double x = px + f->x * pw, y = py + f->y * ph, w = f->w * pw, h = f->h * ph;

  cairo_save(cr);
  cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
  cairo_rectangle(cr, px, py, pw, ph);
  cairo_rectangle(cr, x, y, w, h);
  dt_app_set_source_color(cr, widget, "app_photo", 0.72);
  cairo_fill(cr);

  dt_app_set_source_color(cr, widget, "app_white", 0.35);
  cairo_set_line_width(cr, 1.0);
  for(int i = 1; i < 3; i++)
  {
    cairo_move_to(cr, x + w * i / 3.0, y);
    cairo_line_to(cr, x + w * i / 3.0, y + h);
    cairo_move_to(cr, x, y + h * i / 3.0);
    cairo_line_to(cr, x + w, y + h * i / 3.0);
  }
  cairo_stroke(cr);

  dt_app_set_source_color(cr, widget, "app_white", 1.0);
  cairo_set_line_width(cr, 1.5);
  cairo_rectangle(cr, x, y, w, h);
  cairo_stroke(cr);

  // what one holds: the corners and the middle of the sides
  const double arm = MIN(18.0, MIN(w, h) / 4.0);
  cairo_set_line_width(cr, 4.0);
  for(int i = 0; i < 4; i++)
  {
    const double cx = i & 1 ? x + w : x, cy = i & 2 ? y + h : y;
    cairo_move_to(cr, cx + (i & 1 ? -arm : arm), cy);
    cairo_line_to(cr, cx, cy);
    cairo_line_to(cr, cx, cy + (i & 2 ? -arm : arm));
  }
  for(int i = 0; i < 2; i++)
  {
    cairo_move_to(cr, x + (w - arm) / 2.0, y + i * h);
    cairo_line_to(cr, x + (w + arm) / 2.0, y + i * h);
    cairo_move_to(cr, x + i * w, y + (h - arm) / 2.0);
    cairo_line_to(cr, x + i * w, y + (h + arm) / 2.0);
  }
  cairo_stroke(cr);
  cairo_restore(cr);
}

/* ---- the tool ---- */

static void _read(void)
{
  _r.loaded = FALSE;
  if(!dt_app_geometry_read(&_r.g)) return;
  _show();
  _r.loaded = TRUE;
  dt_app_canvas_redraw();
}

static void _opened(void)
{
  _r.open = TRUE;
  _read();
  dt_app_geometry_show_whole(TRUE);
}

static void _closed(void)
{
  _r.open = _r.held = FALSE;
  _end();
  dt_app_geometry_show_whole(FALSE);
}

static void _photo_changed(const dt_imgid_t imgid)
{
  // the same one may be announced again, under the hand of the person
  if(_r.loaded && imgid == _r.g.imgid && (_r.held || _r.watch_id)) return;
  _r.late = FALSE;
  _r.asked = 0;
  _read();
  if(_r.open) dt_app_geometry_show_whole(TRUE);
}

static void _history_changed(void)
{
  if(!_r.held && !_r.watch_id && !_r.late) _read();
}

static gboolean _used(const dt_imgid_t imgid)
{
  dt_app_geometry_t g;
  return dt_app_module_enabled("crop") || dt_app_module_enabled("ashift")
         || (dt_app_geometry_read(&g) && g.orientation != g.straight);
}

static void _describe(GString *json)
{
  g_string_append(json, "\"recadrer\":");
  if(!_r.loaded)
  {
    g_string_append(json, "null");
    return;
  }
  const double values[] = { _r.g.frame.x, _r.g.frame.y, _r.g.frame.w, _r.g.frame.h,
                            _r.g.tilt.angle, _r.g.tilt.vertical, _r.g.tilt.horizontal,
                            _r.g.aspect };
  static const char *const names[] = { "x", "y", "w", "h", "angle", "vertical", "horizontal",
                                       "aspect" };
  g_string_append_c(json, '{');
  for(int i = 0; i < G_N_ELEMENTS(values); i++)
  {
    g_string_append_printf(json, "\"%s\":", names[i]);
    dt_app_probe_number(json, values[i]);
    g_string_append_c(json, ',');
  }
  g_string_append_printf(json, "\"format\":%d,\"turned\":%s,\"mirrored\":%s,\"elsewhere\":%s,"
                         "\"whole\":%s}",
                         _r.g.format, _r.g.turned ? "true" : "false",
                         dt_app_geometry_is_mirrored(&_r.g) ? "true" : "false",
                         _r.g.elsewhere ? "true" : "false",
                         dt_app_geometry_whole_is_shown() ? "true" : "false");
}

void dt_app_recadrer_register(void)
{
  static const dt_app_canvas_t canvas =
  {
    .pressed = _pressed,
    .moved = _moved,
    .released = _released,
    .cursor = _cursor,
    .draw = _draw,
  };
  static const dt_app_tool_t tool =
  {
    .id = "recadrer",
    .title = "Recadrer",
    .tooltip = "Recadrer (C)",
    .icon = DT_APP_ICON_CROP,
    .place = DT_APP_RIGHT,
    .separator = TRUE,
    .build = _build,
    .opened = _opened,
    .closed = _closed,
    .photo_changed = _photo_changed,
    .history_changed = _history_changed,
    .used = _used,
    .describe = _describe,
    .canvas = &canvas,
  };
  dt_app_register_tool(&tool);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
