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

#include "gui/app/retouche/screen.h"
#include "gui/app/app_shell.h"
#include "develop/develop.h"
#include "develop/frame.h"
#include "develop/pixelpipe_hb.h"

typedef struct _view_t
{
  dt_develop_t *dev;
  dt_dev_pixelpipe_t *pipe;
  float cx, cy; // the point of the photo as developed that is in the middle
  float vx, vy; // and the middle, in the view
  float scale;  // pixels of the view for one of the photo
} _view_t;

static gboolean _transform(dt_develop_t *dev,
                           dt_dev_pixelpipe_t *pipe,
                           const gboolean back,
                           float *points,
                           const size_t count)
{
  return back ? dt_dev_distort_backtransform_plus(dev, pipe, 0, DT_DEV_TRANSFORM_DIR_ALL_GEOMETRY,
                                                  points, count)
              : dt_dev_distort_transform_plus(dev, pipe, 0, DT_DEV_TRANSFORM_DIR_ALL_GEOMETRY,
                                              points, count);
}

static gboolean _view(_view_t *v)
{
  dt_develop_t *dev = darktable.develop;
  if(!dt_is_valid_imgid(dt_app_photo()) || dt_app_view() != DT_APP_PHOTO || dev->gui_leaving)
    return FALSE;
  dt_dev_viewport_t *port = &dev->full;
  dt_dev_pixelpipe_t *pipe = port->pipe;
  if(!pipe || pipe->loading || pipe->iwidth < 1 || pipe->iheight < 1
     || pipe->processed_width < 1 || pipe->processed_height < 1)
    return FALSE;

  dt_dev_zoom_t zoom;
  int closeup = 0;
  dt_dev_get_viewport_params(port, &zoom, &closeup, NULL, NULL);
  v->dev = dev;
  v->pipe = pipe;
  v->scale = dt_dev_get_zoom_scale(port, zoom, 1 << closeup, FALSE);
  if(!(v->scale > 0.0f)) return FALSE;
  float center[2] = { port->zoom_x, port->zoom_y };
  _transform(dev, pipe, FALSE, center, 1);
  v->cx = center[0];
  v->cy = center[1];
  v->vx = port->border_size + 0.5f * port->width;
  v->vy = port->border_size + 0.5f * port->height;
  return TRUE;
}

gboolean dt_app_screen_to_photo(float *points,
                                const size_t count)
{
  _view_t v;
  if(!count || !_view(&v)) return FALSE;
  for(size_t i = 0; i < count; i++)
  {
    points[2 * i] = v.cx + (points[2 * i] - v.vx) / v.scale;
    points[2 * i + 1] = v.cy + (points[2 * i + 1] - v.vy) / v.scale;
  }
  _transform(v.dev, v.pipe, TRUE, points, count);
  for(size_t i = 0; i < count; i++)
  {
    points[2 * i] /= v.pipe->iwidth;
    points[2 * i + 1] /= v.pipe->iheight;
  }
  return TRUE;
}

gboolean dt_app_photo_to_screen(float *points,
                                const size_t count)
{
  _view_t v;
  if(!count || !_view(&v)) return FALSE;
  for(size_t i = 0; i < count; i++)
  {
    points[2 * i] *= v.pipe->iwidth;
    points[2 * i + 1] *= v.pipe->iheight;
  }
  _transform(v.dev, v.pipe, FALSE, points, count);
  for(size_t i = 0; i < count; i++)
  {
    points[2 * i] = v.vx + (points[2 * i] - v.cx) * v.scale;
    points[2 * i + 1] = v.vy + (points[2 * i + 1] - v.cy) * v.scale;
  }
  return TRUE;
}

float dt_app_screen_scale(void)
{
  _view_t v;
  return _view(&v) ? v.scale : 0.0f;
}

gboolean dt_app_photo_size(int *width,
                           int *height)
{
  _view_t v;
  if(!_view(&v)) return FALSE;
  *width = v.pipe->iwidth;
  *height = v.pipe->iheight;
  return TRUE;
}

/* ---- colors ---- */

typedef struct _layer_t
{
  dt_frame_t *frame;
  cairo_surface_t *surface;
  dt_dev_pixelpipe_t *pipe;
  float cx, cy; // of the middle of the frame, in the photo as developed
} _layer_t;

typedef struct _sampler_t
{
  dt_app_sampler_t sampler; // first
  dt_develop_t *dev;
  _layer_t layers[2];       // the screen, the preview
} _sampler_t;

static void _layer_open(_layer_t *l,
                        dt_develop_t *dev,
                        dt_dev_pixelpipe_t *pipe)
{
  l->pipe = pipe;
  l->frame = pipe && !pipe->loading && pipe->output_imgid == dev->image_storage.id
    ? dt_dev_pixelpipe_frame(pipe) : NULL;
  l->surface = l->frame ? dt_frame_surface(l->frame, NULL) : NULL;
  if(!l->surface) return;
  cairo_surface_flush(l->surface);
  float center[2] = { dt_frame_geometry(l->frame)->zoom_pos[0],
                      dt_frame_geometry(l->frame)->zoom_pos[1] };
  _transform(dev, pipe, FALSE, center, 1);
  l->cx = center[0];
  l->cy = center[1];
}

static gboolean _layer_read(const _layer_t *l,
                            const float x,
                            const float y,
                            float *rgb)
{
  const int width = cairo_image_surface_get_width(l->surface);
  const int height = cairo_image_surface_get_height(l->surface);
  const float scale = dt_frame_geometry(l->frame)->scale;
  const float px = (x - l->cx) * scale + 0.5f * width - 0.5f;
  const float py = (y - l->cy) * scale + 0.5f * height - 0.5f;
  if(!(px >= 0.0f && py >= 0.0f && px <= width - 1 && py <= height - 1)) return FALSE;
  const int i = MIN((int)px, width - 2), j = MIN((int)py, height - 2);
  const float fx = px - i, fy = py - j;
  const int stride = cairo_image_surface_get_stride(l->surface);
  const uint8_t *p = cairo_image_surface_get_data(l->surface) + j * stride + 4 * i;
  for(int c = 0; c < 3; c++)
  {
    // the bytes are b, g, r
    const uint8_t *q = p + 2 - c;
    const float up = q[0] + fx * (q[4] - q[0]);
    const float down = q[stride] + fx * (q[stride + 4] - q[stride]);
    rgb[c] = (up + fy * (down - up)) / 255.0f;
  }
  return TRUE;
}

static void _sample(gpointer data,
                    const float *points,
                    const size_t count,
                    float *rgb,
                    uint8_t *state)
{
  const _sampler_t *s = data;
  memset(state, 1, count);
  memset(rgb, 0, sizeof(float) * 3 * count);
  float *at = malloc(sizeof(float) * 2 * count);
  if(!at) return;
  for(int k = 0; k < 2; k++)
  {
    const _layer_t *l = s->layers + k;
    if(!l->surface || cairo_image_surface_get_width(l->surface) < 2
       || cairo_image_surface_get_height(l->surface) < 2)
      continue;
    for(size_t i = 0; i < count; i++)
    {
      at[2 * i] = points[2 * i] * l->pipe->iwidth;
      at[2 * i + 1] = points[2 * i + 1] * l->pipe->iheight;
    }
    _transform(s->dev, l->pipe, FALSE, at, count);
    size_t known = 0;
    for(size_t i = 0; i < count; i++)
      if(_layer_read(l, at[2 * i], at[2 * i + 1], rgb + 3 * i))
      {
        state[i] = 0;
        known++;
      }
      else
        state[i] = 1;
    // one or the other, not both: they do not have the same detail. A part
    // cut by the crop is not known by any of them.
    if(2 * known >= count || k) break;
  }
  free(at);
}

dt_app_sampler_t *dt_app_screen_sampler_new(void)
{
  _view_t v;
  if(!_view(&v)) return NULL;
  _sampler_t *s = calloc(1, sizeof(_sampler_t));
  s->dev = v.dev;
  s->sampler.sample = _sample;
  s->sampler.data = s;
  _layer_open(&s->layers[0], v.dev, v.pipe);
  _layer_open(&s->layers[1], v.dev, v.dev->preview_pipe);
  if(!s->layers[0].surface && !s->layers[1].surface)
  {
    dt_app_screen_sampler_free(&s->sampler);
    return NULL;
  }
  const float side = MIN(v.pipe->iwidth, v.pipe->iheight);
  s->sampler.detail = 1.0f / (side * CLAMP(s->layers[0].surface
                                           ? dt_frame_geometry(s->layers[0].frame)->scale
                                           : 0.25f, 0.01f, 1.0f));
  return &s->sampler;
}

dt_app_screen_state_t dt_app_screen_state(void)
{
  dt_app_sampler_t *sampler = dt_app_screen_sampler_new();
  if(sampler)
  {
    dt_app_screen_sampler_free(sampler);
    return DT_APP_SCREEN_READY;
  }
  dt_develop_t *dev = darktable.develop;
  if(dt_app_view() != DT_APP_PHOTO || dev->gui_leaving) return DT_APP_SCREEN_EMPTY;
  dt_dev_pixelpipe_t *pipes[] = { dev->full.pipe, dev->preview_pipe };
  gboolean shown = FALSE;
  for(int i = 0; i < G_N_ELEMENTS(pipes) && !shown; i++)
  {
    if(!pipes[i] || pipes[i]->output_imgid != dev->image_storage.id) continue;
    dt_frame_t *frame = dt_dev_pixelpipe_frame(pipes[i]);
    shown = frame != NULL;
    dt_frame_unref(frame);
  }
  return shown ? DT_APP_SCREEN_SHOWN : DT_APP_SCREEN_EMPTY;
}

void dt_app_screen_sampler_free(dt_app_sampler_t *sampler)
{
  if(!sampler) return;
  _sampler_t *s = (_sampler_t *)sampler;
  for(int k = 0; k < 2; k++) dt_frame_unref(s->layers[k].frame);
  free(s);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
