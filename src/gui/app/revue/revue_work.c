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

#include "gui/app/revue/revue_work.h"
#include "control/control.h"
#include "develop/develop.h"
#include "develop/imageop.h"
#include "gui/app/app_shell.h"

static void _free(dt_app_work_t *w)
{
  dt_app_defects_free(w->found);
  dt_app_picture_free(w->picture);
  for(int i = 0; i < w->count; i++) g_free(w->corrections[i].points);
  g_free(w->corrections);
  dt_app_patches_free(w->patches);
  dt_app_corrections_free(w->others);
  if(w->free_data) w->free_data(w->data);
  g_free(w);
}

static gboolean _step(gpointer data,
                      const float done)
{
  dt_app_work_t *w = data;
  // nobody would wait for it any more
  if(g_atomic_int_get(&w->stop) || !dt_control_running()) return FALSE;
  dt_app_progress_set(w->progress, done > 0.0f ? done : -1.0);
  return TRUE;
}

static gboolean _told(gpointer data)
{
  dt_app_work_t *w = data;
  dt_app_progress_end(w->progress);
  if(!w->left) w->done(w);
  _free(w);
  return G_SOURCE_REMOVE;
}

static int32_t _run(dt_job_t *job)
{
  dt_app_work_t *w = dt_control_job_get_params(job);
  const dt_app_search_watch_t watch = { _step, w };
  if(!_step(w, 0.0f))
    w->end = DT_APP_SEARCH_STOPPED;
  else if(w->corrections)
    w->end = dt_app_search_sources(w->order.imgid, &w->picture, w->corrections, w->count, w->others, &watch,
                                   &w->patches);
  else
    w->end = dt_app_search_photo(&w->order, &watch, &w->found, &w->picture);
  g_idle_add(_told, w);
  return 0;
}

static void _stop_clicked(gpointer data)
{
  dt_app_work_stop(data);
}

static void _start(dt_app_work_t *w,
                   const char *text)
{
  dt_dev_write_history(darktable.develop);
  w->progress = dt_app_progress_start(text, _stop_clicked, w);
  dt_app_progress_set(w->progress, -1.0);
  dt_job_t *job = dt_control_job_create(&_run, "app defects");
  dt_control_job_set_params(job, w, NULL);
  dt_control_add_job(DT_JOB_QUEUE_USER_BG, job);
}

dt_app_work_t *dt_app_work_search(const dt_imgid_t imgid,
                                  const dt_app_search_kind_t kind,
                                  void (*done)(dt_app_work_t *work))
{
  dt_app_work_t *w = g_new0(dt_app_work_t, 1);
  w->order = (dt_app_search_order_t){ .imgid = imgid, .kind = kind };
  w->done = done;
  _start(w, kind == DT_APP_SEARCH_SKIN ? "Recherche des boutons…" : "Recherche des poussières…");
  return w;
}

dt_app_work_t *dt_app_work_sources(const dt_imgid_t imgid,
                                   dt_app_picture_t *picture,
                                   const dt_app_correction_t *corrections,
                                   const int count,
                                   const char *text,
                                   void (*done)(dt_app_work_t *work))
{
  dt_app_work_t *w = g_new0(dt_app_work_t, 1);
  w->order.imgid = imgid;
  w->picture = picture;
  w->corrections = g_new(dt_app_correction_t, count);
  for(int i = 0; i < count; i++)
  {
    w->corrections[i] = corrections[i];
    w->corrections[i].points = g_new(float, 2 * corrections[i].count);
    memcpy(w->corrections[i].points, corrections[i].points, sizeof(float) * 2 * corrections[i].count);
  }
  w->count = count;
  w->others = dt_app_corrections_list();
  w->stamp = dt_app_work_stamp();
  w->done = done;
  _start(w, text);
  return w;
}

void dt_app_work_stop(dt_app_work_t *work)
{
  g_atomic_int_set(&work->stop, TRUE);
}

void dt_app_work_leave(dt_app_work_t *work)
{
  work->left = TRUE;
  dt_app_work_stop(work);
}

dt_hash_t dt_app_work_stamp(void)
{
  dt_develop_t *dev = darktable.develop;
  dt_hash_t hash = dt_hash(DT_INITHASH, &dev->image_storage.id, sizeof(dt_imgid_t));
  dt_pthread_mutex_lock(&dev->history_mutex);
  int place = INT_MAX;
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *m = l->data;
    if(dt_iop_module_is(m, "retouch")) place = MIN(place, m->iop_order);
  }
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    dt_iop_module_t *m = l->data;
    if(!m->enabled || dt_iop_module_is(m, "retouch")
       || (m->iop_order > place && !(m->operation_tags() & IOP_TAG_DISTORT)))
      continue;
    hash = dt_hash(hash, m->op, strlen(m->op));
    hash = dt_hash(hash, &m->iop_order, sizeof(m->iop_order));
    hash = dt_hash(hash, m->params, m->params_size);
  }
  dt_pthread_mutex_unlock(&dev->history_mutex);

  GList *corrections = dt_app_corrections_list();
  for(const GList *l = corrections; l; l = g_list_next(l))
  {
    const dt_app_correction_t *c = l->data;
    const float values[] = { c->id, c->disabled, c->radius, c->soft, c->source[0], c->source[1] };
    hash = dt_hash(hash, values, sizeof(values));
    hash = dt_hash(hash, c->points, sizeof(float) * 2 * c->count);
  }
  dt_app_corrections_free(corrections);
  return hash;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
