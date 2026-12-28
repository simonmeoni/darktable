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

#include "gui/app/masques/masques_stroke.h"
#include "gui/app/masques/masques_modules.h"

#include <math.h>
#include <string.h>

// fewer points: the curve passes through them, and each one costs. The hand
// goes in straight lines between those that were heard
int dt_app_stroke_thin(const float *raw,
                       const int count,
                       const float radius,
                       float *points)
{
  float size[2];
  memcpy(points, raw, 2 * sizeof(float));
  if(count < 2 || !dt_app_mask_photo_size(size)) return 1;
  const float side = MIN(size[0], size[1]), x = size[0] / side, y = size[1] / side;
  float length = 0.0f;
  for(int i = 1; i < count; i++)
    length += hypotf((raw[2 * i] - raw[2 * i - 2]) * x, (raw[2 * i + 1] - raw[2 * i - 1]) * y);
  if(length < 0.1f * radius) return 1;
  const float step = MAX(0.3f * radius, length / (DT_APP_STROKE_MAX - 2));
  int made = 1;
  float next = step, done = 0.0f;
  for(int i = 1; i < count; i++)
  {
    const float *a = raw + 2 * i - 2, *b = raw + 2 * i;
    const float d = hypotf((b[0] - a[0]) * x, (b[1] - a[1]) * y);
    for(; d > 0.0f && next <= done + d && made < DT_APP_STROKE_MAX - 1; next += step, made++)
      for(int k = 0; k < 2; k++) points[2 * made + k] = a[k] + (b[k] - a[k]) * (next - done) / d;
    done += d;
  }
  // it ends where the hand stopped
  if(made > 1 && next - length > 0.7f * step) made--;
  memcpy(points + 2 * made, raw + 2 * (count - 1), 2 * sizeof(float));
  return made + 1;
}

void dt_app_white_on_black(cairo_t *cr,
                           const double width)
{
  cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.55);
  cairo_set_line_width(cr, width + 1.6);
  cairo_stroke_preserve(cr);
  cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
  cairo_set_line_width(cr, width);
  cairo_stroke(cr);
}

void dt_app_stroke_draw(cairo_t *cr,
                        const float *raw,
                        const int count,
                        const float brush,
                        const float soft,
                        const gboolean erasing,
                        const double color[3])
{
  if(!count) return;
  float *points = g_new(float, 2 * count);
  memcpy(points, raw, 2 * count * sizeof(float));
  const float radius = dt_app_length_to_view(points[0], points[1], brush);
  if(dt_app_photo_to_view(points, count))
  {
    cairo_save(cr);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_new_path(cr);
    cairo_move_to(cr, points[0], points[1]);
    if(count == 1) cairo_line_to(cr, points[0], points[1]);
    for(int i = 1; i < count; i++) cairo_line_to(cr, points[2 * i], points[2 * i + 1]);
    if(erasing) cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.35);
    else cairo_set_source_rgba(cr, color[0], color[1], color[2], 0.45);
    // about where half of the effect is
    cairo_set_line_width(cr, radius * (2.0 + soft));
    cairo_stroke(cr);
    cairo_restore(cr);
  }
  g_free(points);
}

void dt_app_stroke_draw_brush(cairo_t *cr,
                              const dt_app_pointer_t *p,
                              const float brush,
                              const float soft,
                              const gboolean erasing)
{
  const double full = dt_app_length_to_view(p->u, p->v, brush);
  const double edge = full * (1.0 + soft);
  if(full <= 3.0) return;
  cairo_new_path(cr);
  cairo_arc(cr, p->x, p->y, edge, 0.0, 2.0 * G_PI);
  dt_app_white_on_black(cr, 1.2);
  if(edge - full > 1.5)
  {
    const double dashes[] = { 3.0, 3.0 };
    cairo_save(cr);
    cairo_set_dash(cr, dashes, 2, 0.0);
    cairo_arc(cr, p->x, p->y, full, 0.0, 2.0 * G_PI);
    dt_app_white_on_black(cr, 0.8);
    cairo_restore(cr);
  }
  if(!erasing) return;
  // a minus sign
  cairo_new_path(cr);
  cairo_move_to(cr, p->x - 4.0, p->y);
  cairo_line_to(cr, p->x + 4.0, p->y);
  dt_app_white_on_black(cr, 1.4);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
