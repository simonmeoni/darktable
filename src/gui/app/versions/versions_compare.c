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

#include "gui/app/versions/versions_compare.h"
#include "common/colorspaces.h"
#include "control/control.h"
#include "control/jobs.h"
#include "develop/develop.h"
#include "gui/app/app_internal.h"
#include "gui/draw.h"
#include "views/view.h"

#include <math.h>

#define NEAR_LINE 12.0

static struct
{
  dt_imgid_t version;
  gboolean plain;     // it is the open photo, without the retouch
  uint64_t history;   // that one follows the settings
  char *name;
  double split; // 0 to 1 over the view
  gboolean dragging;
  int width, height;
  // the zoom and the place the frame is for, those the photo has
  dt_view_context_t made_for, seen;
  dt_frame_t *frame;
  int asked;    // number of the last computation: the others are too late
  gboolean computing;
  guint wait_id;
} _p = { .version = NO_IMGID, .split = 0.5 };

typedef struct _work_t
{
  int number;
  dt_imgid_t version;
  gboolean plain;
  int width, height;
  dt_view_context_t context;
  dt_display_output_t output;
  dt_frame_t *frame;
} _work_t;

static void _compute(void);

static gboolean _computed(gpointer data)
{
  _work_t *work = data;
  _p.computing = FALSE;
  if(work->number == _p.asked && dt_is_valid_imgid(_p.version) && work->frame)
  {
    dt_frame_unref(_p.frame);
    _p.frame = work->frame;
    _p.made_for = work->context;
    dt_app_canvas_redraw();
  }
  else
  {
    dt_frame_unref(work->frame);
    if(work->number != _p.asked && dt_is_valid_imgid(_p.version)) _compute();
  }
  g_free(work);
  return G_SOURCE_REMOVE;
}

static int32_t _run(dt_job_t *job)
{
  _work_t *work = g_memdup(dt_control_job_get_params(job), sizeof(_work_t));
  // the smoothing of the skin, "atrous" in the app, is done in the same panel.
  // The list is freed by dt_dev_image(), not its words
  GList *without = NULL;
  static const char *const retouch[] = { "retouch", "spots", "atrous" };
  for(int i = 0; work->plain && i < G_N_ELEMENTS(retouch); i++)
    without = g_list_prepend(without, (gpointer)retouch[i]);
  work->frame = dt_dev_image(work->version, work->width, work->height, FALSE, -1, -1, without,
                             DT_DEVICE_NONE, FALSE, &work->output);
  g_idle_add(_computed, work);
  return 0;
}

static void _compute(void)
{
  _p.asked++;
  // one at a time: the next one starts when it ends
  if(_p.computing || _p.width < 1) return;
  _p.computing = TRUE;
  // it is read from the library
  if(_p.plain) dt_dev_write_history(darktable.develop);
  _work_t *work = g_new0(_work_t, 1);
  work->number = _p.asked;
  work->version = _p.version;
  work->plain = _p.plain;
  work->width = _p.width;
  work->height = _p.height;
  work->context = _p.seen;
  dt_colorspaces_get_display_output(DT_COLORSPACE_DISPLAY, &work->output);
  dt_job_t *job = dt_control_job_create(_run, "app compare with a version");
  dt_control_job_set_params(job, work, g_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_FG, job);
}

static gboolean _settled(gpointer data)
{
  _p.wait_id = 0;
  if(dt_is_valid_imgid(_p.version)) _compute();
  return G_SOURCE_REMOVE;
}

/* ---- on the photo ---- */

static gboolean _give_way(gpointer data)
{
  dt_app_versions_compare_end();
  return G_SOURCE_REMOVE;
}

static void _draw(cairo_t *cr,
                  const int width,
                  const int height,
                  const dt_app_pointer_t *p)
{
  // "Avant / après" was asked for since: one line at a time
  if(dt_app_comparing())
  {
    g_idle_add(_give_way, NULL);
    return;
  }
  const dt_view_context_t context = dt_view_get_context_hash();
  const uint64_t history = _p.plain ? dt_app_history_hash() : 0;
  if(context != _p.seen || width != _p.width || height != _p.height || history != _p.history)
  {
    _p.history = history;
    _p.seen = context;
    _p.width = width;
    _p.height = height;
    // while the photo moves nothing is computed
    if(_p.wait_id) g_source_remove(_p.wait_id);
    _p.wait_id = g_timeout_add(150, _settled, NULL);
  }

  const double x = round(_p.split * width);
  GtkWidget *center = dt_ui_center(darktable.gui->ui);
  if(_p.frame)
  {
    cairo_save(cr);
    cairo_rectangle(cr, 0, 0, x, height);
    cairo_clip(cr);
    dt_app_set_source_color(cr, center, "app_photo", 1.0);
    cairo_paint(cr);
    dt_view_paint_surface(cr, width, height, &darktable.develop->full, DT_WINDOW_MAIN, _p.frame);
    cairo_restore(cr);
  }

  dt_app_set_source_color(cr, center, "app_white", 0.9);
  cairo_set_line_width(cr, 1.5);
  cairo_move_to(cr, x, 0);
  cairo_line_to(cr, x, height);
  cairo_stroke(cr);

  PangoLayout *layout = gtk_widget_create_pango_layout(center, _p.frame ? _p.name : "Calcul…");
  int w = 0, h = 0;
  pango_layout_get_pixel_size(layout, &w, &h);
  const double left = MAX(6.0, x - w - 22.0);
  dt_app_set_source_color(cr, center, "app_panel", 0.85);
  cairo_rectangle(cr, left, 10, w + 16, h + 8);
  cairo_fill(cr);
  dt_app_set_source_color(cr, center, "app_text", 1.0);
  cairo_move_to(cr, left + 8, 14);
  pango_cairo_show_layout(cr, layout);
  g_object_unref(layout);
}

static gboolean _on_line(const dt_app_pointer_t *p)
{
  return p && fabs(p->x - _p.split * _p.width) < NEAR_LINE;
}

static gboolean _pressed(const dt_app_pointer_t *p)
{
  _p.dragging = p->button == GDK_BUTTON_PRIMARY && _on_line(p);
  return _p.dragging;
}

static gboolean _moved(const dt_app_pointer_t *p)
{
  if(!_p.dragging) return FALSE;
  _p.split = CLAMP(p->x / MAX(1, _p.width), 0.02, 0.98);
  dt_app_canvas_redraw();
  return TRUE;
}

static void _released(const dt_app_pointer_t *p)
{
  _p.dragging = FALSE;
}

static const char *_cursor(const dt_app_pointer_t *p)
{
  return _p.dragging || _on_line(p) ? "col-resize" : NULL;
}

static const dt_app_canvas_t _canvas =
{
  .pressed = _pressed,
  .moved = _moved,
  .released = _released,
  .draw = _draw,
  .cursor = _cursor,
};

gboolean dt_app_versions_compare_end(void)
{
  if(!dt_is_valid_imgid(_p.version)) return FALSE;
  _p.version = NO_IMGID;
  _p.asked++;
  if(_p.wait_id) g_source_remove(_p.wait_id);
  _p.wait_id = 0;
  dt_frame_unref(_p.frame);
  _p.frame = NULL;
  dt_app_canvas_pop(&_canvas);
  dt_app_canvas_redraw();
  dt_app_refresh();
  return TRUE;
}

static void _compare(const dt_imgid_t version,
                     const gboolean plain,
                     const char *name)
{
  const gboolean again = version == _p.version && plain == _p.plain;
  dt_app_versions_compare_end();
  if(again || !dt_app_in_darkroom()) return;
  // two lines on one photo would not say what is compared
  if(dt_app_comparing()) dt_app_command_run("avant-apres");
  _p.version = version;
  _p.plain = plain;
  g_free(_p.name);
  _p.name = g_strdup(name);
  _p.split = 0.5;
  _p.width = 0;
  dt_app_canvas_push(&_canvas);
  dt_app_canvas_redraw();
  dt_app_refresh();
}

void dt_app_versions_compare(const dt_imgid_t version,
                             const char *name)
{
  _compare(version, FALSE, name);
}

void dt_app_compare_without_retouch(void)
{
  _compare(darktable.develop->image_storage.id, TRUE, "Sans la retouche");
}

gboolean dt_app_compares_without_retouch(void)
{
  return dt_is_valid_imgid(_p.version) && _p.plain;
}

dt_imgid_t dt_app_versions_compared(void)
{
  return _p.plain ? NO_IMGID : _p.version;
}

gboolean dt_app_versions_compare_ready(void)
{
  return dt_is_valid_imgid(_p.version) && _p.frame && _p.made_for == _p.seen && !_p.wait_id
         && !_p.computing;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
