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

#include "gui/app/revue/revue_mosaic.h"
#include "gui/app/app_shell.h"
#include "gui/gtk.h"

#define GAP 14
#define TITLE 26
#define VISIBLE 300

static void _measure(dt_app_mosaic_t *t)
{
  const dt_app_mosaic_kind_t *kind = t->kind;
  const int width = gtk_widget_get_allocated_width(t->area);
  const int columns = MAX(1, (width + GAP) / (kind->width + GAP));
  if(columns != t->columns || t->measured != t->count)
  {
    t->top = g_renew(int, t->top, t->count + 1);
    t->left = g_renew(int, t->left, t->count + 1);
    int y = 0, column = 0;
    for(int i = 0; i < t->count; i++)
    {
      const gboolean titled = kind->group && kind->group(i);
      if(i && (titled || column == columns))
      {
        y += kind->height + GAP;
        column = 0;
      }
      if(titled) y += TITLE;
      t->top[i] = y;
      t->left[i] = column++ * (kind->width + GAP);
    }
    t->top[t->count] = t->count ? y + kind->height + GAP : 0;
    t->columns = columns;
    t->measured = t->count;
  }
  const double page = gtk_widget_get_allocated_height(t->area);
  const double upper = MAX(page, t->top[t->count]);
  gtk_adjustment_configure(t->place, MIN(gtk_adjustment_get_value(t->place), upper - page), 0.0, upper,
                           kind->height / 2.0, MAX(1.0, page - kind->height), page);
}

// the first one that is not all above y
static int _first(const dt_app_mosaic_t *t,
                  const double y)
{
  int from = 0, to = t->count;
  while(from < to)
  {
    const int middle = (from + to) / 2;
    if(t->top[middle] + t->kind->height < y)
      from = middle + 1;
    else
      to = middle;
  }
  return from;
}

static gboolean _draw(GtkWidget *area,
                      cairo_t *cr,
                      gpointer data)
{
  dt_app_mosaic_t *t = data;
  if(!t->count || t->measured != t->count) return FALSE;
  const gint64 start = g_get_monotonic_time();
  const double shift = gtk_adjustment_get_value(t->place);
  const int height = gtk_widget_get_allocated_height(area);
  PangoLayout *text = gtk_widget_create_pango_layout(area, NULL);
  for(int i = _first(t, shift); i < t->count && t->top[i] - TITLE - shift < height; i++)
  {
    const char *title = t->kind->group ? t->kind->group(i) : NULL;
    if(title)
    {
      pango_layout_set_text(text, title, -1);
      dt_app_set_source_color(cr, area, "app_text", 1.0);
      cairo_move_to(cr, 0, t->top[i] - TITLE + 2 - shift);
      pango_cairo_show_layout(cr, text);
    }
    cairo_save(cr);
    cairo_translate(cr, t->left[i], t->top[i] - shift);
    t->kind->draw(cr, area, i);
    cairo_restore(cr);
  }
  g_object_unref(text);
  t->longest = MAX(t->longest, g_get_monotonic_time() - start);
  return FALSE;
}

static void _pressed(GtkGestureSingle *gesture,
                     int clicks,
                     double x,
                     double y,
                     gpointer data)
{
  dt_app_mosaic_t *t = data;
  if(dt_gui_current_button(gesture) != GDK_BUTTON_PRIMARY || t->measured != t->count) return;
  const double down = y + gtk_adjustment_get_value(t->place);
  for(int i = _first(t, down); i < t->count && t->top[i] <= down; i++)
  {
    if(x < t->left[i] || x >= t->left[i] + t->kind->width) continue;
    if((dt_gui_current_state(gesture) & GDK_SHIFT_MASK) && t->last >= 0)
      t->kind->range(t->last, i);
    else
      t->kind->clicked(i);
    t->last = i;
    gtk_widget_queue_draw(t->area);
    return;
  }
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
  dt_app_mosaic_t *t = data;
  gtk_adjustment_set_value(t->place, gtk_adjustment_get_value(t->place) + dy * (t->kind->height + GAP) / 2.0);
}

static void _moved(GtkAdjustment *place,
                   gpointer data)
{
  gtk_widget_queue_draw(((dt_app_mosaic_t *)data)->area);
}

static void _sized(GtkWidget *area,
                   GdkRectangle *size,
                   gpointer data)
{
  _measure(data);
}

GtkWidget *dt_app_mosaic_new(dt_app_mosaic_t *t,
                            const dt_app_mosaic_kind_t *kind)
{
  *t = (dt_app_mosaic_t){ .kind = kind, .last = -1, .measured = -1 };
  t->place = gtk_adjustment_new(0, 0, 1, 1, 1, 1);
  t->area = gtk_drawing_area_new();
  gtk_widget_set_name(t->area, kind->name);
  gtk_widget_set_size_request(t->area, -1, VISIBLE);
  gtk_widget_set_hexpand(t->area, TRUE);
  gtk_widget_set_vexpand(t->area, TRUE);
  g_signal_connect(G_OBJECT(t->area), "draw", G_CALLBACK(_draw), t);
  g_signal_connect(G_OBJECT(t->area), "size-allocate", G_CALLBACK(_sized), t);
  g_signal_connect(G_OBJECT(t->place), "value-changed", G_CALLBACK(_moved), t);
  dt_gui_connect_click(t->area, _pressed, _released, t);
  dt_gui_connect_scroll(t->area, GTK_EVENT_CONTROLLER_SCROLL_VERTICAL, _scrolled, t);
  return dt_gui_hbox(t->area, gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL, t->place));
}

void dt_app_mosaic_set(dt_app_mosaic_t *t,
                      const int count)
{
  t->count = count;
  t->last = t->measured = -1;
  t->longest = 0;
  gtk_adjustment_set_value(t->place, 0.0);
  _measure(t);
  gtk_widget_queue_draw(t->area);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
