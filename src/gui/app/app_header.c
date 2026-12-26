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

#include "gui/app/app_format.h"
#include "gui/app/app_internal.h"
#include "common/image_cache.h"
#include "common/utility.h"
#include "control/control.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "develop/frame.h"
#include "gui/gtk.h"

#include <math.h>

#define HEIGHT 84
#define BINS 128

static struct
{
  GtkWidget *plot, *iso, *focal, *aperture, *speed;
  float bins[4][BINS]; // red, green, blue, gray: 0 to 1
  gboolean known;
} _h;

// the small preview: what is seen on screen, in the colors of the screen
static gboolean _read_preview(void)
{
  dt_dev_pixelpipe_t *pipe = darktable.develop ? darktable.develop->preview_pipe : NULL;
  if(!dt_app_in_darkroom() || !pipe) return FALSE;

  dt_pthread_mutex_lock(&pipe->backbuf_mutex);
  dt_frame_t *frame = dt_frame_ref(pipe->frame);
  dt_pthread_mutex_unlock(&pipe->backbuf_mutex);
  cairo_surface_t *surface = frame ? dt_frame_surface(frame, NULL) : NULL;
  if(!surface)
  {
    dt_frame_unref(frame);
    return FALSE;
  }

  uint32_t count[4][BINS] = { { 0 } };
  const int width = cairo_image_surface_get_width(surface);
  const int height = cairo_image_surface_get_height(surface);
  const int stride = cairo_image_surface_get_stride(surface);
  const uint8_t *pixels = cairo_image_surface_get_data(surface);
  for(int y = 0; y < height; y++)
  {
    const uint32_t *row = (const uint32_t *)(pixels + (size_t)y * stride);
    for(int x = 0; x < width; x++)
    {
      const int r = (row[x] >> 16) & 0xff, g = (row[x] >> 8) & 0xff, b = row[x] & 0xff;
      count[0][r / 2]++;
      count[1][g / 2]++;
      count[2][b / 2]++;
      count[3][(54 * r + 183 * g + 19 * b) / 512]++;
    }
  }
  dt_frame_unref(frame);

  // the two ends hold all that is clipped: they must not flatten the rest
  uint32_t top = 0;
  for(int c = 0; c < 4; c++)
    for(int i = 1; i < BINS - 1; i++) top = MAX(top, count[c][i]);
  if(!top) return FALSE;
  for(int c = 0; c < 4; c++)
    for(int i = 0; i < BINS; i++)
      _h.bins[c][i] = MIN(1.0f, sqrtf((float)count[c][i] / top));
  return TRUE;
}

static void _curve(cairo_t *cr,
                   const float *bins,
                   const double width,
                   const double height)
{
  for(int i = 0; i < BINS; i++)
    cairo_line_to(cr, i * width / (BINS - 1), height - 1.0 - bins[i] * (height - 8.0));
}

static gboolean _draw(GtkWidget *widget,
                      cairo_t *cr,
                      gpointer data)
{
  const double width = gtk_widget_get_allocated_width(widget);
  const double height = gtk_widget_get_allocated_height(widget);
  dt_app_set_source_color(cr, widget, "app_histogram", 1.0);
  cairo_paint(cr);
  if(!_h.known) return FALSE;

  cairo_move_to(cr, 0, height);
  _curve(cr, _h.bins[3], width, height);
  cairo_line_to(cr, width, height);
  cairo_close_path(cr);
  dt_app_set_source_color(cr, widget, "app_histogram_fill", 1.0);
  cairo_fill(cr);

  static const char *const colors[] = { "app_red", "app_green", "app_blue" };
  cairo_set_line_width(cr, 1.0);
  for(int c = 0; c < 3; c++)
  {
    _curve(cr, _h.bins[c], width, height);
    dt_app_set_source_color(cr, widget, colors[c], 0.8);
    cairo_stroke(cr);
  }
  return FALSE;
}

static void _preview_done(gpointer instance,
                          gpointer data)
{
  if(!gtk_widget_get_mapped(_h.plot)) return;
  _h.known = _read_preview();
  gtk_widget_queue_draw(_h.plot);
}

static void _set(GtkWidget *label,
                 gchar *text)
{
  gtk_label_set_text(GTK_LABEL(label), text ? text : "");
  g_free(text);
}

void dt_app_header_update(void)
{
  if(dt_app_view() != DT_APP_PHOTO) return;
  dt_image_t *image = dt_image_cache_get(dt_app_photo(), 'r');
  if(!image) return;
  const float iso = image->exif_iso, focal = image->exif_focal_length;
  const float aperture = image->exif_aperture, exposure = image->exif_exposure;
  dt_image_cache_read_release(image);

  _set(_h.iso, iso > 0.0f ? g_strdup_printf("ISO %.0f", iso) : NULL);
  _set(_h.focal, focal > 0.0f ? g_strdup_printf("%.0f mm", focal) : NULL);
  char f[DT_APP_FORMAT_MAX] = "";
  if(aperture > 0.0f) dt_app_format_aperture(f, sizeof(f), aperture);
  _set(_h.aperture, g_strdup(f));
  _set(_h.speed, exposure > 0.0f ? dt_util_format_exposure(exposure) : NULL);
}

GtkWidget *dt_app_header_new(void)
{
  _h.plot = gtk_drawing_area_new();
  gtk_widget_set_name(_h.plot, "app-histogram");
  gtk_widget_set_size_request(_h.plot, -1, HEIGHT);
  g_signal_connect(_h.plot, "draw", G_CALLBACK(_draw), NULL);

  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  dt_gui_add_class(row, "app-exif");
  gtk_box_set_homogeneous(GTK_BOX(row), FALSE);
  GtkWidget **labels[] = { &_h.iso, &_h.focal, &_h.aperture, &_h.speed };
  for(int i = 0; i < 4; i++)
  {
    *labels[i] = gtk_label_new("");
    // the first at the left edge, the last at the right one
    gtk_widget_set_halign(*labels[i], i == 0 ? GTK_ALIGN_START
                                      : i == 3 ? GTK_ALIGN_END : GTK_ALIGN_CENTER);
    dt_gui_box_add(row, dt_gui_expand(*labels[i]));
  }

  GtkWidget *header = dt_gui_vbox(_h.plot, row);
  gtk_widget_set_name(header, "app-header");
  gtk_widget_show_all(header);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_PREVIEW_PIPE_FINISHED, _preview_done, NULL);
  return header;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
