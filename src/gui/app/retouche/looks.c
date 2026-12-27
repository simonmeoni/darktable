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

#include "gui/app/retouche/looks.h"
#include "common/colorspaces.h"
#include "control/jobs.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "develop/frame.h"
#include "develop/pixelpipe_hb.h"
#include "gui/app/app_shell.h"
#include "gui/app/retouche/brush.h"
#include "gui/app/retouche/screen.h"
#include "views/view.h"

static struct
{
  gboolean listening;

  float threshold;
  gboolean computing, again;
  cairo_surface_t *gray;
  float center[2], scale; // u, v of its middle; pixels of it for one of the photo

  gboolean original_shown, original_computing;
  dt_frame_t *original;
  dt_imgid_t original_imgid;
  dt_view_context_t original_context;
} _l;

/* ---- the defects ---- */

typedef struct _reveal_t
{
  dt_frame_t *frame;
  float threshold;
  float center[2], scale;
  int radius;
  cairo_surface_t *gray;
} _reveal_t;

static void _reveal_free(void *data)
{
  _reveal_t *r = data;
  dt_frame_unref(r->frame);
  if(r->gray) cairo_surface_destroy(r->gray);
  g_free(r);
}

static void _start_reveal(void);

static gboolean _reveal_done(gpointer data)
{
  _reveal_t *r = data;
  _l.computing = FALSE;
  if(_l.threshold > 0.0f && r->gray)
  {
    if(_l.gray) cairo_surface_destroy(_l.gray);
    _l.gray = r->gray;
    r->gray = NULL;
    memcpy(_l.center, r->center, sizeof(_l.center));
    _l.scale = r->scale;
    dt_app_canvas_redraw();
  }
  _reveal_free(r);
  if(_l.again) _start_reveal();
  return G_SOURCE_REMOVE;
}

static int32_t _reveal_job(dt_job_t *job)
{
  _reveal_t *r = dt_control_job_get_params(job);
  cairo_surface_t *photo = dt_frame_surface(r->frame, NULL);
  const int width = cairo_image_surface_get_width(photo);
  const int height = cairo_image_surface_get_height(photo);
  float *gray = malloc(sizeof(float) * MAX(1, (size_t)width * height));
  r->gray = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
  uint8_t *out = cairo_image_surface_get_data(r->gray);
  if(gray && out)
  {
    dt_app_reveal(cairo_image_surface_get_data(photo), cairo_image_surface_get_stride(photo),
                  width, height, r->radius, r->threshold, gray);
    const int stride = cairo_image_surface_get_stride(r->gray);
    for(int y = 0; y < height; y++)
      for(int x = 0; x < width; x++)
        memset(out + (size_t)y * stride + 4 * x,
               (int)(255.0f * gray[(size_t)y * width + x] + 0.5f), 4);
    cairo_surface_mark_dirty(r->gray);
  }
  free(gray);
  _reveal_t *result = g_new(_reveal_t, 1);
  *result = *r;
  r->frame = NULL;
  r->gray = NULL;
  g_main_context_invoke(NULL, _reveal_done, result);
  return 0;
}

static void _start_reveal(void)
{
  _l.again = _l.computing;
  if(_l.computing || !(_l.threshold > 0.0f) || !dt_is_valid_imgid(dt_app_photo())) return;
  dt_dev_pixelpipe_t *pipe = darktable.develop->full.pipe;
  dt_frame_t *frame = pipe->loading || pipe->output_imgid != dt_app_photo()
    ? NULL : dt_dev_pixelpipe_frame(pipe);
  int width, height;
  if(!frame || !dt_frame_surface(frame, NULL) || !dt_app_photo_size(&width, &height))
  {
    dt_frame_unref(frame);
    return;
  }
  _reveal_t *r = g_new0(_reveal_t, 1);
  r->frame = frame;
  r->threshold = _l.threshold;
  const dt_frame_geometry_t *g = dt_frame_geometry(frame);
  r->center[0] = g->zoom_pos[0] / width;
  r->center[1] = g->zoom_pos[1] / height;
  r->scale = g->scale;
  // about the largest dust, on screen
  r->radius = CLAMP((int)(0.008f * MIN(width, height) * g->scale), 6, 40);
  _l.computing = TRUE;
  dt_job_t *job = dt_control_job_create(_reveal_job, "app: reveal defects");
  if(!job)
  {
    _l.computing = FALSE;
    _reveal_free(r);
    return;
  }
  dt_control_job_set_params(job, r, _reveal_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_FG, job);
}

static void _photo_computed(gpointer instance,
                            gpointer data)
{
  if(_l.threshold > 0.0f) _start_reveal();
}

void dt_app_looks_reveal(const float threshold)
{
  _l.threshold = threshold;
  if(threshold > 0.0f)
  {
    if(!_l.listening)
      DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_UI_PIPE_FINISHED, _photo_computed, NULL);
    _l.listening = TRUE;
    _start_reveal();
  }
  else if(_l.gray)
  {
    cairo_surface_destroy(_l.gray);
    _l.gray = NULL;
  }
  dt_app_canvas_redraw();
}

gboolean dt_app_looks_revealing(void)
{
  return _l.threshold > 0.0f;
}

/* ---- the original ---- */

typedef struct _original_t
{
  dt_imgid_t imgid;
  int width, height;
  dt_view_context_t context;
  dt_display_output_t output;
  dt_frame_t *frame;
} _original_t;

static void _start_original(void);

static gboolean _original_done(gpointer data)
{
  _original_t *o = data;
  _l.original_computing = FALSE;
  dt_frame_unref(_l.original);
  _l.original = o->frame;
  _l.original_imgid = o->imgid;
  _l.original_context = o->context;
  g_free(o);
  if(_l.original_shown)
  {
    _start_original();
    dt_app_canvas_redraw();
  }
  return G_SOURCE_REMOVE;
}

static int32_t _original_job(dt_job_t *job)
{
  _original_t *o = g_new(_original_t, 1);
  *o = *(_original_t *)dt_control_job_get_params(job);
  // as "Avant / après" does (libs/snapshots.c)
  o->frame = dt_dev_image(o->imgid, o->width, o->height, FALSE, 0, -1, NULL, DT_DEVICE_NONE, FALSE,
                          &o->output);
  g_main_context_invoke(NULL, _original_done, o);
  return 0;
}

gboolean dt_app_looks_original_ready(void)
{
  return _l.original && _l.original_imgid == dt_app_photo()
         && _l.original_context == dt_view_get_context_hash();
}

static void _start_original(void)
{
  if(_l.original_computing || dt_app_looks_original_ready() || !dt_is_valid_imgid(dt_app_photo()))
    return;
  const dt_dev_viewport_t *port = &darktable.develop->full;
  _original_t *o = g_new0(_original_t, 1);
  o->imgid = dt_app_photo();
  o->width = port->orig_width;
  o->height = port->orig_height;
  o->context = dt_view_get_context_hash();
  dt_colorspaces_get_display_output(DT_COLORSPACE_DISPLAY, &o->output);
  dt_job_t *job = dt_control_job_create(_original_job, "app: original");
  if(!job)
  {
    g_free(o);
    return;
  }
  _l.original_computing = TRUE;
  dt_control_job_set_params(job, o, g_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_FG, job);
}

void dt_app_looks_original(const gboolean shown)
{
  _l.original_shown = shown;
  if(shown) _start_original();
  dt_app_canvas_redraw();
}

/* ---- both ---- */

gboolean dt_app_looks_draw(cairo_t *cr,
                           const int width,
                           const int height)
{
  if(_l.original_shown && dt_app_looks_original_ready())
  {
    dt_view_paint_surface(cr, width, height, &darktable.develop->full, DT_WINDOW_MAIN, _l.original);
    return TRUE;
  }
  if(!_l.gray || !(_l.threshold > 0.0f)) return FALSE;
  float at[2] = { _l.center[0], _l.center[1] };
  if(!dt_app_photo_to_screen(at, 1)) return FALSE;
  const float scale = dt_app_screen_scale() / _l.scale;
  cairo_save(cr);
  cairo_translate(cr, at[0], at[1]);
  cairo_scale(cr, scale, scale);
  cairo_set_source_surface(cr, _l.gray, -0.5 * cairo_image_surface_get_width(_l.gray),
                           -0.5 * cairo_image_surface_get_height(_l.gray));
  cairo_paint(cr);
  cairo_restore(cr);
  return TRUE;
}

void dt_app_looks_stop(void)
{
  if(_l.listening) DT_CONTROL_SIGNAL_DISCONNECT(_photo_computed, NULL);
  _l.listening = FALSE;
  _l.threshold = 0.0f;
  _l.original_shown = FALSE;
  if(_l.gray) cairo_surface_destroy(_l.gray);
  _l.gray = NULL;
  dt_frame_unref(_l.original);
  _l.original = NULL;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
