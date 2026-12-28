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
#include "gui/app/revue/revue_sources.h"


// the part of the progress that goes to the pipe
#define DEVELOPED 0.4f
// a pipe takes 32 bytes or more per pixel: a large photo goes through it in
// bands, that also know a few rows of their neighbors
#define BAND_SIZE 12000000
#define BAND_MORE 64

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

// one pixel for k x k of what the module receives
struct dt_app_picture_t
{
  _way_t way;
  int width, height, k;
  uint8_t *bytes; // 3 per pixel, sRGB
  float *light;   // of a sensor: 1 per pixel, of the skin: 3. Linear
  dt_app_search_kind_t kind;
  dt_hash_t state; // of the modules before
  // what each value becomes on screen, in each color
  uint8_t look[3][256];
  gboolean negative;
};

void dt_app_picture_free(dt_app_picture_t *picture)
{
  if(!picture) return;
  g_free(picture->bytes);
  dt_free_align(picture->light);
  g_free(picture);
}

void dt_app_picture_draw(const dt_app_picture_t *picture,
                         const dt_app_patch_t *patch,
                         const int size,
                         uint32_t *before,
                         uint32_t *after)
{
  dt_app_patch_draw(picture->bytes, picture->width, picture->height, patch, picture->look, size, before,
                    after);
}

dt_app_picture_t *dt_app_picture_empty(const dt_app_search_kind_t kind)
{
  dt_app_picture_t *picture = g_new0(dt_app_picture_t, 1);
  picture->kind = kind;
  return picture;
}

gboolean dt_app_picture_is_negative(const dt_app_picture_t *picture)
{
  return picture->negative;
}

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
                      const float scale,
                      dt_hash_t *state)
{
  if(state) *state = DT_INITHASH;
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
    if(state && piece->enabled)
    {
      *state = dt_hash(*state, &piece->hash, sizeof(piece->hash));
      *state = dt_hash(*state, &piece->module->iop_order, sizeof(piece->module->iop_order));
    }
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
  gint over, stopped, done; // of 1000
} _guard_t;

static gpointer _guard(gpointer data)
{
  _guard_t *g = data;
  while(!g_atomic_int_get(&g->over))
  {
    if(!g_atomic_int_get(&g->stopped) && !g->watch->step(g->watch->data, DEVELOPED * g_atomic_int_get(&g->done) / 1000.0f))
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

// what a pipe gave: some rows of what the module receives
typedef struct _band_t
{
  const float *rgba;
  int stride, top;
} _band_t;

// where the pixel x, y of the file is in the values of a band, and how far from
// it are those at its right and under it
typedef struct _steps_t
{
  ptrdiff_t start, right, down;
} _steps_t;

static _steps_t _steps(const _band_t *band,
                       const _way_t *way)
{
  const ptrdiff_t stride = band->stride;
  return (_steps_t){ 4 * (way->start[0] + stride * (way->start[1] - band->top)),
                     4 * (way->right[0] + stride * way->right[1]),
                     4 * (way->down[0] + stride * way->down[1]) };
}

static inline uint8_t _byte(const float light)
{
  const float v = light <= 0.0031308f ? 12.92f * light : 1.055f * powf(light, 1.0f / 2.4f) - 0.055f;
  return (int)(255.0f * v + 0.5f);
}

// cells: x0, y0, x1, y1 of the picture
static void _read_scan(const _colors_t *colors,
                       const _band_t *band,
                       const int *cells,
                       dt_app_picture_t *to)
{
  const _colors_t *c = colors;
  const _steps_t step = _steps(band, &to->way);
  const float *in = band->rgba;
  uint8_t *bytes = to->bytes;
  const int width = to->width, x0 = cells[0], x1 = cells[2], y1 = cells[3];
  DT_OMP_FOR()
  for(int y = cells[1]; y < y1; y++)
    for(int x = x0; x < x1; x++)
    {
      dt_aligned_pixel_t rgb;
      _to_srgb(c, in + step.start + x * step.right + y * step.down, rgb);
      for(int k = 0; k < 3; k++) bytes[3 * ((size_t)width * y + x) + k] = _byte(rgb[k]);
    }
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

static void _read_light(const _colors_t *colors,
                        const _band_t *band,
                        const int *cells,
                        const gboolean raw,
                        const int *mosaic,
                        dt_app_picture_t *to)
{
  const _colors_t *c = colors;
  const _steps_t step = _steps(band, &to->way);
  const float *in = band->rgba;
  const int k = to->k, w = to->width, x0 = cells[0], x1 = cells[2], y1 = cells[3];
  // half of a raw first, as one pixel is made of four of the sensor
  const int half = raw ? 2 : 1, count = (k / half) * (k / half);
  const gboolean skin = to->kind == DT_APP_SEARCH_SKIN;
  float *light = to->light;
  uint8_t *bytes = to->bytes;
  DT_OMP_FOR()
  for(int y = cells[1]; y < y1; y++)
    for(int x = x0; x < x1; x++)
    {
      float sum[3] = { 0.0f };
      for(int j = 0; j < k; j += half)
        for(int i = 0; i < k; i += half)
        {
          const float *cell = in + step.start + (x * k + i) * step.right + (y * k + j) * step.down;
          dt_aligned_pixel_t rgb = { 0.0f };
          // only what was measured: the search was tuned with it, and what is
          // interpolated between has less noise
          if(mosaic)
            for(int n = 0; n < 4; n++)
              rgb[mosaic[n]] += cell[n / 2 * step.down + n % 2 * step.right + mosaic[n]]
                                * (mosaic[n] == 1 ? 0.5f : 1.0f);
          else
            for(int n = 0; n < half * half; n++)
              for(int m = 0; m < 3; m++)
                rgb[m] += cell[n / half * step.down + n % half * step.right + m] / (half * half);
          _to_srgb(c, rgb, rgb);
          for(int n = 0; n < 3; n++) sum[n] += rgb[n];
        }
      const size_t at = (size_t)w * y + x;
      for(int n = 0; n < 3; n++) bytes[3 * at + n] = _byte(sum[n] / count);
      if(skin)
        for(int n = 0; n < 3; n++) light[3 * at + n] = sum[n] / count;
      else
        light[at] = (sum[0] + sum[1] + sum[2]) / (3 * count);
    }
}

static gboolean _new_picture(dt_app_picture_t *picture,
                             const gboolean raw)
{
  const int width = picture->way.width;
  picture->k = 1;
  if(picture->kind != DT_APP_SEARCH_SCAN)
  {
    const int half = raw ? 2 : 1;
    picture->k = half * MAX(1, (int)rint((double)(width / half) / DT_APP_SEARCH_SENSOR_WIDTH));
  }
  picture->width = width / picture->k;
  picture->height = picture->way.height / picture->k;
  const size_t size = (size_t)picture->width * picture->height;
  if(!size) return FALSE;
  picture->bytes = g_try_malloc_n(size, 3);
  if(picture->kind != DT_APP_SEARCH_SCAN)
    picture->light = dt_alloc_align_float(size * (picture->kind == DT_APP_SEARCH_SKIN ? 3 : 1));
  return picture->bytes && (picture->light || picture->kind == DT_APP_SEARCH_SCAN);
}

// picture is empty, but for its kind
static dt_app_search_end_t _develop(_photo_t *p,
                                    const dt_imgid_t imgid,
                                    const dt_app_search_watch_t *watch,
                                    dt_app_picture_t *picture)
{
  dt_mipmap_buffer_t buffer;
  dt_mipmap_cache_get(&buffer, imgid, DT_MIPMAP_FULL, DT_MIPMAP_BLOCKING, 'r');
  if(!buffer.buf || !buffer.width || !buffer.height)
  {
    dt_mipmap_cache_release(&buffer);
    return DT_APP_SEARCH_UNREADABLE;
  }
  p->width = buffer.width;
  p->height = buffer.height;
  dt_dev_pixelpipe_t pipe;
  const int place = _open_pipe(p, &pipe, (float *)buffer.buf, buffer.iscale, &picture->state);
  dt_app_search_end_t end = DT_APP_SEARCH_FAILED;
  if(place)
  {
    const int width = pipe.processed_width, height = pipe.processed_height;
    const gboolean raw = dt_image_is_rawprepare_supported(&p->dev.image_storage);
    picture->way = _find_way(p, &pipe, place, width, height);
    const _way_t *way = &picture->way;
    int mosaic[4];
    const gboolean measured = raw && _find_mosaic(p, &pipe, place, way, mosaic);
    gboolean done = _new_picture(picture, raw);

    _guard_t g = { .pipe = &pipe, .watch = watch };
    GThread *thread = done && watch ? g_thread_new("search guard", _guard, &g) : NULL;
    // the rows of the pipe are columns of the file after a quarter turn
    const gboolean quarter = way->right[0] == 0;
    const int step = quarter ? way->right[1] : way->down[1];
    const int all = quarter ? picture->width : picture->height;
    const int rows = (size_t)width * height <= BAND_SIZE ? all
                     : MAX(1, (int)(BAND_SIZE / ((size_t)width * picture->k)));
    _colors_t colors;
    for(int from = 0; from < all && done; from += rows)
    {
      const int until = MIN(all, from + rows);
      const int a = way->start[1] + step * from * picture->k;
      const int b = way->start[1] + step * (until * picture->k - 1);
      const int more = rows == all ? height : BAND_MORE;
      const int top = MAX(0, MIN(a, b) - more), bottom = MIN(height, MAX(a, b) + 1 + more);
      dt_dev_pixelpipe_process_no_gamma(&pipe, &p->dev, 0, top, width, bottom - top, 1.0f);
      done = !g_atomic_int_get(&g.stopped) && pipe.backbuf && pipe.backbuf_width == width
             && pipe.backbuf_height == bottom - top;
      if(!done) break;
      if(!from) colors = _find_colors(p, &pipe, place);
      const _band_t band = { (const float *)pipe.backbuf, width, top };
      const int cells[4] = { quarter ? from : 0, quarter ? 0 : from,
                             quarter ? until : picture->width, quarter ? picture->height : until };
      if(picture->kind == DT_APP_SEARCH_SCAN)
        _read_scan(&colors, &band, cells, picture);
      else
        _read_light(&colors, &band, cells, raw, measured ? mosaic : NULL, picture);
      g_atomic_int_set(&g.done, (int)(1000.0 * until / all));
    }
    g_atomic_int_set(&g.over, TRUE);
    if(thread) g_thread_join(thread);
    if(g.stopped)
      end = DT_APP_SEARCH_STOPPED;
    else if(done)
      end = DT_APP_SEARCH_DONE;
    // what it holds is as large as all that the search needs
    dt_dev_pixelpipe_cleanup(&pipe);
  }
  dt_mipmap_cache_release(&buffer);
  return end;
}

/* ---- what the photo looks like in the end ---- */

// the places of the picture in what the module receives, and back
static void _from_picture(const dt_app_picture_t *picture,
                          float *at,
                          const size_t count)
{
  const _way_t *way = &picture->way;
  for(size_t i = 0; i < 2 * count; i += 2)
  {
    const float x = at[i] * picture->k + 0.5f * (picture->k - 1);
    const float y = at[i + 1] * picture->k + 0.5f * (picture->k - 1);
    for(int c = 0; c < 2; c++) at[i + c] = way->start[c] + x * way->right[c] + y * way->down[c];
  }
}

static void _to_picture(const dt_app_picture_t *picture,
                        float *at,
                        const size_t count)
{
  const _way_t *way = &picture->way;
  for(size_t i = 0; i < 2 * count; i += 2)
  {
    const float x = at[i] - way->start[0], y = at[i + 1] - way->start[1];
    at[i] = (x * way->right[0] + y * way->right[1] - 0.5f * (picture->k - 1)) / picture->k;
    at[i + 1] = (x * way->down[0] + y * way->down[1] - 0.5f * (picture->k - 1)) / picture->k;
  }
}

#define LOOK_SIDE 120

/* All that comes after the module is not redone for each defect: a small photo
   tells what each value becomes. A negative is then seen as one, whatever
   module turns it. Without it the picture is shown as it is. */
static void _find_look(_photo_t *p,
                       const dt_imgid_t imgid,
                       dt_app_picture_t *picture)
{
  for(int c = 0; c < 3; c++)
    for(int v = 0; v < 256; v++) picture->look[c][v] = v;
  picture->negative = FALSE;

  dt_mipmap_buffer_t small;
  dt_mipmap_cache_get(&small, imgid, DT_MIPMAP_F, DT_MIPMAP_BLOCKING, 'r');
  dt_dev_pixelpipe_t pipe, places;
  const gboolean open = small.buf && small.width && small.height
                        && dt_dev_pixelpipe_init_thumbnail(&pipe, small.width, small.height);
  if(open)
  {
    dt_ioppr_resync_modules_order(&p->dev);
    dt_dev_pixelpipe_set_input(&pipe, &p->dev, (float *)small.buf, small.width, small.height, small.iscale);
    dt_dev_pixelpipe_set_icc(&pipe, DT_COLORSPACE_SRGB, "", DT_INTENT_PERCEPTUAL);
    dt_dev_pixelpipe_create_nodes(&pipe, &p->dev);
    dt_dev_pixelpipe_synch_all(&pipe, &p->dev);
    dt_dev_pixelpipe_get_dimensions(&pipe, &p->dev, small.width, small.height, &pipe.processed_width,
                                    &pipe.processed_height);
    dt_dev_pixelpipe_process_no_gamma(&pipe, &p->dev, 0, 0, pipe.processed_width, pipe.processed_height,
                                      1.0f);
  }
  const int place = open && pipe.backbuf ? _open_pipe(p, &places, NULL, 1.0f, NULL) : 0;
  if(place)
  {
    const int width = pipe.backbuf_width, height = pipe.backbuf_height;
    const float *out = (const float *)pipe.backbuf;
    const size_t count = LOOK_SIDE * LOOK_SIDE;
    float *at = g_new(float, 2 * count);
    float *seen = g_new(float, 3 * count);
    for(size_t i = 0; i < count; i++)
    {
      const int x = (i % LOOK_SIDE + 0.5f) * width / LOOK_SIDE, y = (i / LOOK_SIDE + 0.5f) * height / LOOK_SIDE;
      at[2 * i] = x;
      at[2 * i + 1] = y;
      for(int c = 0; c < 3; c++) seen[3 * i + c] = 255.0f * out[4 * ((size_t)width * y + x) + c];
    }
    dt_dev_distort_backtransform_plus(&p->dev, &pipe, 0, DT_DEV_TRANSFORM_DIR_ALL, at, count);
    for(size_t i = 0; i < count; i++)
    {
      at[2 * i] *= (float)p->width / pipe.iwidth;
      at[2 * i + 1] *= (float)p->height / pipe.iheight;
    }
    dt_dev_distort_transform_plus(&p->dev, &places, place, DT_DEV_TRANSFORM_DIR_BACK_EXCL, at, count);
    _to_picture(picture, at, count);
    picture->negative = dt_app_look_find(picture->bytes, picture->width, picture->height, at, seen, count,
                                         MAX(1, picture->way.width / picture->k / small.width),
                                         picture->look);
    g_free(at);
    g_free(seen);
    dt_dev_pixelpipe_cleanup(&places);
  }
  if(open) dt_dev_pixelpipe_cleanup(&pipe);
  dt_mipmap_cache_release(&small);
}

/* ---- from the picture to the original ---- */

static gboolean _to_original(_photo_t *p,
                             const dt_app_picture_t *picture,
                             const dt_app_search_order_t *order,
                             dt_app_defects_t *found)
{
  dt_dev_pixelpipe_t pipe;
  const int place = _open_pipe(p, &pipe, NULL, 1.0f, NULL);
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
  _from_picture(picture, at, n / 2);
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

static _photo_t *_open_photo(const dt_imgid_t imgid)
{
  // the caches wait forever for a photo that was removed
  if(!dt_image_exists(imgid)) return NULL;
  _photo_t *p = g_new0(_photo_t, 1);
  dt_dev_init(&p->dev, FALSE);
  dt_dev_load_image(&p->dev, imgid);
  return p;
}

static void _close_photo(_photo_t *p)
{
  dt_dev_cleanup(&p->dev);
  g_free(p);
}

dt_app_search_end_t dt_app_search_photo(const dt_app_search_order_t *order,
                                        const dt_app_search_watch_t *watch,
                                        dt_app_defects_t **found,
                                        dt_app_picture_t **kept)
{
  *found = NULL;
  if(kept) *kept = NULL;
  _photo_t *p = _open_photo(order->imgid);
  if(!p) return DT_APP_SEARCH_UNREADABLE;
  dt_app_picture_t *picture = g_new0(dt_app_picture_t, 1);
  picture->kind = order->kind;
  dt_app_search_end_t end = _develop(p, order->imgid, watch, picture);
  if(end == DT_APP_SEARCH_DONE)
  {
    _rest_t rest = { watch, FALSE };
    const dt_app_search_watch_t own = { _step, &rest };
    if(order->kind == DT_APP_SEARCH_SCAN)
      *found = dt_app_search_scan(picture->bytes, picture->width, picture->height, &own);
    else if(order->kind == DT_APP_SEARCH_SENSOR)
      *found = dt_app_search_sensor(picture->light, picture->width, picture->height, picture->width, &own);
    else
      *found = dt_app_search_skin(picture->light, picture->width, picture->height, picture->width, &own);
    dt_free_align(picture->light);
    picture->light = NULL;
    if(!*found)
      end = rest.stopped ? DT_APP_SEARCH_STOPPED : DT_APP_SEARCH_FAILED;
    else if(!_to_original(p, picture, order, *found))
    {
      dt_app_defects_free(*found);
      *found = NULL;
      end = DT_APP_SEARCH_FAILED;
    }
  }
  if(end == DT_APP_SEARCH_DONE && kept)
  {
    _find_look(p, order->imgid, picture);
    *kept = picture;
  }
  else
    dt_app_picture_free(picture);
  _close_photo(p);
  return end;
}

/* ---- the areas and the sources ---- */

// c in the picture. at: its points there, after three that tell what a length
// is; back: those three in the original, 0 to 1
static dt_app_patch_t _patch(const dt_app_correction_t *c,
                             const float *at,
                             const float *back)
{
  dt_app_patch_t patch = { .count = c->count, .points = (float *)at + 6, .soft = c->asked_soft,
                           .exact = c->tool == DT_APP_CLONE };
  const float scale = 0.5f * (hypotf(at[2] - at[0], at[3] - at[1]) + hypotf(at[4] - at[0], at[5] - at[1]));
  patch.radius = c->asked_radius * scale;
  for(int k = 0; k < 2; k++)
  {
    patch.right[k] = back ? back[2 + k] - back[k] : 0.0f;
    patch.down[k] = back ? back[4 + k] - back[k] : 0.0f;
    patch.origin[k] = back ? back[k] - at[0] * patch.right[k] - at[1] * patch.down[k] : 0.0f;
  }
  return patch;
}

dt_app_search_end_t dt_app_search_sources(const dt_imgid_t imgid,
                                          dt_app_picture_t **known,
                                          dt_app_correction_t *corrections,
                                          const int count,
                                          const GList *others,
                                          const dt_app_search_watch_t *watch,
                                          dt_app_patches_t **drawn)
{
  if(drawn) *drawn = NULL;
  _photo_t *p = _open_photo(imgid);
  if(!p) return DT_APP_SEARCH_UNREADABLE;
  dt_app_search_end_t end = DT_APP_SEARCH_DONE;
  p->width = p->dev.image_storage.width;
  p->height = p->dev.image_storage.height;
  dt_dev_pixelpipe_t pipe;
  dt_hash_t state = DT_INVALID_HASH;
  int place = p->width > 0 && p->height > 0 ? _open_pipe(p, &pipe, NULL, 1.0f, &state) : 0;
  if(!place || !(*known)->bytes || (*known)->state != state)
  {
    // the lens or the rotation, that were changed since: the picture is not the
    // one the module will receive
    if(place) dt_dev_pixelpipe_cleanup(&pipe);
    place = 0;
    dt_app_picture_t *new = g_new0(dt_app_picture_t, 1);
    new->kind = (*known)->kind;
    end = _develop(p, imgid, watch, new);
    if(end == DT_APP_SEARCH_DONE)
    {
      dt_free_align(new->light);
      new->light = NULL;
      _find_look(p, imgid, new);
      dt_app_picture_free(*known);
      *known = new;
      place = _open_pipe(p, &pipe, NULL, 1.0f, NULL);
      if(!place) end = DT_APP_SEARCH_FAILED;
    }
    else
      dt_app_picture_free(new);
  }
  if(!place)
  {
    _close_photo(p);
    return end;
  }

  const dt_app_picture_t *picture = *known;
  const float side = MIN(p->width, p->height);
  const int others_count = g_list_length((GList *)others), total = count + others_count;
  const dt_app_correction_t **all = g_new(const dt_app_correction_t *, total + 1);
  for(int i = 0; i < count; i++) all[i] = corrections + i;
  int next = count;
  for(const GList *l = others; l; l = g_list_next(l)) all[next++] = l->data;
  size_t size = 0;
  for(int i = 0; i < total; i++) size += 3 + all[i]->count;
  float *at = g_new(float, 2 * size + 2), *to = at;
  for(int i = 0; i < total; i++)
  {
    const float *c = all[i]->points;
    // a hundredth of the photo: less would be lost in the precision
    const float x = c[0] * p->width, y = c[1] * p->height, far = 0.01f * side;
    const float own[6] = { x, y, x + far, y, x, y + far };
    memcpy(to, own, sizeof(own));
    to += 6;
    for(int k = 0; k < all[i]->count; k++, to += 2)
    {
      to[0] = c[2 * k] * p->width;
      to[1] = c[2 * k + 1] * p->height;
    }
  }
  dt_dev_distort_transform_plus(&p->dev, &pipe, place, DT_DEV_TRANSFORM_DIR_BACK_EXCL, at, size);
  _to_picture(picture, at, size);

  // around each one, what a pixel of the picture is in the original
  float *back = g_new(float, 6 * count + 6);
  to = at;
  for(int i = 0; i < count; i++)
  {
    const float own[6] = { to[0], to[1], to[0] + 10.0f, to[1], to[0], to[1] + 10.0f };
    memcpy(back + 6 * i, own, sizeof(own));
    to += 6 + 2 * all[i]->count;
  }
  _from_picture(picture, back, 3 * (size_t)count);
  dt_dev_distort_backtransform_plus(&p->dev, &pipe, place, DT_DEV_TRANSFORM_DIR_BACK_EXCL, back,
                                    3 * (size_t)count);
  dt_app_patch_t *patches = g_new(dt_app_patch_t, total + 1);
  to = at;
  for(int i = 0; i < total; i++)
  {
    // what a hundredth became is told for one: the radius is a part of the side
    dt_app_correction_t c = *all[i];
    if(i >= count)
    {
      c.asked_radius = c.radius;
      c.asked_soft = c.soft;
    }
    c.asked_radius *= 100.0f;
    float mine[6];
    if(i < count)
      for(int k = 0; k < 2; k++)
      {
        const float size_k = k ? p->height : p->width;
        const float *b = back + 6 * i;
        mine[k] = b[k] / size_k;
        mine[2 + k] = (b[k] + (b[2 + k] - b[k]) / 10.0f) / size_k;
        mine[4 + k] = (b[k] + (b[4 + k] - b[k]) / 10.0f) / size_k;
      }
    patches[i] = _patch(&c, to, i < count ? mine : NULL);
    to += 6 + 2 * all[i]->count;
  }

  if(!dt_app_patches_find(picture->bytes, picture->width, picture->height, patches, count,
                          patches + count, others_count, watch))
    end = DT_APP_SEARCH_STOPPED;
  else
  {
    for(int i = 0; i < count; i++)
      memcpy(back + 2 * i, patches[i].source, sizeof(float) * 2);
    _from_picture(picture, back, count);
    dt_dev_distort_backtransform_plus(&p->dev, &pipe, place, DT_DEV_TRANSFORM_DIR_BACK_EXCL, back, count);
    to = at;
    for(int i = 0; i < count; i++)
    {
      dt_app_correction_t *c = corrections + i;
      const dt_app_patch_t *patch = patches + i;
      const float hundred = 0.5f * (hypotf(to[2] - to[0], to[3] - to[1]) + hypotf(to[4] - to[0], to[5] - to[1]));
      to += 6 + 2 * c->count;
      c->radius = patch->radius / hundred / 100.0f;
      c->soft = patch->soft;
      c->source[0] = back[2 * i] / p->width;
      c->source[1] = back[2 * i + 1] / p->height;
      c->doubt = patch->doubt;
      c->auto_source = TRUE;
      c->found = patch->placed;
    }
  }
  g_free(all);
  g_free(back);
  if(drawn && end == DT_APP_SEARCH_DONE)
  {
    *drawn = g_new(dt_app_patches_t, 1);
    **drawn = (dt_app_patches_t){ count, patches, at };
  }
  else
  {
    g_free(at);
    g_free(patches);
  }
  dt_dev_pixelpipe_cleanup(&pipe);
  _close_photo(p);
  return end;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
