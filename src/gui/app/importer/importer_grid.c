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

#include "gui/app/importer/importer_grid.h"
#include "control/control.h"
#include "control/jobs.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"

#define GAP 8
#define MIN_CELL 112
#define PADDING 7
#define PICTURE_HEIGHT 73
#define CELL_HEIGHT (PICTURE_HEIGHT + 2 * PADDING + 20)
#define THUMBNAIL 224 // two pixels for one on the screen of a Mac

typedef struct _cell_t
{
  gboolean chosen;
  gboolean asked;      // its picture was asked for, or is there
  GdkPixbuf *picture;
} _cell_t;

static struct
{
  GtkWidget *area;
  void (*changed)(void);
  dt_app_scan_t *scan;
  _cell_t *cells;
  int count;
  int cursor, anchor;
  gboolean dragged_to; // of the last click: ticked or not

  GMutex mutex;        // for the three below
  GQueue *wanted;      // _wish_t, the last asked first
  gboolean loading;
  int generation;      // of the scan
} _g;

/* ---- pictures ---- */

typedef struct _wish_t
{
  int generation, index;
  char *path;
  GdkPixbuf *picture;
} _wish_t;

static void _wish_free(gpointer data)
{
  _wish_t *wish = data;
  if(wish->picture) g_object_unref(wish->picture);
  g_free(wish->path);
  g_free(wish);
}

static gboolean _loaded(gpointer data)
{
  _wish_t *wish = data;
  if(wish->generation == _g.generation && wish->picture)
  {
    _g.cells[wish->index].picture = g_object_ref(wish->picture);
    gtk_widget_queue_draw(_g.area);
  }
  return G_SOURCE_REMOVE;
}

static int32_t _load(dt_job_t *job)
{
  while(TRUE)
  {
    g_mutex_lock(&_g.mutex);
    _wish_t *wish = dt_control_running() ? g_queue_pop_head(_g.wanted) : NULL;
    if(!wish) _g.loading = FALSE;
    g_mutex_unlock(&_g.mutex);
    if(!wish) return 0;
    wish->picture = dt_app_import_thumbnail(wish->path, THUMBNAIL);
    g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, _loaded, wish, _wish_free);
  }
}

static void _ask(const int index)
{
  _g.cells[index].asked = TRUE;
  _wish_t *wish = g_new0(_wish_t, 1);
  wish->index = index;
  const dt_app_found_t *found = g_ptr_array_index(_g.scan->photos, index);
  wish->path = g_strdup(found->path);
  g_mutex_lock(&_g.mutex);
  wish->generation = _g.generation;
  g_queue_push_head(_g.wanted, wish);
  const gboolean start = !_g.loading;
  _g.loading = TRUE;
  g_mutex_unlock(&_g.mutex);
  if(start)
    dt_control_add_job(DT_JOB_QUEUE_SYSTEM_BG, dt_control_job_create(&_load, "app import thumbnails"));
}

/* ---- places ---- */

static int _columns(void)
{
  const int width = gtk_widget_get_allocated_width(_g.area);
  return MAX(1, (width + GAP) / (MIN_CELL + GAP));
}

static GdkRectangle _place(const int index)
{
  const int columns = _columns();
  const int width = (gtk_widget_get_allocated_width(_g.area) - (columns - 1) * GAP) / columns;
  return (GdkRectangle){ (index % columns) * (width + GAP), (index / columns) * (CELL_HEIGHT + GAP),
                         width, CELL_HEIGHT };
}

static void _set_height(void)
{
  const int rows = (_g.count + _columns() - 1) / _columns();
  const int height = MAX(rows * (CELL_HEIGHT + GAP) - GAP, 1);
  int was = 0;
  gtk_widget_get_size_request(_g.area, NULL, &was);
  if(was != height) gtk_widget_set_size_request(_g.area, -1, height);
}

static gboolean _height_later(gpointer data)
{
  _set_height();
  return G_SOURCE_REMOVE;
}

static void _allocated(GtkWidget *widget,
                       GdkRectangle *allocation,
                       gpointer data)
{
  // the number of columns may have changed; not while GTK gives the places
  g_idle_add(_height_later, NULL);
}

static void _show_cursor(void)
{
  GtkWidget *scrolled = gtk_widget_get_ancestor(_g.area, GTK_TYPE_SCROLLED_WINDOW);
  if(!scrolled) return;
  const GdkRectangle r = _place(_g.cursor);
  gtk_adjustment_clamp_page(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scrolled)),
                            r.y, r.y + r.height);
}

/* ---- choice ---- */

static const dt_app_found_t *_found(const int index)
{
  return g_ptr_array_index(_g.scan->photos, index);
}

static void _choose(const int from,
                    const int to,
                    const gboolean chosen)
{
  // a known photo is only ticked by itself, by whoever wants it
  for(int i = MIN(from, to); i <= MAX(from, to); i++)
    if(!chosen || !_found(i)->known) _g.cells[i].chosen = chosen;
  gtk_widget_queue_draw(_g.area);
  if(_g.changed) _g.changed();
}

static void _toggle(const int index,
                    const gboolean range)
{
  if(range)
    _choose(_g.anchor, index, _g.dragged_to);
  else
  {
    _g.dragged_to = !_g.cells[index].chosen;
    _g.anchor = index;
    _g.cells[index].chosen = _g.dragged_to;
    _choose(index, index, _g.dragged_to);
  }
  _g.cursor = index;
}

static void _pressed(GtkGestureSingle *gesture,
                     const int n_press,
                     const double x,
                     const double y,
                     gpointer data)
{
  dt_gui_claim(gesture);
  gtk_widget_grab_focus(_g.area);
  for(int i = 0; i < _g.count; i++)
  {
    const GdkRectangle r = _place(i);
    if(x < r.x || y < r.y || x >= r.x + r.width || y >= r.y + r.height) continue;
    _toggle(i, dt_modifier_is(dt_key_modifier_state(), GDK_SHIFT_MASK));
    return;
  }
}

static gboolean _key(GtkEventControllerKey *controller,
                     const guint keyval,
                     const guint keycode,
                     const GdkModifierType state,
                     gpointer data)
{
  if(!_g.count) return FALSE;
  const GdkModifierType command =
    gdk_keymap_get_modifier_mask(gdk_keymap_get_for_display(gtk_widget_get_display(_g.area)),
                                 GDK_MODIFIER_INTENT_PRIMARY_ACCELERATOR);
  if((state & command) && gdk_keyval_to_lower(keyval) == GDK_KEY_a)
  {
    dt_app_import_grid_choose_all(TRUE);
    return TRUE;
  }
  int cursor = _g.cursor;
  switch(keyval)
  {
    case GDK_KEY_Left: cursor--; break;
    case GDK_KEY_Right: cursor++; break;
    case GDK_KEY_Up: cursor -= _columns(); break;
    case GDK_KEY_Down: cursor += _columns(); break;
    case GDK_KEY_space:
      _toggle(_g.cursor, (state & GDK_SHIFT_MASK) != 0);
      return TRUE;
    default: return FALSE;
  }
  if(cursor >= 0 && cursor < _g.count) _g.cursor = cursor;
  _show_cursor();
  gtk_widget_queue_draw(_g.area);
  return TRUE;
}

/* ---- drawing ---- */

static void _rounded(cairo_t *cr,
                     const double x,
                     const double y,
                     const double width,
                     const double height,
                     const double radius)
{
  cairo_new_sub_path(cr);
  cairo_arc(cr, x + width - radius, y + radius, radius, -G_PI_2, 0);
  cairo_arc(cr, x + width - radius, y + height - radius, radius, 0, G_PI_2);
  cairo_arc(cr, x + radius, y + height - radius, radius, G_PI_2, G_PI);
  cairo_arc(cr, x + radius, y + radius, radius, G_PI, 3 * G_PI_2);
  cairo_close_path(cr);
}

static void _draw_cell(cairo_t *cr,
                       GtkWidget *widget,
                       PangoLayout *layout,
                       const int index)
{
  const _cell_t *cell = &_g.cells[index];
  const dt_app_found_t *found = _found(index);
  const GdkRectangle r = _place(index);
  const double alpha = found->known && !cell->chosen ? 0.4 : 1.0;

  const double x = r.x + PADDING, y = r.y + PADDING, width = r.width - 2 * PADDING;
  if(cell->picture)
  {
    const double pw = gdk_pixbuf_get_width(cell->picture);
    const double ph = gdk_pixbuf_get_height(cell->picture);
    const double scale = MIN(width / pw, PICTURE_HEIGHT / ph);
    cairo_save(cr);
    cairo_translate(cr, x + (width - pw * scale) / 2.0, y + (PICTURE_HEIGHT - ph * scale) / 2.0);
    cairo_scale(cr, scale, scale);
    gdk_cairo_set_source_pixbuf(cr, cell->picture, 0, 0);
    cairo_paint_with_alpha(cr, alpha);
    cairo_restore(cr);
  }
  else
  {
    cairo_rectangle(cr, x, y, width, PICTURE_HEIGHT);
    dt_app_set_source_color(cr, widget, "app_card", 1.0);
    cairo_fill(cr);
    dt_app_set_source_color(cr, widget, "app_rail", 1.0);
    dt_app_icon_paint(cr, DT_APP_ICON_PHOTO, x + width / 2.0 - 10, y + PICTURE_HEIGHT / 2.0 - 10, 20);
  }

  pango_layout_set_text(layout, found->known ? "Déjà importée" : found->name, -1);
  pango_layout_set_width(layout, width * PANGO_SCALE);
  cairo_move_to(cr, x, y + PICTURE_HEIGHT + 4);
  // the text of a known photo stays readable, only its picture is pale
  dt_app_set_source_color(cr, widget, cell->chosen ? "app_white" : "app_muted", 1.0);
  pango_cairo_show_layout(cr, layout);

  if(cell->chosen)
  {
    _rounded(cr, r.x + 1, r.y + 1, r.width - 2, r.height - 2, 5);
    dt_app_set_source_color(cr, widget, "app_white", 1.0);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);
  }
  if(index == _g.cursor && gtk_widget_has_visible_focus(widget))
  {
    _rounded(cr, r.x + 4, r.y + 4, r.width - 8, r.height - 8, 3);
    dt_app_set_source_color(cr, widget, "app_white", 1.0);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);
  }
}

static gboolean _draw(GtkWidget *widget,
                      cairo_t *cr,
                      gpointer data)
{
  GdkRectangle clip;
  if(!_g.count || !gdk_cairo_get_clip_rectangle(cr, &clip)) return FALSE;
  PangoLayout *layout = gtk_widget_create_pango_layout(widget, NULL);
  pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_MIDDLE);
  pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
  // backwards: the last one asked for is read first
  for(int i = _g.count - 1; i >= 0; i--)
  {
    const GdkRectangle r = _place(i);
    if(!gdk_rectangle_intersect(&r, &clip, NULL)) continue;
    if(!_g.cells[i].asked) _ask(i);
    _draw_cell(cr, widget, layout, i);
  }
  g_object_unref(layout);
  return FALSE;
}

/* ---- for the sheet ---- */

GtkWidget *dt_app_import_grid_new(void (*changed)(void))
{
  _g.changed = changed;
  _g.wanted = g_queue_new();
  _g.area = gtk_drawing_area_new();
  gtk_widget_set_name(_g.area, "app-import-photos");
  gtk_widget_set_can_focus(_g.area, TRUE);
  gtk_widget_add_events(_g.area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK
                                 | GDK_KEY_PRESS_MASK);
  atk_object_set_name(gtk_widget_get_accessible(_g.area), "Photos à importer");
  g_signal_connect(_g.area, "draw", G_CALLBACK(_draw), NULL);
  g_signal_connect(_g.area, "size-allocate", G_CALLBACK(_allocated), NULL);
  dt_gui_connect_click(_g.area, _pressed, NULL, NULL);
  dt_gui_connect_key(_g.area, _key, NULL);
  return _g.area;
}

void dt_app_import_grid_set(dt_app_scan_t *scan)
{
  g_mutex_lock(&_g.mutex);
  _g.generation++;
  g_queue_free_full(_g.wanted, _wish_free);
  _g.wanted = g_queue_new();
  g_mutex_unlock(&_g.mutex);
  for(int i = 0; i < _g.count; i++)
    if(_g.cells[i].picture) g_object_unref(_g.cells[i].picture);
  g_free(_g.cells);
  dt_app_scan_free(_g.scan);

  _g.scan = scan;
  _g.count = scan ? scan->photos->len : 0;
  _g.cells = g_new0(_cell_t, MAX(_g.count, 1));
  _g.cursor = _g.anchor = 0;
  _g.dragged_to = FALSE;
  _set_height();
  if(_g.count) _choose(0, _g.count - 1, TRUE);
  gtk_widget_queue_draw(_g.area);
}

const dt_app_scan_t *dt_app_import_grid_scan(void)
{
  return _g.scan;
}

int dt_app_import_grid_chosen(void)
{
  int n = 0;
  for(int i = 0; i < _g.count; i++) n += _g.cells[i].chosen;
  return n;
}

int dt_app_import_grid_new_ones(void)
{
  int n = 0;
  for(int i = 0; i < _g.count; i++) n += !_found(i)->known;
  return n;
}

gboolean dt_app_import_grid_is_chosen(const int index)
{
  return _g.cells[index].chosen;
}

gboolean dt_app_import_grid_all_new_chosen(void)
{
  for(int i = 0; i < _g.count; i++)
    if(!_found(i)->known && !_g.cells[i].chosen) return FALSE;
  return TRUE;
}

void dt_app_import_grid_choose_all(const gboolean chosen)
{
  if(_g.count) _choose(0, _g.count - 1, chosen);
}

GList *dt_app_import_grid_paths(void)
{
  GList *paths = NULL;
  for(int i = _g.count - 1; i >= 0; i--)
    if(_g.cells[i].chosen) paths = g_list_prepend(paths, g_strdup(_found(i)->path));
  return paths;
}

void dt_app_import_grid_describe(GString *json)
{
  g_string_append(json, "\"cells\":[");
  for(int i = 0; i < _g.count; i++)
  {
    const GdkRectangle r = _place(i);
    g_string_append(json, i ? ",{\"name\":" : "{\"name\":");
    dt_app_probe_string(json, _found(i)->name);
    g_string_append_printf(json, ",\"known\":%s,\"chosen\":%s,\"picture\":%s,\"place\":[%d,%d,%d,%d]}",
                           _found(i)->known ? "true" : "false",
                           _g.cells[i].chosen ? "true" : "false",
                           _g.cells[i].picture ? "true" : "false", r.x, r.y, r.width, r.height);
  }
  g_string_append_c(json, ']');
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
