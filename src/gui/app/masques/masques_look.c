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
#include "gui/app/masques/masques_look.h"

#include "common/colorspaces_inline_conversions.h"
#include "common/iop_profile.h"
#include "common/mipmap_cache.h"
#include "control/control.h"
#include "control/jobs.h"
#include "develop/blend.h"
#include "develop/develop.h"
#include "develop/masks.h"
#include "develop/pixelpipe_hb.h"
#include "gui/app/app_shell.h"
#include "gui/app/retouche/screen.h"

#include <math.h>
#include <string.h>

/* ---- the zone ---- */

#define STEP 2    // pixels of the view for one of the zone
#define KNOT 16   // and for one place carried back through the distortions
#define MOST 125  // of 255: the photo is seen through it

static struct
{
  cairo_surface_t *surface;
  dt_hash_t key;
  // of a module that is off
  float *mask;
  dt_iop_roi_t roi;
  dt_hash_t mask_key;
} _l;

static void _forget_surface(void)
{
  if(_l.surface) cairo_surface_destroy(_l.surface);
  _l.surface = NULL;
  _l.key = 0;
}

void dt_app_zone_look_forget(void)
{
  _forget_surface();
  dt_free_align(_l.mask);
  _l.mask = NULL;
}

gboolean dt_app_zone_look_keep(void)
{
  dt_develop_t *dev = darktable.develop;
  if(!dev || !dev->full.pipe || dev->full.pipe->store_all_raster_masks) return FALSE;
  dev->full.pipe->store_all_raster_masks = TRUE;
  if(dev->preview_pipe) dev->preview_pipe->store_all_raster_masks = TRUE;
  return TRUE;
}

typedef struct _read_t
{
  const float *mask;
  dt_iop_roi_t roi;
} _read_t;

#define SMALL 1000 // side of a zone drawn here

static dt_hash_t _hash_forms(dt_iop_module_t *carrier)
{
  dt_develop_t *dev = darktable.develop;
  dt_hash_t key = DT_INITHASH;
  dt_pthread_mutex_lock(&dev->history_mutex);
  dt_masks_form_t *form = dt_masks_get_from_id(dev, carrier->blend_params->mask_id);
  if(form) key = dt_masks_group_hash(key, form);
  dt_pthread_mutex_unlock(&dev->history_mutex);
  return key;
}

/* The zone of a module that is off is in no pipe: drawn here, small, once for
   each change. A pipe takes the shapes and frees them without busy_mutex
   (dt_dev_pixelpipe_process()): a copy of it has its own. */
static gboolean _render(dt_dev_pixelpipe_t *pipe,
                        dt_iop_module_t *carrier)
{
  dt_develop_t *dev = darktable.develop;
  const dt_hash_t key = _hash_forms(carrier);
  if(_l.mask && _l.mask_key == key) return TRUE;
  // before the other lock, as a pipe does (dt_dev_pixelpipe_change()), and until
  // the end: the shapes take it again to go through the distortions, and a pipe
  // that has it waits for the other one
  dt_pthread_mutex_lock(&dev->history_mutex);
  GList *forms = dt_masks_dup_forms_deep(dev->forms, NULL);
  gboolean done = FALSE;
  if(!dt_pthread_mutex_trylock(&pipe->busy_mutex))
  {
    dt_dev_pixelpipe_iop_t *piece = dt_dev_distort_get_iop_pipe(dev, pipe, carrier);
    dt_masks_form_t *form = dt_masks_get_from_id_ext(forms, carrier->blend_params->mask_id);
    if(piece && form && piece->buf_out.width > 0 && piece->buf_out.height > 0)
    {
      dt_iop_roi_t roi = piece->buf_out;
      roi.x = roi.y = 0;
      roi.scale = MIN(1.0f, SMALL / (float)MAX(roi.width, roi.height));
      roi.width = MAX(1, (int)(roi.width * roi.scale));
      roi.height = MAX(1, (int)(roi.height * roi.scale));
      dt_free_align(_l.mask);
      _l.mask = dt_alloc_align_float((size_t)roi.width * roi.height);
      if(_l.mask)
      {
        dt_dev_pixelpipe_t mine = *pipe;
        mine.forms = forms;
        // it says nothing about a module that was never on
        dt_dev_pixelpipe_iop_t alone = *piece;
        alone.pipe = &mine;
        alone.blendop_data = carrier->blend_params;
        if(!dt_masks_group_render_roi(carrier, &alone, form, &roi, _l.mask, NULL))
          memset(_l.mask, 0, sizeof(float) * roi.width * roi.height);
        _l.roi = roi;
        _l.mask_key = key;
        done = TRUE;
      }
    }
    dt_pthread_mutex_unlock(&pipe->busy_mutex);
  }
  dt_pthread_mutex_unlock(&dev->history_mutex);
  g_list_free_full(forms, (GDestroyNotify)dt_masks_free_form);
  return done;
}

/* the pipe replaces its masks under busy_mutex: with it only. A pipe at work is
   not waited for: what was drawn stays until it is done */
static gboolean _read(_read_t *r,
                      dt_dev_pixelpipe_t *pipe,
                      dt_iop_module_t *carrier)
{
  dt_dev_pixelpipe_iop_t *piece = dt_dev_distort_get_iop_pipe(darktable.develop, pipe, carrier);
  if(!carrier->enabled)
  {
    // by _render(), for the preview
    r->mask = pipe == darktable.develop->preview_pipe ? _l.mask : NULL;
    r->roi = _l.roi;
    return r->mask != NULL;
  }
  r->mask = piece && piece->raster_masks
    ? g_hash_table_lookup(piece->raster_masks, GINT_TO_POINTER(BLEND_RASTER_ID)) : NULL;
  if(r->mask) r->roi = piece->processed_roi_out;
  return r->mask && r->roi.width > 0 && r->roi.height > 0;
}

// places in the view, every KNOT pixels, as places in that pipe where the
// module is; NULL if it cannot be said
static float *_knots(dt_dev_pixelpipe_t *pipe,
                     const dt_iop_module_t *carrier,
                     const int columns,
                     const int rows)
{
  float *points = g_new(float, 2 * columns * rows);
  for(int y = 0, i = 0; y < rows; y++)
    for(int x = 0; x < columns; x++, i++)
    {
      points[2 * i] = x * KNOT;
      points[2 * i + 1] = y * KNOT;
    }
  if(!dt_app_screen_to_photo(points, columns * rows))
  {
    g_free(points);
    return NULL;
  }
  for(int i = 0; i < columns * rows; i++)
  {
    points[2 * i] *= pipe->iwidth;
    points[2 * i + 1] *= pipe->iheight;
  }
  dt_dev_distort_transform_plus(darktable.develop, pipe, carrier->iop_order,
                                DT_DEV_TRANSFORM_DIR_BACK_INCL, points, columns * rows);
  return points;
}

static void _fill(const _read_t *r,
                  const float *knots,
                  const int columns,
                  uint8_t *out,
                  const int stride,
                  const int width,
                  const int height,
                  const double color[3])
{
  // cairo wants the color multiplied by its alpha
  uint32_t shades[MOST + 1];
  for(int a = 0; a <= MOST; a++)
    shades[a] = (uint32_t)a << 24 | (uint32_t)(a * color[0] + 0.5) << 16
      | (uint32_t)(a * color[1] + 0.5) << 8 | (uint32_t)(a * color[2] + 0.5);
  const float scale = r->roi.scale;
  DT_OMP_FOR()
  for(int y = 0; y < height; y++)
  {
    uint32_t *line = (uint32_t *)(out + (size_t)y * stride);
    const float fy = (float)(y * STEP) / KNOT;
    const int ky = fy;
    const float ty = fy - ky;
    for(int x = 0; x < width; x++)
    {
      const float fx = (float)(x * STEP) / KNOT;
      const int kx = fx;
      const float tx = fx - kx;
      const float *a = knots + 2 * (ky * columns + kx), *b = a + 2 * columns;
      float at[2];
      for(int k = 0; k < 2; k++)
        at[k] = (1.0f - ty) * ((1.0f - tx) * a[k] + tx * a[2 + k])
          + ty * ((1.0f - tx) * b[k] + tx * b[2 + k]);
      const float mx = at[0] * scale - r->roi.x, my = at[1] * scale - r->roi.y;
      // a place that no distortion gives back is not a number: outside too
      const gboolean in = mx >= 0.0f && my >= 0.0f && mx < r->roi.width && my < r->roi.height;
      const float m = in ? r->mask[(size_t)my * r->roi.width + (size_t)mx] : 0.0f;
      line[x] = shades[(int)(CLAMPF(m, 0.0f, 1.0f) * MOST + 0.5f)];
    }
  }
}

gboolean dt_app_zone_look_draw(cairo_t *cr,
                               const int width,
                               const int height,
                               dt_iop_module_t *carrier,
                               const double color[3])
{
  dt_dev_viewport_t *port = &darktable.develop->full;
  const dt_hash_t pipes[2] = { port->pipe->backbuf_hash,
                               darktable.develop->preview_pipe->backbuf_hash };
  const float view[] = { port->zoom, port->closeup, port->zoom_scale, port->zoom_x, port->zoom_y,
                         width, height, color[0], color[1], color[2], carrier->multi_priority,
                         port->pipe->output_imgid };
  dt_hash_t key = dt_hash(dt_hash(DT_INITHASH, pipes, sizeof(pipes)), view, sizeof(view));
  if(!carrier->enabled)
  {
    // the photo is the same whatever its zone
    const dt_hash_t forms = _hash_forms(carrier);
    key = dt_hash(key, &forms, sizeof(forms));
    if(!_render(darktable.develop->preview_pipe, carrier)) return FALSE;
  }
  if(key != _l.key || !_l.surface)
  {
    const int columns = width / KNOT + 2, rows = height / KNOT + 2;
    dt_dev_pixelpipe_t *from[] = { port->pipe, darktable.develop->preview_pipe };
    gboolean done = FALSE;
    for(int i = 0; i < G_N_ELEMENTS(from) && !done; i++)
    {
      // before the lock: it waits for that of the history
      float *knots = _knots(from[i], carrier, columns, rows);
      if(knots && !dt_pthread_mutex_trylock(&from[i]->busy_mutex))
      {
        _read_t r;
        if(_read(&r, from[i], carrier))
        {
          _forget_surface();
          _l.surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, (width + STEP - 1) / STEP,
                                                  (height + STEP - 1) / STEP);
          _fill(&r, knots, columns, cairo_image_surface_get_data(_l.surface),
                cairo_image_surface_get_stride(_l.surface),
                cairo_image_surface_get_width(_l.surface),
                cairo_image_surface_get_height(_l.surface), color);
          cairo_surface_mark_dirty(_l.surface);
          _l.key = key;
          done = TRUE;
        }
        dt_pthread_mutex_unlock(&from[i]->busy_mutex);
      }
      g_free(knots);
    }
  }
  if(!_l.surface) return FALSE;
  cairo_save(cr);
  cairo_scale(cr, STEP, STEP);
  cairo_set_source_surface(cr, _l.surface, 0.0, 0.0);
  cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
  cairo_paint(cr);
  cairo_restore(cr);
  return TRUE;
}

double dt_app_zone_look_share(dt_iop_module_t *carrier)
{
  dt_dev_pixelpipe_t *pipe = darktable.develop->preview_pipe;
  if(carrier && !carrier->enabled && !_render(pipe, carrier)) return -1.0;
  if(!carrier || dt_pthread_mutex_trylock(&pipe->busy_mutex)) return -1.0;
  double share = -1.0;
  _read_t r;
  if(_read(&r, pipe, carrier))
  {
    double sum = 0.0;
    const size_t count = (size_t)r.roi.width * r.roi.height;
    for(size_t i = 0; i < count; i++) sum += r.mask[i];
    share = sum / count;
  }
  dt_pthread_mutex_unlock(&pipe->busy_mutex);
  return share;
}

/* ---- a color ---- */

typedef struct _pick_t
{
  dt_imgid_t imgid;
  float u, v;
  float hue, chroma;
  gboolean found;
  dt_app_color_picked_t picked;
  gpointer data;
} _pick_t;

static gboolean _picking;

static gboolean _pick_done(gpointer data)
{
  _pick_t *p = data;
  _picking = FALSE;
  if(p->imgid == dt_app_photo() && dt_app_view() == DT_APP_PHOTO)
  {
    if(p->found) p->picked(p->hue, p->chroma, p->data);
    else dt_app_error("La couleur n’a pas pu être lue", NULL, NULL, NULL);
  }
  g_free(p);
  return G_SOURCE_REMOVE;
}

// the color of a few pixels, in the terms of the ranges of darktable
static gboolean _read_color(const dt_dev_pixelpipe_t *pipe,
                            dt_dev_pixelpipe_iop_t *piece,
                            const float at[2],
                            _pick_t *p)
{
  const int width = pipe->backbuf_width, height = pipe->backbuf_height;
  const float *pixels = (const float *)pipe->backbuf;
  dt_iop_order_iccprofile_info_t profile;
  if(!pixels || !dt_develop_blendif_init_masking_profile(piece, &profile, DEVELOP_BLEND_CS_RGB_SCENE))
    return FALSE;
  const int cx = at[0], cy = at[1];
  if(!(at[0] >= 0.0f) || !(at[1] >= 0.0f) || cx >= width || cy >= height) return FALSE;
  dt_aligned_pixel_t mean = { 0.0f };
  for(int y = MAX(0, cy - 2); y <= MIN(height - 1, cy + 2); y++)
    for(int x = MAX(0, cx - 2); x <= MIN(width - 1, cx + 2); x++)
    {
      const float *pixel = pixels + 4 * ((size_t)y * width + x);
      for(int c = 0; c < 3; c++) mean[c] += pixel[c];
      mean[3] += 1.0f;
    }
  dt_aligned_pixel_t rgb = { 0.0f }, xyz = { 0.0f }, jab = { 0.0f }, jch = { 0.0f };
  for(int c = 0; c < 3; c++) rgb[c] = mean[c] / mean[3];
  // as _blendif_jzczhz() of blends/blendif_rgb_jzczhz.c does
  dt_ioppr_rgb_matrix_to_xyz(rgb, xyz, profile.matrix_out_transposed, profile.lut_in,
                             profile.unbounded_coeffs_in, profile.lutsize, profile.nonlinearlut);
  dt_XYZ_2_JzAzBz(xyz, jab);
  dt_JzAzBz_2_JzCzhz(jab, jch);
  p->chroma = 100.0f * jch[1];
  p->hue = jch[2];
  return isfinite(p->chroma) && isfinite(p->hue);
}

static int32_t _pick_job(dt_job_t *job)
{
  _pick_t *p = g_new(_pick_t, 1);
  *p = *(_pick_t *)dt_control_job_get_params(job);
  dt_develop_t dev;
  dt_dev_init(&dev, FALSE);
  dt_dev_load_image(&dev, p->imgid);
  dt_mipmap_buffer_t buf;
  // the small one, that the preview of the darkroom is made from. As for a
  // thumbnail: a pipe of the darkroom only gives what a screen shows
  dt_mipmap_cache_get(&buf, p->imgid, DT_MIPMAP_F, DT_MIPMAP_BLOCKING, 'r');
  dt_dev_pixelpipe_t pipe;
  if(buf.buf && buf.width && buf.height
     && dt_dev_pixelpipe_init_thumbnail(&pipe, buf.width, buf.height))
  {
    dt_dev_pixelpipe_set_input(&pipe, &dev, (float *)buf.buf, buf.width, buf.height, buf.iscale);
    dt_dev_pixelpipe_create_nodes(&pipe, &dev);
    dt_dev_pixelpipe_synch_all(&pipe, &dev);
    // a new mask comes after the last exposure, and gets what that one gives
    dt_dev_pixelpipe_iop_t *last = NULL;
    for(const GList *l = pipe.nodes; l; l = g_list_next(l))
    {
      dt_dev_pixelpipe_iop_t *piece = l->data;
      if(dt_iop_module_is(piece->module, "exposure")) last = piece;
    }
    gboolean after = FALSE;
    for(const GList *l = pipe.nodes; l; l = g_list_next(l))
    {
      dt_dev_pixelpipe_iop_t *piece = l->data;
      if(after) piece->enabled = FALSE;
      if(piece == last) after = TRUE;
    }
    dt_dev_pixelpipe_get_dimensions(&pipe, &dev, pipe.iwidth, pipe.iheight, &pipe.processed_width,
                                    &pipe.processed_height);
    float at[2] = { p->u * pipe.iwidth, p->v * pipe.iheight };
    dt_dev_distort_transform_plus(&dev, &pipe, 0.0, DT_DEV_TRANSFORM_DIR_ALL, at, 1);
    if(last && !dt_dev_pixelpipe_process_no_gamma(&pipe, &dev, 0, 0, pipe.processed_width,
                                                  pipe.processed_height, 1.0f))
      p->found = _read_color(&pipe, last, at, p);
    dt_dev_pixelpipe_cleanup(&pipe);
  }
  dt_mipmap_cache_release(&buf);
  dt_dev_cleanup(&dev);
  g_main_context_invoke(NULL, _pick_done, p);
  return 0;
}

gboolean dt_app_zone_pick_color(const float u,
                                const float v,
                                dt_app_color_picked_t picked,
                                gpointer data)
{
  if(_picking || dt_app_view() != DT_APP_PHOTO) return FALSE;
  _pick_t *p = g_new0(_pick_t, 1);
  p->imgid = dt_app_photo();
  p->u = u;
  p->v = v;
  p->picked = picked;
  p->data = data;
  dt_job_t *job = dt_control_job_create(_pick_job, "app: color of a mask");
  if(!job)
  {
    g_free(p);
    return FALSE;
  }
  _picking = TRUE;
  // the job reads the history of the photo in the database
  dt_dev_write_history(darktable.develop);
  dt_control_job_set_params(job, p, g_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_FG, job);
  return TRUE;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
