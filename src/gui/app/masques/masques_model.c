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

#include "gui/app/masques/masques_model.h"

#ifdef HAVE_AI
#include "common/ai/segmentation.h"
#include "common/ai_models.h"
#include "common/curl_tools.h"
#include "control/conf.h"

#include <math.h>

#define TASK "mask"
// the one of data/ai_models.json that takes boxes, and the smallest
#define MODEL "mask-object-sam21-small"

static dt_ai_environment_t *_env;
static dt_seg_context_t *_seg;
static guint64 _key;

static dt_app_model_state_t _state(void)
{
  if(!dt_ai_registry_is_enabled()) return DT_APP_MODEL_MISSING;
  gchar *id = dt_ai_models_get_active_for_task(TASK);
  gchar *path = id && *id ? dt_ai_models_get_path(id) : NULL;
  const gboolean there = path != NULL;
  g_free(path);
  g_free(id);
  return there ? DT_APP_MODEL_READY : DT_APP_MODEL_MISSING;
}

static void _forget(void)
{
  dt_seg_free(_seg);
  _seg = NULL;
  _key = 0;
}

static gboolean _load(void)
{
  if(!_env) _env = dt_ai_env_init(NULL);
  if(!_env) return FALSE;
  gchar *id = dt_ai_models_get_active_for_task(TASK);
  _seg = id ? dt_seg_load(_env, id) : NULL;
  g_free(id);
  return _seg != NULL;
}

static gboolean _look(const guint64 key,
                      const uint8_t *rgb,
                      const int width,
                      const int height)
{
  if(_seg && _key == key && dt_seg_is_encoded(_seg)) return TRUE;
  if(!_seg && !_load()) return FALSE;
  dt_seg_reset_encoding(_seg);
  gboolean done = dt_seg_encode_image(_seg, rgb, width, height);
  if(!done)
  {
    // as object.c does when the graphics card gives up
    _forget();
    dt_ai_env_set_provider(_env, DT_AI_PROVIDER_CPU);
    done = _load() && dt_seg_encode_image(_seg, rgb, width, height);
  }
  _key = done ? key : 0;
  return done;
}

static float *_ask(const dt_app_cut_point_t *points,
                   const int count,
                   gpointer data)
{
  if(!_seg || !dt_seg_is_encoded(_seg)) return NULL;
  const gboolean boxes = dt_seg_supports_box(_seg);
  dt_seg_point_t *asked = g_new(dt_seg_point_t, count + 1);
  int n = 0;
  for(int i = 0; i < count; i++)
    if(points[i].label < 2 || boxes)
      asked[n++] = (dt_seg_point_t){ points[i].x, points[i].y, points[i].label };
  // a box alone, for a model that has none: its middle
  if(!n && count == 2)
    asked[n++] = (dt_seg_point_t){ 0.5f * (points[0].x + points[1].x),
                                   0.5f * (points[0].y + points[1].y), 1 };
  int width = 0, height = 0;
  // each question is a new one, not a correction of the last
  dt_seg_reset_prev_mask(_seg);
  float *mask = n ? dt_seg_compute_mask(_seg, asked, n, &width, &height) : NULL;
  g_free(asked);
  return mask;
}

#ifdef HAVE_AI_DOWNLOAD
static gint64 _size(void)
{
  dt_ai_models_init_lazy();
  const char *repository = dt_ai_models_official_repository();
  if(!repository) return 0;
  // the list of the repository says it too, but ai_models.c leaves out the
  // models of its own catalog. Only the header is read here
  gchar *url = g_strdup_printf("https://github.com/%s/releases/latest/download/" MODEL ".dtmodel",
                               repository);
  curl_off_t size = 0;
  CURL *curl = curl_easy_init();
  if(curl)
  {
    dt_curl_init(curl, FALSE);
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
    if(curl_easy_perform(curl) != CURLE_OK
       || curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &size) != CURLE_OK)
      size = 0;
    curl_easy_cleanup(curl);
  }
  g_free(url);
  return MAX(size, 0);
}

typedef struct _progress_t
{
  void (*fraction)(const double done, gpointer data);
  gpointer data;
} _progress_t;

static void _progress(const char *id,
                      const double progress,
                      gpointer data)
{
  const _progress_t *p = data;
  p->fraction(progress, p->data);
}

static gchar *_download(void (*fraction)(const double done, gpointer data),
                        gpointer data,
                        const gboolean *stop)
{
  dt_ai_models_init_lazy();
  _progress_t p = { fraction, data };
  gchar *error = dt_ai_models_download_sync(MODEL, _progress, &p, stop);
  if(error) return error;
  dt_conf_set_bool("plugins/ai/enabled", TRUE);
  dt_ai_registry_set_enabled(TRUE);
  dt_ai_models_set_active_for_task(TASK, MODEL);
  return NULL;
}
#else
static gint64 _size(void)
{
  return 0;
}

static gchar *_download(void (*fraction)(const double done, gpointer data),
                        gpointer data,
                        const gboolean *stop)
{
  return g_strdup("USE_AI_DOWNLOAD=OFF");
}
#endif

static const dt_app_model_t _real = { _state, _look, _ask, _forget, _size, _download };
static const dt_app_model_t *_model = &_real;

#else

static const dt_app_model_t *_model;

#endif // HAVE_AI

void dt_app_model_replace(const dt_app_model_t *model)
{
#ifdef HAVE_AI
  _model = model ? model : &_real;
#else
  _model = model;
#endif
}

dt_app_model_state_t dt_app_model_state(void)
{
  return _model ? _model->state() : DT_APP_MODEL_NONE;
}

gboolean dt_app_model_look(const guint64 key,
                           const uint8_t *rgb,
                           const int width,
                           const int height)
{
  return _model && _model->look(key, rgb, width, height);
}

float *dt_app_model_ask(const dt_app_cut_point_t *points,
                        const int count,
                        gpointer data)
{
  return _model ? _model->ask(points, count, data) : NULL;
}

void dt_app_model_forget(void)
{
  if(_model) _model->forget();
}

gint64 dt_app_model_size(void)
{
  return _model ? _model->size() : 0;
}

gchar *dt_app_model_download(void (*fraction)(const double done, gpointer data),
                             gpointer data,
                             const gboolean *stop)
{
  return _model ? _model->download(fraction, data, stop) : g_strdup("USE_AI=OFF");
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
