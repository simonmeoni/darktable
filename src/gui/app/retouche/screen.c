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
#include "common/imagebuf.h"
#include "common/opencl.h"
#include "gui/app/app_shell.h"
#include "gui/app/reglages/negatif_modules.h"
#include "develop/develop.h"
#include "develop/frame.h"
#include "develop/blend.h"
#include "develop/imageop.h"
#include "develop/imageop_math.h"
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

/* ---- what the retouch module receives ----

   Nothing in darktable keeps it once the pipe has run. The functions of the
   module are copied from its shared part when a photo is loaded
   (dt_iop_load_module_by_so() of develop/imageop.c): ours are put there, that
   copy the input and call them. */

typedef struct _received_t
{
  gint count;
  dt_imgid_t imgid;
  dt_hash_t hash; // of all that is before the module
  int iop_order;
  dt_iop_roi_t roi;
  float *rgb;     // 4 per pixel, linear
} _received_t;

// the last ones: the pipe does not run the module again for a zoom that it still
// has in its cache
#define RECEIVED 3

static struct
{
  GMutex lock;
  _received_t *of[2][RECEIVED]; // of the full pipe, of the preview
  void (*process)(dt_iop_module_t *,
                  dt_dev_pixelpipe_iop_t *,
                  const void *const,
                  void *const,
                  const dt_iop_roi_t *const,
                  const dt_iop_roi_t *const);
#ifdef HAVE_OPENCL
  int (*process_cl)(dt_iop_module_t *,
                    dt_dev_pixelpipe_iop_t *,
                    cl_mem,
                    cl_mem,
                    const dt_iop_roi_t *const,
                    const dt_iop_roi_t *const);
#endif
} _in;

static void _received_unref(_received_t *r)
{
  if(!r || !g_atomic_int_dec_and_test(&r->count)) return;
  g_free(r->rgb);
  g_free(r);
}

// 0 or 1, or -1 when it is not for us: an export, a mask, the second window, a
// tile, or a pass that is not the first
static int _pipe_of(const dt_iop_module_t *module,
                    const dt_dev_pixelpipe_iop_t *piece,
                    const dt_iop_roi_t *roi)
{
  const dt_develop_t *dev = darktable.develop;
  if(!dev || module->dev != dev || piece->colors != 4
     || roi->width != piece->processed_roi_in.width
     || roi->height != piece->processed_roi_in.height)
    return -1;
  for(const GList *l = piece->pipe->nodes; l; l = g_list_next(l))
  {
    const dt_dev_pixelpipe_iop_t *other = l->data;
    if(!other->enabled || other->module->so != module->so) continue;
    if(other != piece) return -1;
    break;
  }
  return piece->pipe == dev->full.pipe ? 0 : piece->pipe == dev->preview_pipe ? 1 : -1;
}

static _received_t *_received_new(const dt_iop_roi_t *roi)
{
  _received_t *r = g_new0(_received_t, 1);
  r->count = 1;
  r->roi = *roi;
  r->rgb = g_try_malloc_n((size_t)roi->width * roi->height, 4 * sizeof(float));
  if(r->rgb) return r;
  _received_unref(r);
  return NULL;
}

static void _keep(const int k,
                  _received_t *r,
                  const dt_iop_module_t *module,
                  dt_dev_pixelpipe_t *pipe)
{
  r->imgid = pipe->image.id;
  r->iop_order = module->iop_order;
  r->hash = dt_dev_hash_plus(module->dev, pipe, r->iop_order, DT_DEV_TRANSFORM_DIR_BACK_EXCL);
  g_mutex_lock(&_in.lock);
  _received_unref(_in.of[k][RECEIVED - 1]);
  memmove(_in.of[k] + 1, _in.of[k], sizeof(_in.of[k][0]) * (RECEIVED - 1));
  _in.of[k][0] = r;
  g_mutex_unlock(&_in.lock);
}

static void _process(dt_iop_module_t *self,
                     dt_dev_pixelpipe_iop_t *piece,
                     const void *const in,
                     void *const out,
                     const dt_iop_roi_t *const roi_in,
                     const dt_iop_roi_t *const roi_out)
{
  const int k = _pipe_of(self, piece, roi_in);
  _received_t *r = k < 0 ? NULL : _received_new(roi_in);
  if(r)
  {
    dt_iop_image_copy_by_size(r->rgb, in, roi_in->width, roi_in->height, 4);
    _keep(k, r, self, piece->pipe);
  }
  _in.process(self, piece, in, out, roi_in, roi_out);
}

#ifdef HAVE_OPENCL
static int _process_cl(dt_iop_module_t *self,
                       dt_dev_pixelpipe_iop_t *piece,
                       cl_mem in,
                       cl_mem out,
                       const dt_iop_roi_t *const roi_in,
                       const dt_iop_roi_t *const roi_out)
{
  const int k = _pipe_of(self, piece, roi_in);
  _received_t *r = k < 0 ? NULL : _received_new(roi_in);
  if(r && dt_opencl_copy_image_to_host(piece->pipe->devid, r->rgb, in, roi_in->width,
                                       roi_in->height, 4 * sizeof(float)) == CL_SUCCESS)
    _keep(k, r, self, piece->pipe);
  else
    _received_unref(r);
  return _in.process_cl(self, piece, in, out, roi_in, roi_out);
}
#endif

void dt_app_screen_init(void)
{
  for(GList *l = darktable.iop; l && !_in.process; l = g_list_next(l))
  {
    dt_iop_module_so_t *so = l->data;
    if(strcmp(so->op, "retouch") || !so->process_plain) continue;
    _in.process = so->process_plain;
    so->process_plain = _process;
#ifdef HAVE_OPENCL
    _in.process_cl = so->process_cl;
    if(so->process_cl) so->process_cl = _process_cl;
#endif
  }
}

// some correction is in what is on screen
static gboolean _is_corrected(const dt_develop_t *dev)
{
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *m = l->data;
    if(!strcmp(m->op, "retouch") && m->enabled && m->iop_order != INT_MAX && m->blend_params
       && dt_is_valid_maskid(m->blend_params->mask_id))
      return TRUE;
  }
  return FALSE;
}

// those of the photo as it is now, the finest first
static int _received(dt_develop_t *dev,
                     dt_dev_pixelpipe_t *pipe,
                     const int k,
                     _received_t **found)
{
  _received_t *all[RECEIVED];
  g_mutex_lock(&_in.lock);
  for(int i = 0; i < RECEIVED; i++)
  {
    all[i] = _in.of[k][i];
    if(all[i]) g_atomic_int_inc(&all[i]->count);
  }
  g_mutex_unlock(&_in.lock);
  int count = 0;
  for(int i = 0; i < RECEIVED; i++)
  {
    _received_t *r = all[i];
    if(!r || !pipe || r->imgid != dev->image_storage.id
       || r->hash != dt_dev_hash_plus(dev, pipe, r->iop_order, DT_DEV_TRANSFORM_DIR_BACK_EXCL))
    {
      _received_unref(r);
      continue;
    }
    int at = count++;
    for(; at && found[at - 1]->roi.scale < r->roi.scale; at--) found[at] = found[at - 1];
    found[at] = r;
  }
  return count;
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
  int count[2];             // the same, as the module received them
  _received_t *received[2][RECEIVED];
  gboolean negative;        // it is turned after the module, that way
  dt_app_negative_params_t turn;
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

static gboolean _received_read(const _received_t *r,
                               const float x,
                               const float y,
                               float *rgb)
{
  const float px = x * r->roi.scale - r->roi.x, py = y * r->roi.scale - r->roi.y;
  if(!(px >= 0.0f && py >= 0.0f && px <= r->roi.width - 1 && py <= r->roi.height - 1))
    return FALSE;
  const int i = MIN((int)px, r->roi.width - 2), j = MIN((int)py, r->roi.height - 2);
  const float fx = px - i, fy = py - j;
  const size_t stride = 4 * (size_t)r->roi.width;
  const float *p = r->rgb + j * stride + 4 * i;
  for(int c = 0; c < 3; c++)
  {
    const float up = p[c] + fx * (p[c + 4] - p[c]);
    const float down = p[c + stride] + fx * (p[c + stride + 4] - p[c + stride]);
    rgb[c] = MAX(0.0f, up + fy * (down - up));
  }
  return TRUE;
}

static int _by_value(const void *a,
                     const void *b)
{
  const float x = *(const float *)a, y = *(const float *)b;
  return (x > y) - (x < y);
}

static float _middle(const float *rgb,
                     const uint8_t *state,
                     const uint8_t *other,
                     const size_t count,
                     const int c,
                     float *work)
{
  size_t n = 0;
  for(size_t i = 0; i < count; i++)
    if(!state[i] && !other[i]) work[n++] = rgb[3 * i + c];
  if(!n) return 0.0f;
  qsort(work, n, sizeof(float), _by_value);
  return work[n / 2];
}

static void _sample_screen(const _sampler_t *s,
                           const float *points,
                           const size_t count,
                           float *rgb,
                           uint8_t *state);

/* the module receives a negative and the screen shows a print: each value is
   printed as negadoctor will, under the light that gives the middle of the
   screen. in: three for each point, out: skipped */
static void _print(const _sampler_t *s,
                   float *in,
                   const uint8_t *out,
                   const size_t count,
                   const float there[3],
                   const float here[3])
{
  float least[3], most[3], light[3], turned[3];
  for(int c = 0; c < 3; c++)
  {
    least[c] = -4.0f;
    most[c] = 4.0f;
  }
  // more light through the film is less on the print
  for(int i = 0; i < 24; i++)
  {
    for(int c = 0; c < 3; c++)
      light[c] = there[c] * powf(10.0f, 0.5f * (least[c] + most[c]));
    dt_app_negative_print(&s->turn, light, turned);
    for(int c = 0; c < 3; c++)
      *(turned[c] > here[c] ? &least[c] : &most[c]) = 0.5f * (least[c] + most[c]);
  }
  float gain[3];
  for(int c = 0; c < 3; c++) gain[c] = powf(10.0f, 0.5f * (least[c] + most[c]));
  for(size_t i = 0; i < count; i++)
  {
    for(int c = 0; c < 3; c++) light[c] = gain[c] * in[3 * i + c];
    dt_app_negative_print(&s->turn, light, turned);
    for(int c = 0; c < 3; c++)
      in[3 * i + c] = out[i] ? 0.0f : powf(CLAMP(turned[c], 0.0f, 1.0f), 1.0f / 2.2f);
  }
}

// the photo without any correction, about as light as it is on screen: most of
// the settings come after the module
static void _sample(gpointer data,
                    const float *points,
                    const size_t count,
                    float *rgb,
                    uint8_t *state)
{
  const _sampler_t *s = data;
  _sample_screen(s, points, count, rgb, state);
  if(!s->count[0] && !s->count[1]) return;
  float *at = malloc(sizeof(float) * 2 * count), *in = malloc(sizeof(float) * 3 * count);
  float *work = malloc(sizeof(float) * count);
  uint8_t *out = malloc(count);
  gboolean done = !at || !in || !work || !out;
  for(int k = 0; k < 2 && !done; k++)
    for(int n = 0; n < s->count[k] && !done; n++)
    {
      const _received_t *r = s->received[k][n];
      dt_dev_pixelpipe_t *pipe = s->layers[k].pipe;
      if(r->roi.width < 2 || r->roi.height < 2) continue;
      for(size_t i = 0; i < count; i++)
      {
        at[2 * i] = points[2 * i] * pipe->iwidth;
        at[2 * i + 1] = points[2 * i + 1] * pipe->iheight;
      }
      dt_dev_distort_transform_plus(s->dev, pipe, r->iop_order, DT_DEV_TRANSFORM_DIR_BACK_EXCL, at,
                                    count);
      size_t known = 0;
      for(size_t i = 0; i < count; i++)
      {
        out[i] = points[2 * i] < 0.0f || points[2 * i] > 1.0f || points[2 * i + 1] < 0.0f
                 || points[2 * i + 1] > 1.0f
                 || !_received_read(r, at[2 * i], at[2 * i + 1], in + 3 * i);
        known += !out[i];
      }
      size_t seen = 0;
      for(size_t i = 0; i < count; i++) seen += !state[i];
      if(known < 0.9f * seen) continue;
      float middle[2][3];
      for(int c = 0; c < 3; c++)
      {
        middle[0][c] = _middle(in, out, state, count, c, work);
        middle[1][c] = powf(_middle(rgb, out, state, count, c, work), 2.2f);
      }
      if(s->negative && middle[0][0] > 1e-6f && middle[0][1] > 1e-6f && middle[0][2] > 1e-6f)
        _print(s, in, out, count, middle[0], middle[1]);
      else for(int c = 0; c < 3; c++)
      {
        const float there = middle[0][c], here = middle[1][c];
        const float gain = there > 1e-6f && here > 1e-6f ? CLAMP(here / there, 0.01f, 100.0f) : 1.0f;
        for(size_t i = 0; i < count; i++)
          in[3 * i + c] = out[i] ? 0.0f : powf(MIN(1.0f, gain * in[3 * i + c]), 1.0f / 2.2f);
      }
      // what the crop cuts stays unknown: no source is looked for there
      for(size_t i = 0; i < count; i++) state[i] |= out[i];
      memcpy(rgb, in, sizeof(float) * 3 * count);
      done = TRUE;
    }
  free(at);
  free(in);
  free(work);
  free(out);
}

static void _sample_screen(const _sampler_t *s,
                           const float *points,
                           const size_t count,
                           float *rgb,
                           uint8_t *state)
{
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
  if(_is_corrected(v.dev))
    for(int k = 0; k < 2; k++)
      s->count[k] = _received(v.dev, s->layers[k].pipe, k, s->received[k]);
  s->negative = dt_app_negative_params(v.dev, &s->turn);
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
  for(int k = 0; k < 2; k++)
  {
    dt_frame_unref(s->layers[k].frame);
    for(int n = 0; n < s->count[k]; n++) _received_unref(s->received[k][n]);
  }
  free(s);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
