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
#include "gui/app/masques/masques_cut.h"
#include "gui/app/masques/masques_file.h"
#include "gui/app/masques/masques_model.h"

#include "common/dtdata.h"
#include "common/mipmap_cache.h"
#include "common/undo.h"
#include "control/control.h"
#include "control/jobs.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "develop/pixelpipe_hb.h"
#include "imageio/imageio_common.h"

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
  guint64 key, frame; // of the photo without its frame, and of that frame
  GPtrArray *ours; // "exposure 2": the instances of the masks
  dt_app_found_t found; // NULL: nobody waits for it any more
  gboolean undone;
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
  // where each pixel of a stored mask, which covers the original, is in rgb
  float *map;
  int map_width, map_height;
  float scale;
  // what the frame in force shows of it
  guint64 frame;
  gboolean framed;
  dt_app_cut_frame_t shown;
  float *places;   // for shown
  uint8_t *border; // of a scan, NULL without one
  uint8_t *filled; // the photo with something else in its place
} _photo;

static GList *_waiting;   // _job_t, the first one is under way
static gboolean _running; // that one, or one that was given up
static gboolean _forgets;
static int _slow;         // ms

static void _free_frame(void)
{
  dt_free_align(_photo.places);
  g_free(_photo.border);
  g_free(_photo.filled);
  _photo.places = NULL;
  _photo.border = _photo.filled = NULL;
  _photo.framed = FALSE;
}

static void _free_photo(void)
{
  _free_frame();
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

// what makes the frame, or bends it: with one of them the zone would end where
// the photo ends today. Not those that turn it upright or that the sensor needs
static gboolean _is_frame(const dt_iop_module_t *module)
{
  static const char *const ops[] =
    { "crop", "ashift", "clipping", "lens", "borders", "enlargecanvas" };
  for(int i = 0; i < G_N_ELEMENTS(ops); i++)
    if(dt_iop_module_is(module, ops[i])) return TRUE;
  return FALSE;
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
  _photo.scale = scale;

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
    // the sides of the sensor have no picture: as what is beside them
    map[2 * k] = CLAMP(map[2 * k] * scale, 0.0f, width - 1.0f);
    map[2 * k + 1] = CLAMP(map[2 * k + 1] * scale, 0.0f, height - 1.0f);
  }
  _photo.map = map;
  _photo.map_width = w;
  _photo.map_height = h;
}

static void _get_dimensions(dt_dev_pixelpipe_t *pipe,
                            dt_develop_t *dev)
{
  dt_dev_pixelpipe_get_dimensions(pipe, dev, pipe->iwidth, pipe->iheight, &pipe->processed_width,
                                  &pipe->processed_height);
}

// frame: the modules of the frame that are on. They were left out until now
static gboolean _read_frame(dt_dev_pixelpipe_t *pipe,
                            dt_develop_t *dev,
                            const GList *frame)
{
  _free_frame();
  _photo.framed = TRUE;
  if(!frame) return TRUE;
  const int width = _photo.width, height = _photo.height;
  const float scale = _photo.scale;
  const size_t count = (size_t)width * height;
  float *places = _photo.places = dt_alloc_align_float(2 * count);
  if(!places) return FALSE;
  DT_OMP_FOR()
  for(size_t k = 0; k < count; k++)
  {
    places[2 * k] = (k % width + 0.5f) / scale;
    places[2 * k + 1] = (k / width + 0.5f) / scale;
  }
  gboolean ok = dt_dev_distort_backtransform_plus(dev, pipe, 0.0, DT_DEV_TRANSFORM_DIR_ALL, places,
                                                  count);
  for(const GList *l = frame; l; l = g_list_next(l))
    ((dt_dev_pixelpipe_iop_t *)l->data)->enabled = TRUE;
  _get_dimensions(pipe, dev);
  ok = ok && dt_dev_distort_transform_plus(dev, pipe, 0.0, DT_DEV_TRANSFORM_DIR_ALL, places, count);
  const float across = pipe->processed_width, down = pipe->processed_height;
  if(!ok || across < 1.0f || down < 1.0f) return FALSE;
  DT_OMP_FOR()
  for(size_t k = 0; k < count; k++)
  {
    places[2 * k] /= across;
    places[2 * k + 1] /= down;
  }
  _photo.shown = (dt_app_cut_frame_t){ places, across * scale, down * scale };
  _photo.border = dt_app_cut_border(_photo.rgb, width, height, &_photo.shown);
  if(_photo.border)
  {
    _photo.filled = g_try_malloc(3 * count);
    if(!_photo.filled) return FALSE;
    memcpy(_photo.filled, _photo.rgb, 3 * count);
    dt_app_cut_fill(_photo.filled, width, height, _photo.border);
  }
  return TRUE;
}

static gboolean _look(const _job_t *j)
{
  if(_photo.key != j->key) _free_photo();
  if(_photo.map && _photo.framed && _photo.frame == j->frame) return TRUE;
  gboolean ok = FALSE;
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
    GList *frame = NULL;
    // a mask must not change what the next one finds
    for(const GList *l = pipe.nodes; l; l = g_list_next(l))
    {
      dt_dev_pixelpipe_iop_t *piece = l->data;
      if(piece->enabled && _is_frame(piece->module)) frame = g_list_prepend(frame, piece);
      if(_is_listed(j->ours, piece->module) || _is_frame(piece->module)) piece->enabled = FALSE;
    }
    _get_dimensions(&pipe, &dev);
    if(!_photo.map) _read_photo(&pipe, &dev);
    ok = _photo.map && _read_frame(&pipe, &dev, frame);
    g_list_free(frame);
    dt_dev_pixelpipe_cleanup(&pipe);
  }
  dt_mipmap_cache_release(&buf);
  dt_dev_cleanup(&dev);
  _photo.key = j->key;
  _photo.frame = j->frame;
  if(!ok) _free_frame();
  return ok;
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
  const dt_app_cut_frame_t *shown = _photo.places ? &_photo.shown : NULL;
  const uint8_t *rgb = _photo.filled ? _photo.filled : _photo.rgb;
  if(r->what == DT_APP_FIND_SKY) return dt_app_cut_sky(rgb, _photo.width, _photo.height, shown);
  if(r->what == DT_APP_FIND_SKIN) return dt_app_cut_skin(rgb, _photo.width, _photo.height, shown);
  if(!dt_app_model_look(_photo.key, _photo.rgb, _photo.width, _photo.height))
  {
    *failed = TRUE;
    return NULL;
  }
  if(r->what == DT_APP_FIND_SUBJECT)
    return dt_app_cut_subject(rgb, _photo.width, _photo.height, shown, dt_app_model_ask, NULL);
  const int x = CLAMP(r->u * _photo.map_width, 0, _photo.map_width - 1);
  const int y = CLAMP(r->v * _photo.map_height, 0, _photo.map_height - 1);
  const float *at = _photo.map + 2 * ((size_t)y * _photo.map_width + x);
  return dt_app_cut_object(rgb, _photo.width, _photo.height, at[0], at[1], dt_app_model_ask,
                           NULL);
}

/* ---- back in the GUI thread ---- */

static gboolean _write_mask(const _job_t *j,
                            dt_dtdata_ref_t *ref)
{
  if(!dt_dtdata_write_gray(j->imgid, DT_DTDATA_KIND_MASK, DT_DTDATA_ORIGIN_REGENERABLE,
                           "retouche", j->mask, j->width, j->height, 8, ref))
    return FALSE;
  // the same pixels were in it already: they are not written again, even when
  // they are damaged
  int width = 0, height = 0;
  float *mask = dt_dtdata_read_gray(j->imgid, ref, &width, &height);
  dt_free_align(mask);
  return mask != NULL;
}

static dt_masks_form_t *_store(const _job_t *j)
{
  dt_masks_point_object_t *first = calloc(1, sizeof(dt_masks_point_object_t));
  if(!first) return NULL;
  gboolean written = _write_mask(j, &first->ref);
  if(!written)
  {
    char path[PATH_MAX] = { 0 };
    dt_dtdata_path(j->imgid, path, sizeof(path));
    gchar *aside = dt_app_zone_file_mend(path);
    if(aside)
    {
      written = _write_mask(j, &first->ref);
      gchar *name = g_path_get_basename(aside);
      gchar *text = g_strdup_printf("Le fichier des zones de cette photo était abîmé. Il est gardé "
                                    "à côté d’elle : %s", name);
      dt_app_error(text, NULL, NULL, NULL);
      g_free(text);
      g_free(name);
      g_free(aside);
    }
  }
  if(!written)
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

/* An undo gives up what is looked for, as if it was already done: each one that
   waits is a step of the list of darktable, of a type that nothing else uses. */

static gboolean _drop_undone(gpointer data);

static void _undone(gpointer data,
                    const dt_undo_type_t type,
                    const dt_undo_data_t item,
                    const dt_undo_action_t action,
                    GList **imgs)
{
  if(action != DT_ACTION_UNDO) return;
  // the list is being read: it is changed later
  for(GList *l = _waiting; l; l = g_list_next(l))
    if(l->data == data) ((_job_t *)data)->undone = TRUE;
  g_idle_add_full(G_PRIORITY_HIGH, _drop_undone, NULL, NULL);
}

static void _write_steps(void)
{
  dt_undo_clear(darktable.undo, DT_UNDO_MASK);
  // a search changes nothing yet: what could be done again still can
  dt_pthread_mutex_lock(&darktable.undo->mutex);
  GList *again = darktable.undo->redo_list;
  darktable.undo->redo_list = NULL;
  for(GList *l = _waiting; l; l = g_list_next(l))
  {
    const _job_t *j = l->data;
    if(j->found && !j->undone)
      dt_undo_record(darktable.undo, l->data, DT_UNDO_MASK, NULL, _undone, NULL);
  }
  darktable.undo->redo_list = again;
  dt_pthread_mutex_unlock(&darktable.undo->mutex);
  dt_app_refresh();
}

static void _start(void);

// nobody waits for it any more. The one under way is only freed at its end
static void _give_up(_job_t *j,
                     const gboolean tell)
{
  const dt_app_found_t found = j->found;
  const dt_app_find_request_t request = j->request;
  j->found = NULL;
  if(j->progress) dt_app_progress_end(j->progress);
  j->progress = 0;
  if(!_running || j != _waiting->data)
  {
    _waiting = g_list_remove(_waiting, j);
    _free_job(j);
  }
  if(tell && found) found(&request, DT_APP_FIND_DROPPED, NULL);
}

static gboolean _is_here(const _job_t *j)
{
  return j->imgid == dt_app_photo() && dt_app_view() == DT_APP_PHOTO;
}

static void _drop_others(void)
{
  GList *all = g_list_copy(_waiting);
  gboolean any = FALSE;
  for(GList *l = all; l; l = g_list_next(l))
  {
    _job_t *j = l->data;
    // the answer to another one may have taken it away
    if(!g_list_find(_waiting, j) || !j->found || (_is_here(j) && !j->undone)) continue;
    _give_up(j, TRUE);
    any = TRUE;
  }
  g_list_free(all);
  if(any) _write_steps();
}

static gboolean _drop_undone(gpointer data)
{
  _drop_others();
  // also what the undo has left to be done again
  _write_steps();
  return G_SOURCE_REMOVE;
}

static void _photo_changed(gpointer instance,
                           gpointer data)
{
  _drop_others();
}

static gboolean _done(gpointer data)
{
  _job_t *j = data;
  _drop_others();
  _running = FALSE;
  _waiting = g_list_remove(_waiting, j);
  if(j->progress) dt_app_progress_end(j->progress);
  // what it makes comes before those that wait, in the steps too
  if(j->found) dt_undo_clear(darktable.undo, DT_UNDO_MASK);
  if(j->found)
  {
    dt_masks_form_t *form = j->mask ? _store(j) : NULL;
    if(j->failed)
      dt_app_error("La recherche n’a pas pu se faire", NULL, NULL, NULL);
    else if(j->mask && !form)
      dt_app_error("La zone n’a pas pu être enregistrée à côté de la photo", NULL, NULL, NULL);
    j->found(&j->request, form ? DT_APP_FIND_FOUND
                          : j->failed || j->mask ? DT_APP_FIND_FAILED : DT_APP_FIND_NOTHING, form);
    _write_steps();
  }
  _free_job(j);
  _start();
  return G_SOURCE_REMOVE;
}

static int32_t _run(dt_job_t *job)
{
  // it stays in _waiting until _done()
  _job_t *j = dt_control_job_get_params(job);
  if(_slow) g_usleep(1000 * _slow);
  if(_look(j))
  {
    float *mask = _search(&j->request, &j->failed);
    if(mask)
    {
      for(size_t k = 0; _photo.border && k < (size_t)_photo.width * _photo.height; k++)
        if(_photo.border[k]) mask[k] = j->request.rest ? 1.0f : 0.0f;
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

// the photo as it is now: what was found before may be in its history
static void _describe_photo(_job_t *j)
{
  dt_develop_t *dev = darktable.develop;
  j->ours = g_ptr_array_new_with_free_func(g_free);
  // the job reads the history of the photo in the database
  dt_dev_write_history(dev);
  dt_hash_t key = dt_hash(DT_INITHASH, &j->imgid, sizeof(j->imgid)), frame = DT_INITHASH;
  dt_pthread_mutex_lock(&dev->history_mutex);
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *module = l->data;
    if(!module->enabled) continue;
    if(_is_frame(module))
    {
      frame = dt_hash(frame, module->op, strlen(module->op));
      frame = dt_hash(frame, module->params, module->params_size);
      continue;
    }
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
  j->frame = frame;
}

// the next one that waits
static void _start(void)
{
  if(_running) return;
  if(!_waiting)
  {
    if(_forgets) dt_app_find_forget();
    return;
  }
  _job_t *j = _waiting->data;
  _describe_photo(j);
  dt_job_t *job = dt_control_job_create(_run, "app: look for a zone");
  _running = TRUE;
  if(!job)
  {
    j->failed = TRUE;
    g_idle_add(_done, j);
    return;
  }
  dt_control_job_set_params(job, j, NULL);
  dt_control_add_job(DT_JOB_QUEUE_USER_FG, job);
}

gboolean dt_app_finding(void)
{
  for(const GList *l = _waiting; l; l = g_list_next(l))
    if(((_job_t *)l->data)->found) return TRUE;
  return FALSE;
}

gboolean dt_app_find(const dt_app_find_request_t *request,
                     dt_app_found_t found)
{
  static gboolean connected = FALSE;
  if(!connected) DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_IMAGE_CHANGED, _photo_changed, NULL);
  connected = TRUE;
  _drop_others();
  if(dt_app_view() != DT_APP_PHOTO || !dt_is_valid_imgid(dt_app_photo())) return FALSE;
  if(!dt_dtdata_enabled())
  {
    dt_app_error("Cette zone s’enregistre à côté de la photo, et les fichiers à côté des photos sont "
                 "coupés dans les préférences de darktable", NULL, NULL, NULL);
    return FALSE;
  }
  for(const GList *l = _waiting; l; l = g_list_next(l))
  {
    const _job_t *j = l->data;
    const dt_app_find_request_t *r = &j->request;
    if(j->found == found && r->what == request->what && r->rest == request->rest && r->u == request->u && r->v == request->v
       && r->tag == request->tag && r->how == request->how && r->to == request->to)
      return TRUE;
  }
  _job_t *j = g_new0(_job_t, 1);
  j->request = *request;
  j->imgid = dt_app_photo();
  j->found = found;
  j->progress = dt_app_progress_start(_finds[request->what].doing, NULL, NULL);
  _waiting = g_list_append(_waiting, j);
  _forgets = FALSE;
  _write_steps();
  _start();
  return TRUE;
}

gboolean dt_app_find_cancel(dt_app_found_t found,
                            gboolean (*is_over)(const dt_app_find_request_t *request))
{
  GList *all = g_list_copy(_waiting);
  gboolean any = FALSE;
  for(GList *l = all; l; l = g_list_next(l))
  {
    _job_t *j = l->data;
    if(j->found != found || (is_over && !is_over(&j->request))) continue;
    _give_up(j, FALSE);
    any = TRUE;
  }
  g_list_free(all);
  if(any) _write_steps();
  return any;
}

gboolean dt_app_find_is_lost(const dt_masks_form_t *form)
{
  if(!form || !(form->type & DT_MASKS_OBJECT)) return FALSE;
  const dt_dtdata_ref_t *ref = dt_masks_pixel_ref(form);
  gboolean transient = FALSE;
  return !ref || (!dt_masks_pixel_readable(dt_app_photo(), ref, &transient) && !transient);
}

gboolean dt_app_find_place(const dt_masks_form_t *form,
                           float *u,
                           float *v)
{
  dt_app_find_t what;
  if(!dt_app_find_kind(form, &what) || what != DT_APP_FIND_OBJECT || !g_list_next(form->points))
    return FALSE;
  const dt_masks_point_object_t *prompt = g_list_next(form->points)->data;
  *u = prompt->prompt.pos[0];
  *v = prompt->prompt.pos[1];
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

void dt_app_find_slow(const int more)
{
  _slow = MAX(0, more);
}

void dt_app_find_forget(void)
{
  _forgets = _running;
  if(_running) return;
  _free_photo();
  dt_app_model_forget();
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
