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

#include "gui/app/revue/revue_sheet.h"
#include "gui/app/app_shell.h"

#include <stdlib.h>

#define SIZE 88
#define GAP 14
#define NAME 20
#define ACROSS (2 * SIZE + 2)
#define DOWN (SIZE + NAME + GAP)
#define VISIBLE 300
// about ten windows of them
#define KEPT 300

static struct
{
  GtkWidget *area, *keep;
  GtkAdjustment *place;
  dt_app_pairs_t pairs;
  GHashTable *drawn; // number of the pair -> cairo_surface_t
  int last;
  gint64 longest; // of one drawing, in microseconds
} _p;

static int _columns(void)
{
  return MAX(1, (gtk_widget_get_allocated_width(_p.area) + GAP) / (ACROSS + GAP));
}

static void _measure(void)
{
  const int rows = (_p.pairs.count + _columns() - 1) / _columns();
  const double page = gtk_widget_get_allocated_height(_p.area);
  const double upper = MAX(page, rows * DOWN);
  gtk_adjustment_configure(_p.place, MIN(gtk_adjustment_get_value(_p.place), upper - page), 0.0, upper,
                           DOWN / 2.0, page - DOWN, page);
}

static void _count(void)
{
  int kept = 0;
  for(int i = 0; i < _p.pairs.count; i++) kept += !_p.pairs.list[i].refused;
  gchar *label = g_strdup_printf(kept == 1 ? _p.pairs.keep_one : _p.pairs.keep, kept);
  gtk_button_set_label(GTK_BUTTON(_p.keep), label);
  g_free(label);
  gtk_widget_set_sensitive(_p.keep, kept > 0);
  gtk_widget_queue_draw(_p.area);
}

static cairo_surface_t *_surface(const int index)
{
  cairo_surface_t *surface = g_hash_table_lookup(_p.drawn, GINT_TO_POINTER(index));
  if(surface) return surface;
  if(g_hash_table_size(_p.drawn) >= KEPT) g_hash_table_remove_all(_p.drawn);
  const int fine = gtk_widget_get_scale_factor(_p.area), size = SIZE * fine;
  uint32_t *both = g_new(uint32_t, 2 * (size_t)size * size);
  dt_app_picture_draw(_p.pairs.list[index].picture, _p.pairs.list[index].patch, size, both,
                      both + (size_t)size * size);
  surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, size, 2 * size);
  uint8_t *to = cairo_image_surface_get_data(surface);
  const int stride = cairo_image_surface_get_stride(surface);
  for(int y = 0; y < 2 * size; y++) memcpy(to + (size_t)stride * y, both + (size_t)size * y, 4 * size);
  cairo_surface_mark_dirty(surface);
  cairo_surface_set_device_scale(surface, fine, fine);
  g_free(both);
  g_hash_table_insert(_p.drawn, GINT_TO_POINTER(index), surface);
  return surface;
}

static gboolean _draw(GtkWidget *area,
                      cairo_t *cr,
                      gpointer data)
{
  if(!_p.pairs.count) return FALSE;
  const gint64 start = g_get_monotonic_time();
  const int columns = _columns(), height = gtk_widget_get_allocated_height(area);
  const double shift = gtk_adjustment_get_value(_p.place);
  PangoLayout *text = gtk_widget_create_pango_layout(area, NULL);
  for(int i = MAX(0, (int)(shift / DOWN)) * columns; i < _p.pairs.count; i++)
  {
    const dt_app_pair_t *p = _p.pairs.list + i;
    const double x = i % columns * (ACROSS + GAP), y = i / columns * DOWN - shift;
    if(y > height) break;
    cairo_surface_t *surface = _surface(i);
    for(int after = 0; after < 2; after++)
    {
      cairo_save(cr);
      cairo_rectangle(cr, x + after * (SIZE + 2), y, SIZE, SIZE);
      cairo_clip(cr);
      cairo_set_source_surface(cr, surface, x + after * (SIZE + 2), y - after * SIZE);
      cairo_paint_with_alpha(cr, p->refused ? 0.3 : 1.0);
      cairo_restore(cr);
    }
    if(p->refused)
    {
      cairo_move_to(cr, x + 6, y + SIZE - 6);
      cairo_line_to(cr, x + ACROSS - 6, y + 6);
      dt_app_set_source_color(cr, area, "app_muted", 1.0);
      cairo_set_line_width(cr, 1.5);
      cairo_stroke(cr);
    }
    pango_layout_set_text(text, p->refused ? "Refusée" : p->unsure ? "À vérifier" : "Sûre", -1);
    dt_app_set_source_color(cr, area, p->unsure && !p->refused ? "app_text" : "app_muted", 1.0);
    cairo_move_to(cr, x, y + SIZE + 2);
    pango_cairo_show_layout(cr, text);
  }
  g_object_unref(text);
  _p.longest = MAX(_p.longest, g_get_monotonic_time() - start);
  return FALSE;
}

static void _pressed(GtkGestureSingle *gesture,
                     int clicks,
                     double x,
                     double y,
                     gpointer data)
{
  if(dt_gui_current_button(gesture) != GDK_BUTTON_PRIMARY) return;
  const int columns = _columns(), column = x / (ACROSS + GAP);
  const double down = y + gtk_adjustment_get_value(_p.place);
  const int index = (int)(down / DOWN) * columns + column;
  if(column >= columns || index < 0 || index >= _p.pairs.count) return;
  if((dt_gui_current_state(gesture) & GDK_SHIFT_MASK) && _p.last >= 0)
  {
    // all of the range becomes what the last one clicked is
    const gboolean refused = _p.pairs.list[_p.last].refused;
    for(int i = MIN(index, _p.last); i <= MAX(index, _p.last); i++) _p.pairs.list[i].refused = refused;
  }
  else
    _p.pairs.list[index].refused = !_p.pairs.list[index].refused;
  _p.last = index;
  _count();
}

static void _released(GtkGestureSingle *gesture,
                      int clicks,
                      double x,
                      double y,
                      gpointer data)
{
}

static void _scrolled(GtkEventControllerScroll *controller,
                      double dx,
                      double dy,
                      gpointer data)
{
  gtk_adjustment_set_value(_p.place, gtk_adjustment_get_value(_p.place) + dy * DOWN / 2.0);
}

static void _moved(GtkAdjustment *place,
                   gpointer data)
{
  gtk_widget_queue_draw(_p.area);
}

static void _sized(GtkWidget *area,
                   GdkRectangle *size,
                   gpointer data)
{
  _measure();
}

static GtkWidget *_build(void)
{
  _p.place = gtk_adjustment_new(0, 0, 1, 1, 1, 1);
  _p.area = gtk_drawing_area_new();
  gtk_widget_set_name(_p.area, "app-planche-area");
  gtk_widget_set_size_request(_p.area, -1, VISIBLE);
  gtk_widget_set_hexpand(_p.area, TRUE);
  gtk_widget_set_vexpand(_p.area, TRUE);
  g_signal_connect(G_OBJECT(_p.area), "draw", G_CALLBACK(_draw), NULL);
  g_signal_connect(G_OBJECT(_p.area), "size-allocate", G_CALLBACK(_sized), NULL);
  g_signal_connect(G_OBJECT(_p.place), "value-changed", G_CALLBACK(_moved), NULL);
  dt_gui_connect_click(_p.area, _pressed, _released, NULL);
  dt_gui_connect_scroll(_p.area, GTK_EVENT_CONTROLLER_SCROLL_VERTICAL, _scrolled, NULL);
  GtkWidget *bar = gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL, _p.place);
  GtkWidget *box = dt_gui_vbox(
    dt_app_text_new("Avant à gauche, après à droite, les moins sûres en premier. Clique pour refuser, "
                    "Maj + clic pour une plage.", DT_APP_TEXT_MUTED),
    dt_gui_hbox(_p.area, bar));
  dt_gui_add_class(box, "app-revue-planche");
  gtk_widget_show_all(box);
  return box;
}

static void _cancel_clicked(gpointer data)
{
  dt_app_sheet_close();
}

static void _keep_clicked(gpointer data)
{
  if(_p.pairs.kept) _p.pairs.kept(_p.pairs.list, _p.pairs.count);
  dt_app_sheet_close();
}

static GtkWidget *_build_footer(void)
{
  _p.keep = dt_app_primary_button_new("Garder", _keep_clicked, NULL);
  gtk_widget_set_name(_p.keep, "app-planche-keep");
  GtkWidget *cancel = dt_app_button_new("Annuler", _cancel_clicked, NULL);
  gtk_widget_set_name(cancel, "app-planche-cancel");
  return dt_app_row_new(cancel, _p.keep, NULL);
}

static void _opened(gpointer data)
{
  _p.last = -1;
  _p.longest = 0;
  gtk_adjustment_set_value(_p.place, 0.0);
  _measure();
  _count();
}

static void _closed(void)
{
  g_hash_table_remove_all(_p.drawn);
  void (*closed)(void) = _p.pairs.closed;
  g_free(_p.pairs.list);
  _p.pairs = (dt_app_pairs_t){ 0 };
  if(closed) closed();
}

static int _least_sure(const void *a,
                       const void *b)
{
  const dt_app_pair_t *p = a, *q = b;
  if(p->unsure != q->unsure) return q->unsure - p->unsure;
  if(p->score != q->score) return p->score > q->score ? 1 : -1;
  return p->index - q->index;
}

void dt_app_pairs_open(const dt_app_pairs_t *pairs)
{
  // what was open is closed first: it would take this one with it
  dt_app_sheet_close();
  _p.pairs = *pairs;
  if(_p.pairs.count) qsort(_p.pairs.list, _p.pairs.count, sizeof(dt_app_pair_t), _least_sure);
  dt_app_sheet_open("planche", NULL);
}

void dt_app_pairs_describe(GString *json)
{
  int refused = 0, unsure = 0;
  for(int i = 0; i < _p.pairs.count; i++)
  {
    refused += _p.pairs.list[i].refused;
    unsure += _p.pairs.list[i].unsure;
  }
  g_string_append_printf(json, "{\"count\":%d,\"refused\":%d,\"unsure\":%d,\"columns\":%d,\"ms\":%d}",
                         _p.pairs.count, refused, unsure, _p.area ? _columns() : 0, (int)(_p.longest / 1000));
}

void dt_app_pairs_register(void)
{
  static const dt_app_sheet_t sheet =
  {
    .id = "planche",
    .title = "Planche de contrôle",
    .wide = TRUE,
    .build = _build,
    .build_footer = _build_footer,
    .opened = _opened,
    .closed = _closed,
  };
  _p.drawn = g_hash_table_new_full(NULL, NULL, NULL, (GDestroyNotify)cairo_surface_destroy);
  dt_app_register_sheet(&sheet);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
