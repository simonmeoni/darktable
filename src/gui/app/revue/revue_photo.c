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

#include "gui/app/revue/revue_photo.h"
#include "common/colorspaces_inline_conversions.h"
#include "common/darktable.h"
#include "common/image_cache.h"
#include "common/iop_profile.h"
#include "common/mipmap_cache.h"
#include "develop/develop.h"
#include "develop/imageop.h"
#include "develop/imageop_math.h"
#include "develop/pixelpipe_hb.h"

// the part of the progress that goes to the pipe
#define DEVELOPED 0.4f

typedef struct _photo_t
{
  dt_develop_t dev;
  int width, height; // of the original
} _photo_t;

// How to read what the module receives in the way of the file: a photo turned by
// a quarter, or by a half, has the same defects found as if it was not.
typedef struct _way_t
{
  int width, height; // of the file, without its margins
  // pixel x, y of the file is x * right[0] + y * down[0] + start[0] there
  int start[2], right[2], down[2];
} _way_t;

// what the search works on: one pixel for k x k of what the module receives
typedef struct _picture_t
{
  _way_t way;
  int width, height, k;
  uint8_t *bytes; // of a scan: 3 per pixel, sRGB
  float *light;   // of a sensor: 1 per pixel, of the skin: 3. Linear
} _picture_t;

dt_app_search_kind_t dt_app_search_kind_for(const dt_imgid_t imgid)
{
  const dt_image_t *image = dt_image_cache_get(imgid, 'r');
  // a dng is known as a raw only once it was read
  const char *type = image ? strrchr(image->filename, '.') : NULL;
  const gboolean raw
    = image && (dt_image_is_rawprepare_supported(image) || (type && !g_ascii_strcasecmp(type, ".dng")));
  dt_image_cache_read_release(image);
  return raw ? DT_APP_SEARCH_SENSOR : DT_APP_SEARCH_SCAN;
}

float dt_app_search_threshold(const dt_app_search_kind_t kind,
                              const float sensitivity)
{
  return kind == DT_APP_SEARCH_SCAN     ? dt_app_search_scan_threshold(sensitivity)
         : kind == DT_APP_SEARCH_SENSOR ? dt_app_search_sensor_threshold(sensitivity)
                                        : dt_app_search_skin_threshold(sensitivity);
}

/* ---- the pipe, up to the module ---- */

// Gives the place of the module, 0 if there is none. buffer may be NULL to ask
// for places only.
static int _open_pipe(_photo_t *p,
                      dt_dev_pixelpipe_t *pipe,
                      float *buffer,
                      const float scale)
{
  if(!dt_dev_pixelpipe_init_export(pipe, p->width, p->height, IMAGEIO_FLOAT, FALSE)) return 0;
  dt_ioppr_resync_modules_order(&p->dev);
  dt_dev_pixelpipe_set_input(pipe, &p->dev, buffer, p->width, p->height, scale);
  dt_dev_pixelpipe_create_nodes(pipe, &p->dev);
  dt_dev_pixelpipe_synch_all(pipe, &p->dev);
  int place = 0;
  for(GList *l = pipe->nodes; l; l = g_list_next(l))
  {
    dt_dev_pixelpipe_iop_t *piece = l->data;
    if(!place && dt_iop_module_is(piece->module, "retouch")) place = piece->module->iop_order;
    if(place) piece->enabled = FALSE;
  }
  if(!place)
  {
    dt_dev_pixelpipe_cleanup(pipe);
    return 0;
  }
  dt_dev_pixelpipe_get_dimensions(pipe, &p->dev, p->width, p->height, &pipe->processed_width,
                                  &pipe->processed_height);
  return place;
}

// asks the watch while the pipe runs, that cannot
typedef struct _guard_t
{
  dt_dev_pixelpipe_t *pipe;
  const dt_app_search_watch_t *watch;
  gint over, stopped;
} _guard_t;

static gpointer _guard(gpointer data)
{
  _guard_t *g = data;
  while(!g_atomic_int_get(&g->over))
  {
    if(!g_atomic_int_get(&g->stopped) && !g->watch->step(g->watch->data, 0.0f))
      g_atomic_int_set(&g->stopped, TRUE);
    // again and again: a pipe that has not begun yet does not hear it
    if(g_atomic_int_get(&g->stopped)) dt_dev_pixelpipe_set_shutdown(g->pipe, DT_DEV_PIXELPIPE_STOP_NODES);
    g_usleep(50000);
  }
  return NULL;
}

/* ---- its colors as the search was tuned with ---- */

typedef struct _colors_t
{
  const dt_iop_order_iccprofile_info_t *profile; // NULL: taken as they are
  dt_aligned_pixel_t gains; // to the white balance of the camera
  gboolean clip;            // what the sensor could not hold
} _colors_t;

static _colors_t _find_colors(const _photo_t *p,
                              dt_dev_pixelpipe_t *pipe,
                              const int place)
{
  _colors_t c = { .gains = { 1.0f, 1.0f, 1.0f, 1.0f } };
  gboolean before = FALSE;
  for(GList *l = pipe->nodes; l; l = g_list_next(l))
  {
    const dt_dev_pixelpipe_iop_t *piece = l->data;
    if(dt_iop_module_is(piece->module, "colorin")) before = piece->module->iop_order > place;
  }
  c.profile = before ? dt_ioppr_get_pipe_input_profile_info(pipe) : dt_ioppr_get_pipe_work_profile_info(pipe);
  if(c.profile && !dt_is_valid_colormatrix(c.profile->matrix_in[0][0])) c.profile = NULL;
  c.clip = before && pipe->dsc.temperature.enabled;
  if(!c.clip) return c;
  const double *shot = p->dev.chroma.as_shot;
  const double least = MIN(MIN(shot[0], shot[1]), shot[2]);
  for(int k = 0; k < 3; k++)
  {
    const float applied = pipe->dsc.temperature.coeffs[k];
    if(applied > 1e-6f && least > 1e-6) c.gains[k] = shot[k] / least / applied;
  }
  return c;
}

static inline void _to_srgb(const _colors_t *c,
                            const float *in,
                            dt_aligned_pixel_t out)
{
  dt_aligned_pixel_t rgb = { 0.0f }, xyz = { 0.0f };
  for(int k = 0; k < 3; k++)
  {
    rgb[k] = in[k] * c->gains[k];
    if(c->clip) rgb[k] = MIN(rgb[k], 1.0f);
  }
  if(c->profile)
  {
    dt_ioppr_rgb_matrix_to_xyz(rgb, xyz, c->profile->matrix_in_transposed, c->profile->lut_in,
                               c->profile->unbounded_coeffs_in, c->profile->lutsize,
                               c->profile->nonlinearlut);
    dt_XYZ_to_Rec709_D50(xyz, rgb);
  }
  // not a number is not greater than 0
  for(int k = 0; k < 3; k++) out[k] = rgb[k] > 0.0f ? MIN(rgb[k], 1.0f) : 0.0f;
}

static _way_t _find_way(_photo_t *p,
                        dt_dev_pixelpipe_t *pipe,
                        const int place,
                        const int width,
                        const int height)
{
  // around the middle, where the lens and the perspective change the least
  const float x = 0.5f * width, y = 0.5f * height, far = 0.1f * MIN(width, height);
  float at[6] = { x, y, x + far, y, x, y + far };
  dt_dev_distort_backtransform_plus(&p->dev, pipe, place, DT_DEV_TRANSFORM_DIR_BACK_EXCL, at, 3);
  const float along[2] = { at[2] - at[0], at[3] - at[1] }, aside[2] = { at[4] - at[0], at[5] - at[1] };
  // the sensors at 45 degrees are no quarter turn
  const gboolean quarter = fabsf(along[1]) > 1.5f * fabsf(along[0]);
  _way_t w = { 0 };
  if(quarter)
  {
    w.width = height;
    w.height = width;
    w.right[1] = aside[0] < 0.0f ? -1 : 1;
    w.down[0] = along[1] < 0.0f ? -1 : 1;
  }
  else
  {
    w.width = width;
    w.height = height;
    w.right[0] = along[0] < 0.0f ? -1 : 1;
    w.down[1] = aside[1] < 0.0f ? -1 : 1;
  }
  w.start[0] = w.right[0] + w.down[0] < 0 ? width - 1 : 0;
  w.start[1] = w.right[1] + w.down[1] < 0 ? height - 1 : 0;
  return w;
}

static gboolean _read_scan(const _colors_t *colors,
                           const float *in,
                           const int stride,
                           const _way_t *way,
                           _picture_t *to)
{
  const _colors_t *c = colors;
  const int width = way->width, height = way->height;
  const ptrdiff_t right = way->right[0] + (ptrdiff_t)stride * way->right[1];
  const ptrdiff_t down = way->down[0] + (ptrdiff_t)stride * way->down[1];
  const float *start = in + 4 * (way->start[0] + (ptrdiff_t)stride * way->start[1]);
  uint8_t *bytes = g_try_malloc_n((size_t)width * height, 3);
  if(!bytes) return FALSE;
  DT_OMP_FOR()
  for(size_t i = 0; i < (size_t)width * height; i++)
  {
    dt_aligned_pixel_t rgb;
    _to_srgb(c, start + 4 * ((ptrdiff_t)(i / width) * down + (ptrdiff_t)(i % width) * right), rgb);
    for(int k = 0; k < 3; k++)
    {
      const float v = rgb[k] <= 0.0031308f ? 12.92f * rgb[k] : 1.055f * powf(rgb[k], 1.0f / 2.4f) - 0.055f;
      bytes[3 * i + k] = (int)(255.0f * v + 0.5f);
    }
  }
  *to = (_picture_t){ .way = *way, .width = width, .height = height, .k = 1, .bytes = bytes };
  return TRUE;
}

// Which color the sensor measured at each pixel of the picture. FALSE if it
// cannot be told: no Bayer sensor, or what the module receives is resampled.
static gboolean _find_mosaic(_photo_t *p,
                             dt_dev_pixelpipe_t *pipe,
                             const int place,
                             const _way_t *way,
                             int mosaic[4])
{
  const int width = way->width, height = way->height;
  const uint32_t filters = p->dev.image_storage.buf_dsc.filters;
  if(!filters || filters == 9u || dt_image_is_monochrome(&p->dev.image_storage)
     || (p->dev.image_storage.flags & DT_IMAGE_4BAYER) || width < 4 || height < 4)
    return FALSE;
  // two by two pixels, at nine places
  float at[72];
  int from[72];
  for(int i = 0; i < 36; i++)
  {
    const int x = from[2 * i] = (i / 4 % 3 * (width - 2) / 2 & ~1) + i % 2;
    const int y = from[2 * i + 1] = (i / 12 * (height - 2) / 2 & ~1) + i / 2 % 2;
    for(int c = 0; c < 2; c++)
      at[2 * i + c] = way->start[c] + x * way->right[c] + y * way->down[c];
  }
  dt_dev_distort_backtransform_plus(&p->dev, pipe, place, DT_DEV_TRANSFORM_DIR_BACK_EXCL, at, 36);
  int seen[3] = { 0 };
  for(int i = 0; i < 36; i++)
  {
    const float x = roundf(at[2 * i]), y = roundf(at[2 * i + 1]);
    if(fabsf(x - at[2 * i]) > 0.02f || fabsf(y - at[2 * i + 1]) > 0.02f || x < 0.0f || y < 0.0f)
      return FALSE;
    const int color = FC((size_t)y, (size_t)x, filters), c = color == 3 ? 1 : color;
    const int cell = 2 * (from[2 * i + 1] & 1) + (from[2 * i] & 1);
    if(i < 4)
    {
      mosaic[cell] = c;
      seen[c]++;
    }
    else if(mosaic[cell] != c)
      return FALSE;
  }
  return seen[0] == 1 && seen[1] == 2 && seen[2] == 1;
}

static gboolean _read_light(const _colors_t *colors,
                            const float *in,
                            const int stride,
                            const _way_t *way,
                            const gboolean raw,
                            const int *mosaic,
                            const gboolean skin,
                            _picture_t *to)
{
  const _colors_t *c = colors;
  const int width = way->width, height = way->height;
  const ptrdiff_t right = way->right[0] + (ptrdiff_t)stride * way->right[1];
  const ptrdiff_t down = way->down[0] + (ptrdiff_t)stride * way->down[1];
  const float *start = in + 4 * (way->start[0] + (ptrdiff_t)stride * way->start[1]);
  // half of a raw first, as one pixel is made of four of the sensor
  const int half = raw ? 2 : 1;
  const int k = half * MAX(1, (int)rint((double)(width / half) / DT_APP_SEARCH_SENSOR_WIDTH));
  const int w = width / k, h = height / k, channels = skin ? 3 : 1;
  const int cells = (k / half) * (k / half);
  float *light = w && h ? dt_alloc_align_float((size_t)w * h * channels) : NULL;
  if(!light) return FALSE;
  DT_OMP_FOR()
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++)
    {
      float sum[3] = { 0.0f };
      for(int j = 0; j < k; j += half)
        for(int i = 0; i < k; i += half)
        {
          const float *cell = start + 4 * ((y * k + j) * down + (x * k + i) * right);
          dt_aligned_pixel_t rgb = { 0.0f };
          // only what was measured: the search was tuned with it, and what is
          // interpolated between has less noise
          if(mosaic)
            for(int n = 0; n < 4; n++)
              rgb[mosaic[n]] += cell[4 * (n / 2 * down + n % 2 * right) + mosaic[n]]
                                * (mosaic[n] == 1 ? 0.5f : 1.0f);
          else
            for(int n = 0; n < half * half; n++)
              for(int m = 0; m < 3; m++)
                rgb[m] += cell[4 * (n / half * down + n % half * right) + m] / (half * half);
          _to_srgb(c, rgb, rgb);
          for(int n = 0; n < 3; n++) sum[n] += rgb[n];
        }
      float *out = light + channels * ((size_t)w * y + x);
      if(skin)
        for(int n = 0; n < 3; n++) out[n] = sum[n] / cells;
      else
        out[0] = (sum[0] + sum[1] + sum[2]) / (3 * cells);
    }
  *to = (_picture_t){ .way = *way, .width = w, .height = h, .k = k, .light = light };
  return TRUE;
}

static dt_app_search_end_t _develop(_photo_t *p,
                                    const dt_app_search_order_t *order,
                                    const dt_app_search_watch_t *watch,
                                    _picture_t *picture)
{
  dt_mipmap_buffer_t buffer;
  dt_mipmap_cache_get(&buffer, order->imgid, DT_MIPMAP_FULL, DT_MIPMAP_BLOCKING, 'r');
  if(!buffer.buf || !buffer.width || !buffer.height)
  {
    dt_mipmap_cache_release(&buffer);
    return DT_APP_SEARCH_UNREADABLE;
  }
  p->width = buffer.width;
  p->height = buffer.height;
  dt_dev_pixelpipe_t pipe;
  const int place = _open_pipe(p, &pipe, (float *)buffer.buf, buffer.iscale);
  dt_app_search_end_t end = DT_APP_SEARCH_FAILED;
  if(place)
  {
    _guard_t g = { .pipe = &pipe, .watch = watch };
    GThread *thread = watch ? g_thread_new("search guard", _guard, &g) : NULL;
    dt_dev_pixelpipe_process_no_gamma(&pipe, &p->dev, 0, 0, pipe.processed_width, pipe.processed_height,
                                      1.0f);
    g_atomic_int_set(&g.over, TRUE);
    if(thread) g_thread_join(thread);
    const int width = pipe.backbuf_width, height = pipe.backbuf_height;
    if(g.stopped)
      end = DT_APP_SEARCH_STOPPED;
    else if(pipe.backbuf && width == pipe.processed_width && height == pipe.processed_height)
    {
      const _colors_t colors = _find_colors(p, &pipe, place);
      const float *in = (const float *)pipe.backbuf;
      const gboolean raw = dt_image_is_rawprepare_supported(&p->dev.image_storage);
      const _way_t way = _find_way(p, &pipe, place, width, height);
      int mosaic[4];
      const gboolean measured = raw && _find_mosaic(p, &pipe, place, &way, mosaic);
      const gboolean done = order->kind == DT_APP_SEARCH_SCAN
        ? _read_scan(&colors, in, width, &way, picture)
        : _read_light(&colors, in, width, &way, raw, measured ? mosaic : NULL,
                      order->kind == DT_APP_SEARCH_SKIN, picture);
      if(done) end = DT_APP_SEARCH_DONE;
    }
    // what it holds is as large as all that the search needs
    dt_dev_pixelpipe_cleanup(&pipe);
  }
  dt_mipmap_cache_release(&buffer);
  return end;
}

/* ---- from the picture to the original ---- */

static gboolean _to_original(_photo_t *p,
                             const _picture_t *picture,
                             const dt_app_search_order_t *order,
                             dt_app_defects_t *found)
{
  dt_dev_pixelpipe_t pipe;
  const int place = _open_pipe(p, &pipe, NULL, 1.0f);
  if(!place) return FALSE;
  size_t count = 0;
  for(int i = 0; i < found->count; i++) count += 3 + found->list[i].count;
  float *at = g_new(float, 2 * count + 2);
  size_t n = 0;
  for(int i = 0; i < found->count; i++)
  {
    const dt_app_defect_t *d = found->list + i;
    // two more, to see what a length becomes there
    const float own[6] = { d->x, d->y, d->x + 1.0f, d->y, d->x, d->y + 1.0f };
    memcpy(at + n, own, sizeof(own));
    memcpy(at + n + 6, d->points, sizeof(float) * 2 * d->count);
    n += 6 + 2 * d->count;
  }
  const _way_t *way = &picture->way;
  for(size_t i = 0; i < n; i += 2)
  {
    const float x = at[i] * picture->k + 0.5f * (picture->k - 1);
    const float y = at[i + 1] * picture->k + 0.5f * (picture->k - 1);
    for(int c = 0; c < 2; c++) at[i + c] = way->start[c] + x * way->right[c] + y * way->down[c];
  }
  if(n) dt_dev_distort_backtransform_plus(&p->dev, &pipe, place, DT_DEV_TRANSFORM_DIR_BACK_EXCL, at, n / 2);
  dt_dev_pixelpipe_cleanup(&pipe);

  const float side = MIN(p->width, p->height);
  n = 0;
  int kept = 0;
  for(int i = 0; i < found->count; i++)
  {
    dt_app_defect_t d = found->list[i];
    const float *own = at + n;
    n += 6 + 2 * d.count;
    const float scale = 0.5f * (hypotf(own[2] - own[0], own[3] - own[1]) + hypotf(own[4] - own[0], own[5] - own[1]))
                        / side;
    d.x = own[0] / p->width;
    d.y = own[1] / p->height;
    for(int k = 0; k < d.count; k++)
    {
      d.points[2 * k] = own[6 + 2 * k] / p->width;
      d.points[2 * k + 1] = own[7 + 2 * k] / p->height;
    }
    d.radius *= scale;
    d.length *= scale;
    d.cover *= scale;
    memset(d.box, 0, sizeof(d.box));
    if(order->inside && !order->inside(order->data, d.x, d.y))
      g_free(d.points);
    else
      found->list[kept++] = d;
  }
  found->count = kept;
  g_free(at);
  return TRUE;
}

/* ---- the search ---- */

typedef struct _rest_t
{
  const dt_app_search_watch_t *watch;
  gboolean stopped;
} _rest_t;

static gboolean _step(gpointer data,
                      const float done)
{
  _rest_t *r = data;
  if(r->watch && !r->watch->step(r->watch->data, DEVELOPED + (1.0f - DEVELOPED) * done)) r->stopped = TRUE;
  return !r->stopped;
}

dt_app_search_end_t dt_app_search_photo(const dt_app_search_order_t *order,
                                        const dt_app_search_watch_t *watch,
                                        dt_app_defects_t **found)
{
  *found = NULL;
  // the caches wait forever for a photo that was removed
  if(!dt_image_exists(order->imgid)) return DT_APP_SEARCH_UNREADABLE;
  _photo_t *p = g_new0(_photo_t, 1);
  dt_dev_init(&p->dev, FALSE);
  dt_dev_load_image(&p->dev, order->imgid);
  _picture_t picture = { 0 };
  dt_app_search_end_t end = _develop(p, order, watch, &picture);
  if(end == DT_APP_SEARCH_DONE)
  {
    _rest_t rest = { watch, FALSE };
    const dt_app_search_watch_t own = { _step, &rest };
    if(order->kind == DT_APP_SEARCH_SCAN)
      *found = dt_app_search_scan(picture.bytes, picture.width, picture.height, &own);
    else if(order->kind == DT_APP_SEARCH_SENSOR)
      *found = dt_app_search_sensor(picture.light, picture.width, picture.height, picture.width, &own);
    else
      *found = dt_app_search_skin(picture.light, picture.width, picture.height, picture.width, &own);
    if(!*found)
      end = rest.stopped ? DT_APP_SEARCH_STOPPED : DT_APP_SEARCH_FAILED;
    else if(!_to_original(p, &picture, order, *found))
    {
      dt_app_defects_free(*found);
      *found = NULL;
      end = DT_APP_SEARCH_FAILED;
    }
  }
  g_free(picture.bytes);
  dt_free_align(picture.light);
  dt_dev_cleanup(&p->dev);
  g_free(p);
  return end;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
