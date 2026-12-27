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

#include "gui/app/reglages/reglages_panel.h"

#include "gui/app/app_shell.h"

#include <math.h>

#define MARGIN 7.0       // for the points at the ends
#define REACH 0.07       // of the side: a press nearer than that takes the point
#define POINT_RADIUS 5.5

static struct
{
  GtkWidget *channels, *area;
  dt_app_channel_t channel;
  int point;        // held, -1: none
  double x, y;      // where it was pressed
  gboolean removed; // by this press: the drag that follows is not for it
} _c = { .point = -1 };

static dt_app_curve_t *_curve(void)
{
  dt_app_photo_settings_t *p = dt_app_reglages_state();
  return p ? &p->s.curve[_c.channel] : NULL;
}

static double _side(GtkWidget *area)
{
  return MIN(gtk_widget_get_allocated_width(area), gtk_widget_get_allocated_height(area))
         - 2.0 * MARGIN;
}

void dt_app_curve_redraw(void)
{
  if(_c.area) gtk_widget_queue_draw(_c.area);
}

static gboolean _draw(GtkWidget *area,
                      cairo_t *cr,
                      gpointer data)
{
  static const char *const colors[DT_APP_CURVES] = { "app_text", "app_red", "app_green",
                                                     "app_blue" };
  const double side = _side(area);
  cairo_translate(cr, MARGIN, MARGIN);
  dt_app_set_source_color(cr, area, "app_hover", 1.0);
  cairo_set_line_width(cr, 1.0);
  for(int i = 0; i <= 4; i++)
  {
    const double at = floor(i * side / 4.0) + 0.5;
    cairo_move_to(cr, at, 0.0);
    cairo_line_to(cr, at, side);
    cairo_move_to(cr, 0.0, at);
    cairo_line_to(cr, side, at);
  }
  cairo_stroke(cr);

  const dt_app_curve_t *c = _curve();
  if(!c) return FALSE;
  const int steps = MAX(2, (int)(side / 2.0));
  for(int i = 0; i <= steps; i++)
  {
    const double x = (double)i / steps;
    cairo_line_to(cr, x * side, (1.0 - dt_app_curve_value(c, x)) * side);
  }
  dt_app_set_source_color(cr, area, colors[_c.channel], 1.0);
  cairo_set_line_width(cr, 2.0);
  cairo_stroke(cr);

  for(int i = 0; i < c->count; i++)
  {
    cairo_arc(cr, c->x[i] * side, (1.0 - c->y[i]) * side, POINT_RADIUS, 0.0, 2.0 * M_PI);
    dt_app_set_source_color(cr, area, "app_panel", 1.0);
    cairo_fill_preserve(cr);
    dt_app_set_source_color(cr, area, "app_white", 1.0);
    cairo_stroke(cr);
  }
  return FALSE;
}

static void _place(const double x,
                   const double y,
                   float *u,
                   float *v)
{
  const double side = _side(_c.area);
  *u = CLAMP((x - MARGIN) / side, 0.0, 1.0);
  *v = CLAMP(1.0 - (y - MARGIN) / side, 0.0, 1.0);
}

static int _point_at(const dt_app_curve_t *c,
                     const float u,
                     const float v)
{
  int best = -1;
  float nearest = REACH;
  for(int i = 0; i < c->count; i++)
  {
    const float d = hypotf(c->x[i] - u, c->y[i] - v);
    if(d < nearest)
    {
      nearest = d;
      best = i;
    }
  }
  return best;
}

static guint32 _part(void)
{
  return DT_APP_PART_BIT(dt_app_curve_part(_c.channel));
}

static void _drag_begin(GtkGestureDrag *gesture,
                        const double x,
                        const double y,
                        gpointer data)
{
  dt_gui_claim(gesture);
  dt_app_curve_t *c = _curve();
  if(!c || _c.removed) return;
  float u, v;
  _place(x, y, &u, &v);
  _c.x = x;
  _c.y = y;
  _c.point = _point_at(c, u, v);
  if(_c.point >= 0) return;
  if(c->count >= DT_APP_CURVE_POINTS)
  {
    dt_app_toast("16 points au plus");
    return;
  }
  _c.point = dt_app_curve_add(c, u, v);
  if(_c.point >= 0) dt_app_reglages_move(_part());
}

static void _drag_update(GtkGestureDrag *gesture,
                         const double dx,
                         const double dy,
                         gpointer data)
{
  dt_app_curve_t *c = _curve();
  if(!c || _c.point < 0 || _c.point >= c->count) return;
  float u, v;
  _place(_c.x + dx, _c.y + dy, &u, &v);
  const float x = c->x[_c.point], y = c->y[_c.point];
  dt_app_curve_move(c, _c.point, u, v);
  if(c->x[_c.point] != x || c->y[_c.point] != y) dt_app_reglages_move(_part());
}

static void _drag_end(GtkGestureDrag *gesture,
                      const double dx,
                      const double dy,
                      gpointer data)
{
  if(_c.point >= 0) dt_app_reglages_end();
  _c.point = -1;
  _c.removed = FALSE;
}

static void _pressed(GtkGestureSingle *gesture,
                     const int n_press,
                     const double x,
                     const double y,
                     gpointer data)
{
  dt_app_curve_t *c = _curve();
  if(!c || n_press != 2 || dt_gui_current_button(gesture) != GDK_BUTTON_PRIMARY) return;
  float u, v;
  _place(x, y, &u, &v);
  const int point = _point_at(c, u, v);
  if(!dt_app_curve_remove(c, point)) return;
  // the drag of the same press may have begun already
  _c.point = -1;
  _c.removed = TRUE;
  dt_app_reglages_write(_part());
  dt_app_reglages_end();
}

static void _channel_chosen(const int index,
                            gpointer data)
{
  dt_app_reglages_end();
  _c.channel = index;
  dt_app_curve_redraw();
}

GtkWidget *dt_app_curve_new(void)
{
  static const char *const names[DT_APP_CURVES] = { "RVB", "Rouge", "Vert", "Bleu" };
  _c.channels = dt_app_segmented_new(names, DT_APP_CURVES, 0, _channel_chosen, NULL);
  gtk_widget_set_name(_c.channels, "app-reglages-canaux");
  _c.area = gtk_drawing_area_new();
  gtk_widget_set_size_request(_c.area, 250, 250);
  gtk_widget_set_halign(_c.area, GTK_ALIGN_CENTER);
  gtk_widget_set_name(_c.area, "app-reglages-dessin");
  dt_gui_add_class(_c.area, "app-reglages-courbe");
  atk_object_set_name(gtk_widget_get_accessible(_c.area), "Courbe de tons");
  gtk_widget_add_events(_c.area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK
                                 | GDK_POINTER_MOTION_MASK);
  g_signal_connect(_c.area, "draw", G_CALLBACK(_draw), NULL);
  GtkGesture *drag = dt_gui_connect_drag(_c.area, _drag_begin, _drag_end, _drag_update,
                                         (gpointer)NULL);
  GtkGestureSingle *click = dt_gui_connect_click(_c.area, _pressed, NULL, (gpointer)NULL);
  // grouped: the drag claims the press, which would cancel the double click
  gtk_gesture_group(drag, GTK_GESTURE(click));

  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  dt_gui_box_add(box, _c.channels, _c.area,
                 dt_app_text_new("Clique pour ajouter un point, double-clic pour l’enlever.",
                                 DT_APP_TEXT_MUTED));
  return box;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
