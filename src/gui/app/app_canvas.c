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
#include "control/control.h"
#include "develop/develop.h"
#include "gui/gtk.h"
#include "views/view.h"

/* The functions of the darkroom view are replaced by the ones below, that ask
   the open tool, then call them: views/darkroom.c does not have to know. */

typedef struct dt_app_canvas_view_t
{
  void (*expose)(dt_view_t *, cairo_t *, int32_t, int32_t, int32_t, int32_t);
  void (*mouse_enter)(dt_view_t *);
  void (*mouse_leave)(dt_view_t *);
  void (*mouse_moved)(dt_view_t *, double, double, double, int);
  int (*button_pressed)(dt_view_t *, double, double, double, int, int, uint32_t);
  int (*button_released)(dt_view_t *, double, double, int, uint32_t);
  void (*scrolled)(dt_view_t *, double, double, int, int);
  gboolean (*gesture_pan)(dt_view_t *, double, double, double, double, int);
  void (*leave)(dt_view_t *);
} dt_app_canvas_view_t;

static dt_app_canvas_view_t _darkroom;

static GSList *_stack = NULL;                // dt_app_canvas_t, the first one is asked first
static const dt_app_canvas_t *_grab = NULL;  // the one that used the button now down
static const dt_app_canvas_t *_key_grab = NULL;
static guint _key_down = 0;
static gboolean _inside = FALSE;
static gboolean _own_cursor = FALSE;
static dt_app_pointer_t _pointer = { .pressure = 1.0 };

/* ---- coordinates ---- */

typedef struct _place_t
{
  dt_develop_t *dev;
  float width, height;   // of the original
  float shown_w, shown_h; // of the photo once developed
  float cx, cy, vx, vy;  // the same point there, and in the view
  float sx, sy;          // from a pixel of the view to one of the photo
} _place_t;

// what views/darkroom.c does for the points of the masks, in one step
static gboolean _place(_place_t *p)
{
  if(!dt_app_in_darkroom()) return FALSE;
  dt_develop_t *dev = darktable.develop;
  dt_dev_viewport_t *port = &dev->full;
  // with the pipe that draws the photo: the sizes of the preview are rounded
  dt_dev_pixelpipe_t *pipe = port->pipe;
  if(!pipe || pipe->loading || pipe->iwidth < 1 || pipe->iheight < 1
     || pipe->processed_width < 1 || pipe->processed_height < 1)
    return FALSE;
  p->dev = dev;
  p->width = pipe->iwidth;
  p->height = pipe->iheight;
  p->shown_w = pipe->processed_width;
  p->shown_h = pipe->processed_height;

  dt_dev_zoom_t zoom;
  int closeup = 0;
  dt_dev_get_viewport_params(port, &zoom, &closeup, NULL, NULL);
  const float scale = dt_dev_get_zoom_scale(port, zoom, 1 << closeup, FALSE);
  if(!(scale > 0.0f)) return FALSE;

  float center[2] = { port->zoom_x, port->zoom_y };
  dt_dev_distort_transform_plus(dev, pipe, 0, DT_DEV_TRANSFORM_DIR_ALL_GEOMETRY,
                                center, 1);
  p->cx = center[0];
  p->cy = center[1];
  p->vx = port->border_size + 0.5f * port->width;
  p->vy = port->border_size + 0.5f * port->height;
  p->sx = p->sy = 1.0f / scale;
  return TRUE;
}

gboolean dt_app_view_to_photo(float *points,
                              const size_t count)
{
  _place_t p;
  if(!count || !_place(&p)) return FALSE;
  for(size_t i = 0; i < count; i++)
  {
    points[2 * i] = p.cx + (points[2 * i] - p.vx) * p.sx;
    points[2 * i + 1] = p.cy + (points[2 * i + 1] - p.vy) * p.sy;
  }
  dt_dev_distort_backtransform_plus(p.dev, p.dev->full.pipe, 0, DT_DEV_TRANSFORM_DIR_ALL_GEOMETRY,
                                    points, count);
  for(size_t i = 0; i < count; i++)
  {
    points[2 * i] /= p.width;
    points[2 * i + 1] /= p.height;
  }
  return TRUE;
}

gboolean dt_app_photo_to_view(float *points,
                              const size_t count)
{
  _place_t p;
  if(!count || !_place(&p)) return FALSE;
  for(size_t i = 0; i < count; i++)
  {
    points[2 * i] *= p.width;
    points[2 * i + 1] *= p.height;
  }
  dt_dev_distort_transform_plus(p.dev, p.dev->full.pipe, 0, DT_DEV_TRANSFORM_DIR_ALL_GEOMETRY,
                                points, count);
  for(size_t i = 0; i < count; i++)
  {
    points[2 * i] = p.vx + (points[2 * i] - p.cx) / p.sx;
    points[2 * i + 1] = p.vy + (points[2 * i + 1] - p.cy) / p.sy;
  }
  return TRUE;
}

float dt_app_length_to_view(const float u,
                            const float v,
                            const float length)
{
  _place_t p;
  if(!_place(&p)) return 0.0f;
  // the mean of both directions, over a hundredth of the photo: a very short
  // step would be lost in the precision of the distortions
  const float step = 0.01f, side = MIN(p.width, p.height);
  float points[6] = { u, v, u + step * side / p.width, v, u, v + step * side / p.height };
  if(!dt_app_photo_to_view(points, 3)) return 0.0f;
  const float across = hypotf(points[2] - points[0], points[3] - points[1]);
  const float down = hypotf(points[4] - points[0], points[5] - points[1]);
  return length * 0.5f * (across + down) / step;
}

gboolean dt_app_photo_shown(GdkRectangle *shown)
{
  _place_t p;
  if(!_place(&p)) return FALSE;
  shown->x = roundf(p.vx - p.cx / p.sx);
  shown->y = roundf(p.vy - p.cy / p.sy);
  shown->width = roundf(p.shown_w / p.sx);
  shown->height = roundf(p.shown_h / p.sy);
  return TRUE;
}

/* ---- the pointer ---- */

static gboolean _listening(void)
{
  return _stack && dt_app_shell_active() && dt_app_in_darkroom()
         && !darktable.develop->darkroom_skip_mouse_events;
}

// asked to the keyboard: darktable drops Cmd from the state of its events
static void _read_modifiers(void)
{
  GdkKeymap *keymap = gdk_keymap_get_for_display(gdk_display_get_default());
  const guint state = gdk_keymap_get_modifier_state(keymap);
  _pointer.shift = (state & GDK_SHIFT_MASK) != 0;
  _pointer.alt = (state & GDK_MOD1_MASK) != 0;
  _pointer.command =
    (state & gdk_keymap_get_modifier_mask(keymap, GDK_MODIFIER_INTENT_PRIMARY_ACCELERATOR)) != 0;
}

static void _set_pointer(const double x,
                         const double y)
{
  _pointer.x = x;
  _pointer.y = y;
  _pointer.clicks = 0;
  _pointer.scroll = 0.0;
  _read_modifiers();
  float point[2] = { x, y };
  if(dt_app_view_to_photo(point, 1))
  {
    _pointer.u = point[0];
    _pointer.v = point[1];
  }
  GdkRectangle shown;
  _pointer.on_photo = dt_app_photo_shown(&shown) && x >= shown.x && y >= shown.y
                      && x < shown.x + shown.width && y < shown.y + shown.height;
}

static void _update_cursor(void)
{
  const char *name = NULL;
  if(_listening() && _inside)
    for(const GSList *l = _stack; l && !name; l = g_slist_next(l))
    {
      const dt_app_canvas_t *c = l->data;
      if(c->cursor) name = c->cursor(&_pointer);
    }
  if(name || _own_cursor)
    dt_gui_cursor_set(dt_ui_center(darktable.gui->ui), name ? name : "default", G_STRFUNC);
  _own_cursor = name != NULL;
}

/* a handler may push or pop while it is asked: the list is walked on a copy,
   and one that has left is not asked */
#define ASK(function, ...)                                                      \
  ({                                                                            \
    const dt_app_canvas_t *_user = NULL;                                        \
    GSList *_all = g_slist_copy(_stack);                                        \
    for(const GSList *_l = _all; _l && !_user; _l = g_slist_next(_l))           \
    {                                                                           \
      const dt_app_canvas_t *_c = _l->data;                                     \
      if(g_slist_find(_stack, _c) && _c->function && _c->function(__VA_ARGS__)) \
        _user = _c;                                                             \
    }                                                                           \
    g_slist_free(_all);                                                         \
    _user;                                                                      \
  })

/* the size the photo is laid out for must be that of the widget, or it is drawn
   beside the place of the clicks. When a photo is opened before the main loop
   runs, dt_gui_gtk_run() (gui/gtk.c) then sets a size 16 pixels too small, and
   no configure event comes after it. */
static void _follow_size(dt_view_t *view)
{
  GtkWidget *center = dt_ui_center(darktable.gui->ui);
  const int width = gtk_widget_get_allocated_width(center);
  const int height = gtk_widget_get_allocated_height(center);
  const dt_dev_viewport_t *port = &darktable.develop->full;
  if(port->orig_width != width || port->orig_height != height)
    view->configure(view, width, height);
}

static void _mouse_enter(dt_view_t *view)
{
  _darkroom.mouse_enter(view);
  _inside = TRUE;
  if(!_listening()) return;
  for(const GSList *l = _stack; l; l = g_slist_next(l))
  {
    const dt_app_canvas_t *c = l->data;
    if(c->entered) c->entered();
  }
  _update_cursor();
}

static void _mouse_leave(dt_view_t *view)
{
  _darkroom.mouse_leave(view);
  _inside = FALSE;
  if(!_listening()) return;
  for(const GSList *l = _stack; l; l = g_slist_next(l))
  {
    const dt_app_canvas_t *c = l->data;
    if(c->left) c->left();
  }
  dt_app_canvas_redraw();
}

static void _mouse_moved(dt_view_t *view,
                         double x,
                         double y,
                         double pressure,
                         int which)
{
  _follow_size(view);
  // the event that says it came in is not always sent
  _inside = TRUE;
  if(!_listening() && !_grab)
  {
    _darkroom.mouse_moved(view, x, y, pressure, which);
    return;
  }
  _set_pointer(x, y);
  _pointer.pressure = pressure;
  gboolean used = FALSE;
  if(_grab)
  {
    if(_grab->moved) _grab->moved(&_pointer);
    used = TRUE;
  }
  else if(!darktable.control->button_down)
    used = ASK(moved, &_pointer) != NULL;
  if(!used) _darkroom.mouse_moved(view, x, y, pressure, which);
  _update_cursor();
}

static int _presses = 0;

int dt_app_canvas_presses(void)
{
  return _presses;
}

static int _button_pressed(dt_view_t *view,
                           double x,
                           double y,
                           double pressure,
                           int which,
                           int type,
                           uint32_t state)
{
  _presses++;
  _follow_size(view);
  // a second button during a gesture belongs to nobody
  if(_grab) return 1;
  if(_listening())
  {
    _set_pointer(x, y);
    _pointer.pressure = pressure;
    _pointer.button = which;
    _pointer.clicks = type == GDK_3BUTTON_PRESS ? 3 : type == GDK_2BUTTON_PRESS ? 2 : 1;
    const dt_app_canvas_t *user = ASK(pressed, &_pointer);
    if(user)
    {
      // it may have closed its own mode in answer to that click
      _grab = g_slist_find(_stack, user) ? user : NULL;
      _update_cursor();
      return 1;
    }
    _pointer.button = 0;
  }
  const int used = _darkroom.button_pressed(view, x, y, pressure, which, type, state);
  // a double click nobody used would leave for the grid (control/control.c)
  return dt_app_shell_active() && type != GDK_BUTTON_PRESS ? 1 : used;
}

static int _button_released(dt_view_t *view,
                            double x,
                            double y,
                            int which,
                            uint32_t state)
{
  if(!_grab) return _darkroom.button_released(view, x, y, which, state);
  if(which != _pointer.button) return 1;
  _set_pointer(x, y);
  const dt_app_canvas_t *user = _grab;
  _grab = NULL;
  if(user->released) user->released(&_pointer);
  _pointer.button = 0;
  _update_cursor();
  return 1;
}

static gboolean _ask_scroll(const double x,
                            const double y,
                            const double scroll)
{
  if(!_listening() || scroll == 0.0) return FALSE;
  _set_pointer(x, y);
  _pointer.scroll = scroll;
  const gboolean used = ASK(scrolled, &_pointer) != NULL;
  _pointer.scroll = 0.0;
  return used;
}

static void _scrolled(dt_view_t *view,
                      double x,
                      double y,
                      int up,
                      int state)
{
  if(!_ask_scroll(x, y, up ? 1.0 : -1.0)) _darkroom.scrolled(view, x, y, up, state);
}

static gboolean _gesture_pan(dt_view_t *view,
                             double x,
                             double y,
                             double dx,
                             double dy,
                             int state)
{
  return _ask_scroll(x, y, -dy / DT_UI_SCROLL_SMOOTH_DELTA_SCALE)
         || _darkroom.gesture_pan(view, x, y, dx, dy, state);
}

static void _expose(dt_view_t *view,
                    cairo_t *cr,
                    int32_t width,
                    int32_t height,
                    int32_t x,
                    int32_t y)
{
  _follow_size(view);
  cairo_save(cr);
  _darkroom.expose(view, cr, width, height, x, y);
  cairo_restore(cr);
  if(!_stack || !dt_app_shell_active()) return;
  GdkRectangle shown;
  if(!dt_app_photo_shown(&shown)) return;
  // the photo may have moved under the pointer
  if(!_grab) _set_pointer(_pointer.x, _pointer.y);

  GSList *from_below = g_slist_reverse(g_slist_copy(_stack));
  for(const GSList *l = from_below; l; l = g_slist_next(l))
  {
    const dt_app_canvas_t *c = l->data;
    if(!c->draw) continue;
    cairo_save(cr);
    cairo_new_path(cr);
    c->draw(cr, width, height, _inside || _grab ? &_pointer : NULL);
    cairo_restore(cr);
  }
  g_slist_free(from_below);
}

/* ---- keys ---- */

gboolean dt_app_canvas_key(const guint keyval,
                           const gboolean down)
{
  const guint key = gdk_keyval_to_lower(keyval);
  if(_key_grab && _key_down == key)
  {
    _read_modifiers();
    const dt_app_canvas_t *user = _key_grab;
    if(!down) _key_grab = NULL;
    user->key(key, down ? DT_APP_KEY_REPEATED : DT_APP_KEY_RELEASED, &_pointer);
    return TRUE;
  }
  if(!down || !_listening()) return FALSE;
  _read_modifiers();
  const dt_app_canvas_t *user = ASK(key, key, DT_APP_KEY_PRESSED, &_pointer);
  if(!user) return FALSE;
  // two keys at once: the first one is over
  if(_key_grab) _key_grab->key(_key_down, DT_APP_KEY_RELEASED, &_pointer);
  _key_grab = g_slist_find(_stack, user) ? user : NULL;
  _key_down = key;
  return TRUE;
}

void dt_app_canvas_release_key(void)
{
  if(_key_grab) dt_app_canvas_key(_key_down, FALSE);
}

/* ---- who listens ---- */

static void _drop(const dt_app_canvas_t *c)
{
  // it must see the end of what it began
  if(_key_grab == c) dt_app_canvas_release_key();
  if(_grab == c)
  {
    _grab = NULL;
    if(c->released) c->released(&_pointer);
    _pointer.button = 0;
  }
  _stack = g_slist_remove(_stack, c);
}

void dt_app_canvas_push(const dt_app_canvas_t *c)
{
  if(!c || g_slist_find(_stack, c)) return;
  _stack = g_slist_prepend(_stack, (gpointer)c);
  dt_app_canvas_redraw();
}

void dt_app_canvas_pop(const dt_app_canvas_t *c)
{
  while(g_slist_find(_stack, c)) _drop(_stack->data);
  dt_app_canvas_redraw();
}

void dt_app_canvas_set_tool(const dt_app_canvas_t *c)
{
  while(_stack) _drop(_stack->data);
  if(c) _stack = g_slist_prepend(NULL, (gpointer)c);
  dt_app_canvas_redraw();
}

void dt_app_canvas_settle(void)
{
  GSList *all = g_slist_copy(_stack);
  for(const GSList *l = all; l; l = g_slist_next(l))
  {
    const dt_app_canvas_t *c = l->data;
    if(g_slist_find(_stack, c) && c->settle) c->settle();
  }
  g_slist_free(all);
}

// also when the app quits: the history is written there
static void _leave(dt_view_t *view)
{
  dt_app_canvas_settle();
  _darkroom.leave(view);
}

void dt_app_canvas_redraw(void)
{
  _update_cursor();
  if(dt_app_in_darkroom()) dt_control_queue_redraw_center();
}

void dt_app_canvas_init(void)
{
  for(const GList *l = darktable.view_manager->views; l; l = g_list_next(l))
  {
    dt_view_t *view = l->data;
    if(view->view(view) != DT_VIEW_DARKROOM) continue;
#define WRAP(function)                                                          \
    _darkroom.function = view->function;                                        \
    view->function = _##function
    WRAP(expose);
    WRAP(mouse_enter);
    WRAP(mouse_leave);
    WRAP(mouse_moved);
    WRAP(button_pressed);
    WRAP(button_released);
    WRAP(scrolled);
    WRAP(gesture_pan);
    WRAP(leave);
#undef WRAP
  }
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
