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

#include "gui/app/masques/masques_find.h"
#include "gui/app/app_shell.h"
#include "gui/app/masques/masques.h"
#include "gui/app/masques/masques_model.h"

#include "common/dtdata.h"
#include "imageio/imageio_common.h"
#include "common/mipmap_cache.h"
#include "control/control.h"
#include "control/jobs.h"
#include "develop/develop.h"
#include "develop/pixelpipe_hb.h"

#include <math.h>
#include <string.h>

#define SIDE 1536 // as object.c: the model sees 1024, the rest is for the edges
// DT_MASKS_PIXEL_MAX_STORED, that masks.h only has with USE_AI
#define STORED 4096

// the shapes keep these names: they say what to look for again on another photo
static const struct { const char *name, *doing; } _finds[DT_APP_FINDS] =
{
  [DT_APP_FIND_SUBJECT] = { "sujet", "Recherche du sujet…" },
  [DT_APP_FIND_SKY] = { "ciel", "Recherche du ciel…" },
  [DT_APP_FIND_OBJECT] = { "objet", "Recherche de l’objet…" },
  [DT_APP_FIND_SKIN] = { "peau", "Recherche de la peau…" },
};

typedef struct _job_t
{
  dt_app_find_request_t request;
  dt_imgid_t imgid;
  guint64 key;
  GPtrArray *ours; // "exposure 2": the instances of the masks
  dt_app_found_t found;
  gpointer data;
  guint progress;
  gboolean failed;
  float *mask;     // as it is stored
  int width, height;
} _job_t;

// the photo as it was last looked at. Only for the job, one at a time
static struct
{
  guint64 key;
  uint8_t *rgb;
  int width, height;
  // where each pixel of a stored mask, which covers the original, is in rgb;
  // NAN outside of it
  float *map;
  int map_width, map_height;
} _photo;

static gboolean _finding, _forgets;

static void _free_photo(void)
{
  g_free(_photo.rgb);
  dt_free_align(_photo.map);
  memset(&_photo, 0, sizeof(_photo));
}

static void _free_job(void *data)
{
  _job_t *j = data;
  if(j->ours) g_ptr_array_free(j->ours, TRUE);
  g_free(j->mask);
  g_free(j);
}

/* ---- in the job ---- */

static gboolean _is_listed(const GPtrArray *names,
                           const dt_iop_module_t *module)
{
  gchar *name = g_strdup_printf("%s %d", module->op, module->multi_priority);
  gboolean found = FALSE;
  for(guint i = 0; i < names->len && !found; i++)
    found = !strcmp(name, g_ptr_array_index(names, i));
  g_free(name);
  return found;
}

static void _read_photo(dt_dev_pixelpipe_t *pipe,
                        dt_develop_t *dev)
{
  const float scale = MIN(1.0f, SIDE / (float)MAX(pipe->processed_width, pipe->processed_height));
  const int width = pipe->processed_width * scale, height = pipe->processed_height * scale;
  if(width < 8 || height < 8
     || dt_dev_pixelpipe_process_no_gamma(pipe, dev, 0, 0, width, height, scale) || !pipe->backbuf)
    return;
  const float *from = (const float *)pipe->backbuf;
  const size_t count = (size_t)width * height;
  _photo.rgb = g_try_malloc(3 * count);
  if(!_photo.rgb) return;
  for(size_t k = 0; k < count; k++)
    for(int c = 0; c < 3; c++)
      _photo.rgb[3 * k + c] = CLAMP(from[4 * k + c] * 255.0f + 0.5f, 0.0f, 255.0f);
  _photo.width = width;
  _photo.height = height;

  // every pixel of it in one call, as dt_masks_pixel_store() says why
  const float wide = MIN(1.0f, STORED
                               / (scale * MAX(pipe->iwidth, pipe->iheight)));
  const int w = MAX(1, (int)(pipe->iwidth * scale * wide));
  const int h = MAX(1, (int)(pipe->iheight * scale * wide));
  float *map = dt_alloc_align_float((size_t)2 * w * h);
  if(!map) return;
  DT_OMP_FOR()
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++)
    {
      map[2 * ((size_t)y * w + x)] = (x + 0.5f) * pipe->iwidth / w;
      map[2 * ((size_t)y * w + x) + 1] = (y + 0.5f) * pipe->iheight / h;
    }
  if(!dt_dev_distort_transform_plus(dev, pipe, 0.0, DT_DEV_TRANSFORM_DIR_ALL, map, (size_t)w * h))
  {
    dt_free_align(map);
    return;
  }
  // the pixel j of a pipe is at j / scale, not at its middle (masks.h, about
  // dt_masks_pixel_grid_t)
  DT_OMP_FOR()
  for(size_t k = 0; k < (size_t)w * h; k++)
  {
    const float x = map[2 * k], y = map[2 * k + 1];
    const gboolean on = x >= 0.0f && y >= 0.0f && x <= pipe->processed_width
                        && y <= pipe->processed_height;
    map[2 * k] = on ? MIN(x * scale, width - 1.0f) : NAN;
    map[2 * k + 1] = on ? MIN(y * scale, height - 1.0f) : NAN;
  }
  _photo.map = map;
  _photo.map_width = w;
  _photo.map_height = h;
}

static gboolean _look(const _job_t *j)
{
  if(_photo.map && _photo.key == j->key) return TRUE;
  _free_photo();
  dt_develop_t dev;
  dt_dev_init(&dev, FALSE);
  dt_dev_load_image(&dev, j->imgid);
  dt_mipmap_buffer_t buf;
  dt_mipmap_cache_get(&buf, j->imgid, DT_MIPMAP_FULL, DT_MIPMAP_BLOCKING, 'r');
  dt_dev_pixelpipe_t pipe;
  if(buf.buf && buf.width && buf.height
     && dt_dev_pixelpipe_init_export(&pipe, dev.image_storage.width, dev.image_storage.height,
                                     IMAGEIO_RGB | IMAGEIO_INT8, FALSE))
  {
    dt_dev_pixelpipe_set_icc(&pipe, DT_COLORSPACE_SRGB, NULL, DT_INTENT_PERCEPTUAL);
    dt_dev_pixelpipe_set_input(&pipe, &dev, (float *)buf.buf, buf.width, buf.height, buf.iscale);
    dt_dev_pixelpipe_create_nodes(&pipe, &dev);
    dt_dev_pixelpipe_synch_all(&pipe, &dev);
    // a mask must not change what the next one finds
    for(const GList *l = pipe.nodes; l; l = g_list_next(l))
    {
      dt_dev_pixelpipe_iop_t *piece = l->data;
      if(_is_listed(j->ours, piece->module)) piece->enabled = FALSE;
    }
    dt_dev_pixelpipe_get_dimensions(&pipe, &dev, pipe.iwidth, pipe.iheight, &pipe.processed_width,
                                    &pipe.processed_height);
    _read_photo(&pipe, &dev);
    dt_dev_pixelpipe_cleanup(&pipe);
  }
  dt_mipmap_cache_release(&buf);
  dt_dev_cleanup(&dev);
  _photo.key = j->key;
  return _photo.map != NULL;
}

// over the original, as it is stored
static void _lay(_job_t *j,
                 const float *mask)
{
  const int w = _photo.map_width, h = _photo.map_height;
  const int width = _photo.width, height = _photo.height;
  const float *map = _photo.map;
  float *out;
  j->mask = out = g_try_new(float, (size_t)w * h);
  if(!out) return;
  j->width = w;
  j->height = h;
  DT_OMP_FOR()
  for(size_t k = 0; k < (size_t)w * h; k++)
  {
    const float x = map[2 * k], y = map[2 * k + 1];
    if(dt_isnan(x) || dt_isnan(y))
    {
      out[k] = 0.0f;
      continue;
    }
    const int x0 = x, y0 = y;
    const int x1 = MIN(x0 + 1, width - 1), y1 = MIN(y0 + 1, height - 1);
    const float u = x - x0, v = y - y0;
    const float *above = mask + (size_t)y0 * width, *below = mask + (size_t)y1 * width;
    out[k] = (1.0f - v) * ((1.0f - u) * above[x0] + u * above[x1])
                 + v * ((1.0f - u) * below[x0] + u * below[x1]);
  }
}

static float *_search(const dt_app_find_request_t *r,
                      gboolean *failed)
{
  if(r->what == DT_APP_FIND_SKY) return dt_app_cut_sky(_photo.rgb, _photo.width, _photo.height);
  if(r->what == DT_APP_FIND_SKIN) return dt_app_cut_skin(_photo.rgb, _photo.width, _photo.height);
  if(!dt_app_model_look(_photo.key, _photo.rgb, _photo.width, _photo.height))
  {
    *failed = TRUE;
    return NULL;
  }
  if(r->what == DT_APP_FIND_SUBJECT)
    return dt_app_cut_subject(_photo.rgb, _photo.width, _photo.height, dt_app_model_ask, NULL);
  const int x = CLAMP(r->u * _photo.map_width, 0, _photo.map_width - 1);
  const int y = CLAMP(r->v * _photo.map_height, 0, _photo.map_height - 1);
  const float *at = _photo.map + 2 * ((size_t)y * _photo.map_width + x);
  return dt_isnan(at[0]) ? NULL
    : dt_app_cut_object(_photo.rgb, _photo.width, _photo.height, at[0], at[1], dt_app_model_ask,
                        NULL);
}

/* ---- back in the GUI thread ---- */

static dt_masks_form_t *_store(const _job_t *j)
{
  dt_masks_point_object_t *first = calloc(1, sizeof(dt_masks_point_object_t));
  if(!first) return NULL;
  if(!dt_dtdata_write_gray(j->imgid, DT_DTDATA_KIND_MASK, DT_DTDATA_ORIGIN_REGENERABLE,
                           "retouche", j->mask, j->width, j->height, 8, &first->ref))
  {
    free(first);
    return NULL;
  }
  dt_masks_form_t *form = dt_masks_create(DT_MASKS_OBJECT);
  form->formid = NO_MASKID;
  g_strlcpy(form->name, _finds[j->request.what].name, sizeof(form->name));
  form->points = g_list_append(NULL, first);
  if(j->request.what == DT_APP_FIND_OBJECT)
  {
    // darktable refines it from there
    dt_masks_point_object_t *prompt = calloc(1, sizeof(dt_masks_point_object_t));
    if(prompt)
    {
      prompt->prompt.pos[0] = j->request.u;
      prompt->prompt.pos[1] = j->request.v;
      prompt->prompt.label = 1.0f;
      form->points = g_list_append(form->points, prompt);
    }
  }
  return form;
}

static gboolean _done(gpointer data)
{
  _job_t *j = data;
  dt_app_progress_end(j->progress);
  _finding = FALSE;
  if(_forgets) dt_app_find_forget();
  if(j->imgid == dt_app_photo() && dt_app_view() == DT_APP_PHOTO)
  {
    dt_masks_form_t *form = j->mask ? _store(j) : NULL;
    if(j->failed)
      dt_app_error("La recherche n’a pas pu se faire", NULL, NULL, NULL);
    else if(j->mask && !form)
      dt_app_error("La zone n’a pas pu être enregistrée à côté de la photo", NULL, NULL, NULL);
    else
      j->found(&j->request, form, j->data);
  }
  _free_job(j);
  return G_SOURCE_REMOVE;
}

static int32_t _run(dt_job_t *job)
{
  // the job may be freed before _done() runs
  _job_t *j = g_new(_job_t, 1);
  _job_t *given = dt_control_job_get_params(job);
  *j = *given;
  given->ours = NULL;
  if(_look(j))
  {
    float *mask = _search(&j->request, &j->failed);
    if(mask)
    {
      _lay(j, mask);
      j->failed = !j->mask;
    }
    g_free(mask);
  }
  else
    j->failed = TRUE;
  g_main_context_invoke(NULL, _done, j);
  return 0;
}

gboolean dt_app_finding(void)
{
  return _finding;
}

gboolean dt_app_find(const dt_app_find_request_t *request,
                     dt_app_found_t found,
                     gpointer data)
{
  dt_develop_t *dev = darktable.develop;
  if(_finding || dt_app_view() != DT_APP_PHOTO || !dt_is_valid_imgid(dt_app_photo())) return FALSE;
  if(!dt_dtdata_enabled())
  {
    dt_app_error("Cette zone s’enregistre à côté de la photo, et les fichiers à côté des photos sont "
                 "coupés dans les préférences de darktable", NULL, NULL, NULL);
    return FALSE;
  }
  _job_t *j = g_new0(_job_t, 1);
  j->request = *request;
  j->imgid = dt_app_photo();
  j->found = found;
  j->data = data;
  j->ours = g_ptr_array_new_with_free_func(g_free);
  dt_job_t *job = dt_control_job_create(_run, "app: look for a zone");
  if(!job)
  {
    _free_job(j);
    return FALSE;
  }
  // the job reads the history of the photo in the database
  dt_dev_write_history(dev);
  dt_hash_t key = dt_hash(DT_INITHASH, &j->imgid, sizeof(j->imgid));
  dt_pthread_mutex_lock(&dev->history_mutex);
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *module = l->data;
    if(!module->enabled) continue;
    if(dt_app_masques_is_ours(module))
    {
      g_ptr_array_add(j->ours, g_strdup_printf("%s %d", module->op, module->multi_priority));
      continue;
    }
    key = dt_hash(key, module->op, strlen(module->op));
    key = dt_hash(key, module->params, module->params_size);
  }
  dt_pthread_mutex_unlock(&dev->history_mutex);
  // 0 is for nothing
  j->key = key ? key : 1;
  j->progress = dt_app_progress_start(_finds[request->what].doing, NULL, NULL);
  _finding = TRUE;
  dt_control_job_set_params(job, j, _free_job);
  dt_control_add_job(DT_JOB_QUEUE_USER_FG, job);
  return TRUE;
}

gboolean dt_app_find_kind(const dt_masks_form_t *form,
                          dt_app_find_t *what)
{
  if(!form || !(form->type & DT_MASKS_OBJECT)) return FALSE;
  for(int i = 0; i < DT_APP_FINDS; i++)
    if(!strcmp(form->name, _finds[i].name))
    {
      *what = i;
      return TRUE;
    }
  return FALSE;
}

void dt_app_find_forget(void)
{
  _forgets = _finding;
  if(_finding) return;
  _free_photo();
  dt_app_model_forget();
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
