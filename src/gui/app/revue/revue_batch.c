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

#include "gui/app/revue/revue_batch.h"
#include "common/file_location.h"
#include "common/image.h"
#include "common/image_cache.h"
#include "common/mipmap_cache.h"
#include "common/undo.h"
#include "control/control.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_shell.h"
#include "gui/app/export/export_job.h"
#include "gui/app/revue/revue_proposals.h"
#include "gui/app/versions/versions_paste.h"
#include "gui/app/versions/versions_state.h"

#include <glib/gstdio.h>
#include <inttypes.h>
#include <stdio.h>

// a photo that is changed all the time while its sources are looked for
#define TRIES 5

static dt_app_batch_t *_running = NULL;

/* ---- the list ---- */

static void _photo_free(gpointer data)
{
  dt_app_batch_photo_t *photo = data;
  for(int i = 0; i < photo->count; i++) g_free(photo->list[i].points);
  g_free(photo->list);
  g_free(photo->refused);
  g_free(photo->pixels);
  g_free(photo->name);
  g_free(photo);
}

static dt_app_correction_t _copy(const dt_app_correction_t *c)
{
  dt_app_correction_t copy = *c;
  copy.points = g_new(float, 2 * c->count);
  memcpy(copy.points, c->points, sizeof(float) * 2 * c->count);
  return copy;
}

void dt_app_batch_free(dt_app_batch_t *batch)
{
  if(!batch) return;
  g_ptr_array_free(batch->photos, TRUE);
  for(int i = 0; i < batch->places_count; i++) g_free(batch->places[i].points);
  g_free(batch->places);
  g_free(batch);
}

const uint32_t *dt_app_batch_pixels(const dt_app_batch_t *batch,
                                    const int photo,
                                    const int index)
{
  const dt_app_batch_photo_t *p = g_ptr_array_index(batch->photos, photo);
  return p->pixels + 2 * (size_t)batch->size * batch->size * index;
}

gboolean dt_app_batch_running(void)
{
  return _running != NULL;
}

gboolean dt_app_batch_must_wait(void)
{
  return dt_app_export_is_running() || dt_app_paste_unfinished();
}

gboolean dt_app_batch_refuses(void)
{
  // some of its photos would have the corrections, and others not
  const gboolean exports = dt_app_export_is_running();
  if(exports) dt_app_toast("Attends la fin de l’export ou de l’impression");
  return exports || dt_app_paste_refuses();
}

void dt_app_batch_stop(void)
{
  if(_running) g_atomic_int_set(&_running->stop, 1);
}

static void _stop_clicked(gpointer data)
{
  dt_app_batch_stop();
}

static gboolean _goes_on(const dt_app_batch_t *batch)
{
  return !g_atomic_int_get(&batch->stop) && dt_control_running();
}

/* ---- the sources in one photo ---- */

typedef struct _part_t
{
  dt_app_batch_t *batch;
  double from, size; // of the whole progress
} _part_t;

static gboolean _step(gpointer data,
                      const float done)
{
  const _part_t *part = data;
  dt_app_progress_set(part->batch->progress, part->from + part->size * done);
  return _goes_on(part->batch);
}

static gboolean _is_readable(const dt_imgid_t imgid)
{
  // darktable develops a photo that it cannot read all the same, as a skull
  dt_mipmap_buffer_t buffer;
  dt_mipmap_cache_get(&buffer, imgid, DT_MIPMAP_FULL, DT_MIPMAP_BLOCKING, 'r');
  const gboolean readable = buffer.buf && buffer.width > 0 && buffer.height > 0;
  dt_mipmap_cache_release(&buffer);
  return readable;
}

static void _open(dt_develop_t *dev,
                  const dt_imgid_t imgid)
{
  dt_dev_init(dev, FALSE);
  dt_dev_load_image(dev, imgid);
  dt_dev_pop_history_items_ext(dev, dev->history_end);
}

static void _take_places(const dt_app_batch_t *batch,
                         dt_app_batch_photo_t *photo,
                         const dt_develop_t *dev,
                         const GList *others)
{
  photo->list = g_new0(dt_app_correction_t, batch->places_count + 1);
  photo->refused = g_new0(gboolean, batch->places_count + 1);
  for(int i = 0; i < batch->places_count; i++)
  {
    const dt_app_correction_t *place = batch->places + i;
    if(dt_app_place_is_covered(others, place->points[0], place->points[1], dev->image_storage.width,
                               dev->image_storage.height))
      photo->already++;
    else
      photo->list[photo->count++] = _copy(place);
  }
}

// draw: as well
static dt_app_search_end_t _find(dt_app_batch_t *batch,
                                 dt_app_batch_photo_t *photo,
                                 const dt_app_search_watch_t *watch,
                                 const gboolean draw)
{
  if(!dt_image_exists(photo->imgid) || !_is_readable(photo->imgid)) return DT_APP_SEARCH_UNREADABLE;
  dt_app_state_t before = dt_app_state_read(photo->imgid);
  photo->settings = before.settings;
  dt_develop_t dev;
  _open(&dev, photo->imgid);
  GList *others = dt_app_corrections_list_closed(&dev);
  if(!photo->list) _take_places(batch, photo, &dev, others);
  dt_dev_cleanup(&dev);
  // a photo that was never opened got darktable's first modules from that
  dt_app_state_t opened = dt_app_state_read(photo->imgid);

  dt_app_search_end_t end = DT_APP_SEARCH_DONE;
  if(photo->count)
  {
    dt_app_picture_t *picture = dt_app_picture_empty(DT_APP_SEARCH_SENSOR);
    dt_app_patches_t *patches = NULL;
    end = dt_app_search_sources(photo->imgid, &picture, photo->list, photo->count, others, watch, &patches);
    if(end == DT_APP_SEARCH_DONE && draw)
    {
      const size_t one = (size_t)batch->size * batch->size;
      photo->pixels = g_new0(uint32_t, 2 * one * photo->count);
      for(int i = 0; i < photo->count; i++)
        if(photo->list[i].found)
          dt_app_picture_draw(picture, patches->list + i, batch->size, photo->pixels + 2 * one * i,
                              photo->pixels + 2 * one * i + one);
    }
    dt_app_patches_free(patches);
    dt_app_picture_free(picture);
  }
  dt_app_corrections_free(others);
  if(opened.settings != before.settings) dt_app_state_replace(photo->imgid, &opened, &before);
  dt_app_state_clear(photo->imgid, &opened);
  dt_app_state_clear(photo->imgid, &before);
  return end;
}

/* ---- before anything is changed ---- */

static gboolean _prepared(gpointer data)
{
  dt_app_batch_t *batch = data;
  _running = NULL;
  dt_app_progress_end(batch->progress);
  batch->ready(batch);
  return G_SOURCE_REMOVE;
}

static int32_t _prepare(dt_job_t *job)
{
  dt_app_batch_t *batch = dt_control_job_get_params(job);
  for(guint i = 0; i < batch->photos->len && !batch->stopped; i++)
  {
    dt_app_batch_photo_t *photo = g_ptr_array_index(batch->photos, i);
    _part_t part = { batch, (double)i / batch->photos->len, 1.0 / batch->photos->len };
    const dt_app_search_watch_t watch = { _step, &part };
    const dt_app_search_end_t end = _step(&part, 0.0f) ? _find(batch, photo, &watch, TRUE)
                                                       : DT_APP_SEARCH_STOPPED;
    batch->stopped = end == DT_APP_SEARCH_STOPPED;
    photo->unreadable = end != DT_APP_SEARCH_DONE;
  }
  if(dt_control_running())
    g_idle_add(_prepared, batch);
  return 0;
}

static void _start(dt_app_batch_t *batch,
                   const char *text,
                   int32_t (*run)(dt_job_t *job))
{
  batch->progress = dt_app_progress_start(text, _stop_clicked, NULL);
  _running = batch;
  dt_job_t *job = dt_control_job_create(run, "app series");
  dt_control_job_set_params(job, batch, NULL);
  dt_control_add_job(DT_JOB_QUEUE_USER_BG, job);
}

void dt_app_batch_prepare(GList *imgids,
                          const dt_app_correction_t *places,
                          const int count,
                          const int size,
                          void (*ready)(dt_app_batch_t *batch))
{
  dt_app_batch_t *batch = g_new0(dt_app_batch_t, 1);
  batch->photos = g_ptr_array_new_with_free_func(_photo_free);
  for(const GList *l = imgids; l; l = g_list_next(l))
  {
    dt_app_batch_photo_t *photo = g_new0(dt_app_batch_photo_t, 1);
    photo->imgid = GPOINTER_TO_INT(l->data);
    const dt_image_t *image = dt_image_cache_get(photo->imgid, 'r');
    photo->name = g_strdup(image ? image->filename : "?");
    dt_image_cache_read_release(image);
    g_ptr_array_add(batch->photos, photo);
  }
  g_list_free(imgids);
  batch->places = g_new(dt_app_correction_t, count);
  for(int i = 0; i < count; i++) batch->places[i] = _copy(places + i);
  batch->places_count = count;
  // a large series keeps smaller pictures: 400 MB at most
  const double most = sqrt(400e6 / (2.0 * sizeof(uint32_t) * MAX(1, (double)count * batch->photos->len)));
  batch->size = CLAMP((int)most, 16, size);
  batch->ready = ready;
  if(darktable.develop && dt_app_in_darkroom()) dt_dev_write_history(darktable.develop);
  _start(batch, "Recherche de sources dans la série…", _prepare);
}

/* ---- the step to undo ---- */

typedef struct _done_t
{
  dt_imgid_t imgid;
  dt_app_state_t before, after;
} _done_t;

// in the list of undos from the start: an undo meanwhile is one of this series
typedef struct _undo_t
{
  int users;         // the list of undos, and the work
  GPtrArray *photos; // _done_t
  gboolean undone;   // as last asked for
} _undo_t;

typedef struct _work_t
{
  dt_app_batch_t *batch;
  _undo_t *step;
  GPtrArray *failed;  // names
  int asked, corrections, lost;
  // the photo that is about to be written, for the trace
  dt_imgid_t writing;
  dt_hash_t settings;
} _work_t;

static _work_t *_work = NULL;

static void _done_free(gpointer data)
{
  _done_t *done = data;
  dt_app_state_clear(done->imgid, &done->before);
  dt_app_state_clear(done->imgid, &done->after);
  g_free(done);
}

static void _undo_free(gpointer data)
{
  _undo_t *step = data;
  if(--step->users) return;
  g_ptr_array_free(step->photos, TRUE);
  g_free(step);
}

static gboolean _on_screen(const dt_imgid_t imgid)
{
  return dt_app_in_darkroom() && darktable.develop->image_storage.id == imgid;
}

// the photo view keeps its own copy of the settings, and writes it later
static void _reload(const dt_imgid_t imgid)
{
  if(!_on_screen(imgid)) return;
  dt_dev_reload_history_items(darktable.develop);
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_DEVELOP_HISTORY_INVALIDATED);
  dt_app_photo_changed();
}

static void _put(const _undo_t *step)
{
  if(dt_app_in_darkroom()) dt_dev_write_history(darktable.develop);
  int newer = 0;
  dt_database_start_transaction(darktable.db);
  for(guint i = 0; i < step->photos->len; i++)
  {
    const _done_t *done = g_ptr_array_index(step->photos, i);
    if(!dt_image_exists(done->imgid)) continue;
    // changed since: that work is not thrown away
    if(!dt_app_state_replace(done->imgid, step->undone ? &done->after : &done->before,
                             step->undone ? &done->before : &done->after))
      newer++;
  }
  dt_database_release_transaction(darktable.db);
  for(guint i = 0; i < step->photos->len; i++) _reload(((_done_t *)g_ptr_array_index(step->photos, i))->imgid);
  if(!newer) return;
  char *text = newer == 1
    ? g_strdup("1 photo a été modifiée depuis : elle reste comme elle est")
    : g_strdup_printf("%d photos ont été modifiées depuis : elles restent comme elles sont", newer);
  dt_app_message(text, FALSE, NULL, NULL, NULL);
  g_free(text);
}

static void _pop(gpointer user_data,
                 const dt_undo_type_t type,
                 const dt_undo_data_t data,
                 const dt_undo_action_t action,
                 GList **imgs)
{
  // imgs stays empty: darktable would date the last change of its photos to now
  _undo_t *step = data;
  step->undone = action == DT_ACTION_UNDO;
  if(_work && step == _work->step)
    // the photo at work is finished first, see _finished()
    dt_app_batch_stop();
  else
    _put(step);
}

/* ---- one photo ---- */

typedef enum _end_t
{
  _MADE = 0,
  _OTHER,      // it changed since, or was opened or closed: once more
  _UNREADABLE,
  _FAILED,
} _end_t;

// those to make, their points are those of the photo
static dt_app_correction_t *_kept(const dt_app_batch_photo_t *photo,
                                  int *count)
{
  dt_app_correction_t *list = g_new(dt_app_correction_t, photo->count + 1);
  *count = 0;
  for(int i = 0; i < photo->count; i++)
    if(photo->list[i].found && !photo->refused[i]) list[(*count)++] = photo->list[i];
  return list;
}

static void _trace(const _work_t *work);

// a kill may come once it is written and before it is counted
static void _trace_writing(_work_t *work,
                           const dt_imgid_t imgid,
                           const dt_hash_t settings)
{
  work->writing = imgid;
  work->settings = settings;
  _trace(work);
}

static void _add_done(_work_t *work,
                      const dt_imgid_t imgid,
                      const dt_app_state_t *before)
{
  _done_t *done = g_new0(_done_t, 1);
  done->imgid = imgid;
  done->before = *before;
  done->after = dt_app_state_read(imgid);
  g_ptr_array_add(work->step->photos, done);
  work->writing = NO_IMGID;
}

typedef struct _call_t
{
  GMutex lock;
  GCond told;
  gboolean over;
  gint users;
  _work_t *work;
  const dt_app_batch_photo_t *photo;
  gboolean written; // the photo was just changed in the library
  _end_t end;
} _call_t;

static void _call_free(_call_t *call)
{
  if(!g_atomic_int_dec_and_test(&call->users)) return;
  g_mutex_clear(&call->lock);
  g_cond_clear(&call->told);
  g_free(call);
}

// the one on screen is corrected as by hand, but for its own undo step
static _end_t _make_on_screen(_work_t *work,
                              const dt_app_batch_photo_t *photo)
{
  dt_develop_t *dev = darktable.develop;
  dt_dev_write_history(dev);
  dt_app_state_t before = dt_app_state_read(photo->imgid);
  _end_t end = _OTHER;
  if(before.settings == photo->settings && dt_app_view() == DT_APP_PHOTO)
  {
    int count = 0;
    dt_app_correction_t *list = _kept(photo, &count);
    _trace_writing(work, photo->imgid, before.settings);
    dt_undo_disable_next(darktable.undo);
    const int added = dt_app_corrections_add(list, count, NULL);
    darktable.undo->disable_next = FALSE;
    g_free(list);
    dt_dev_write_history(dev);
    if(added == count)
    {
      dt_app_state_changed(photo->imgid);
      _add_done(work, photo->imgid, &before);
      dt_app_refresh();
      return _MADE;
    }
    end = _FAILED;
    if(added)
    {
      dt_app_state_write(photo->imgid, &before);
      _reload(photo->imgid);
    }
  }
  dt_app_state_clear(photo->imgid, &before);
  return end;
}

static gboolean _called(gpointer data)
{
  _call_t *call = data;
  g_mutex_lock(&call->lock);
  if(call->written)
    _reload(call->photo->imgid);
  else
    call->end = _on_screen(call->photo->imgid) ? _make_on_screen(call->work, call->photo) : _OTHER;
  call->over = TRUE;
  g_cond_signal(&call->told);
  g_mutex_unlock(&call->lock);
  _call_free(call);
  return G_SOURCE_REMOVE;
}

// waits for the GUI thread, that may be waiting for this one to quit
static _end_t _call(_work_t *work,
                    const dt_app_batch_photo_t *photo,
                    const gboolean written)
{
  _call_t *call = g_new0(_call_t, 1);
  g_mutex_init(&call->lock);
  g_cond_init(&call->told);
  call->users = 2;
  call->work = work;
  call->photo = photo;
  call->written = written;
  call->end = _OTHER;
  g_idle_add_full(G_PRIORITY_DEFAULT, _called, call, NULL);
  g_mutex_lock(&call->lock);
  while(!call->over && dt_control_running())
    g_cond_wait_until(&call->told, &call->lock, g_get_monotonic_time() + 100 * G_TIME_SPAN_MILLISECOND);
  const _end_t end = call->end;
  g_mutex_unlock(&call->lock);
  _call_free(call);
  return end;
}

static _end_t _make_closed(_work_t *work,
                           const dt_app_batch_photo_t *photo)
{
  const dt_imgid_t imgid = photo->imgid;
  if(!dt_image_exists(imgid) || !_is_readable(imgid)) return _UNREADABLE;
  dt_app_state_t before = dt_app_state_read(imgid);
  if(before.settings != photo->settings)
  {
    dt_app_state_clear(imgid, &before);
    return _OTHER;
  }
  int count = 0;
  dt_app_correction_t *list = _kept(photo, &count);
  dt_develop_t dev;
  _open(&dev, imgid);
  dt_app_state_t opened = dt_app_state_read(imgid);
  _end_t end = dt_app_corrections_add_closed(&dev, list, count) == count ? _MADE : _FAILED;
  g_free(list);
  if(end == _MADE)
  {
    // the thumbnail, or a photo opened just now, may have written meanwhile
    dt_lock_image(imgid);
    if(dt_app_state_hash(imgid) == opened.settings)
    {
      _trace_writing(work, imgid, opened.settings);
      dt_database_start_transaction(darktable.db);
      dt_dev_write_history_ext(&dev, imgid);
      dt_database_release_transaction(darktable.db);
    }
    else
      end = _OTHER;
    dt_unlock_image(imgid);
  }
  dt_dev_cleanup(&dev);
  if(end == _MADE)
  {
    dt_app_state_changed(imgid);
    _add_done(work, imgid, &before);
    _call(work, photo, TRUE);
  }
  else
  {
    if(opened.settings != before.settings) dt_app_state_replace(imgid, &opened, &before);
    dt_app_state_clear(imgid, &before);
  }
  dt_app_state_clear(imgid, &opened);
  return end;
}

static _end_t _make(_work_t *work,
                    dt_app_batch_photo_t *photo,
                    const _part_t *part)
{
  const dt_app_search_watch_t watch = { _step, (gpointer)part };
  _end_t end = _OTHER;
  for(int i = 0; i < TRIES && end == _OTHER; i++)
  {
    if(i)
    {
      const dt_app_search_end_t found = _find(work->batch, photo, &watch, FALSE);
      if(found == DT_APP_SEARCH_STOPPED) return _OTHER;
      if(found != DT_APP_SEARCH_DONE) return found == DT_APP_SEARCH_UNREADABLE ? _UNREADABLE : _FAILED;
    }
    end = _call(work, photo, FALSE);
    if(end == _OTHER && _goes_on(work->batch)) end = _make_closed(work, photo);
  }
  return end;
}

/* ---- all of them ---- */

// "photos seen/changed/asked for", then the one being written and its settings
// before that: a crash leaves no other trace of those that were not done
static char *_trace_path(void)
{
  char dir[PATH_MAX] = { 0 };
  dt_loc_get_user_config_dir(dir, sizeof(dir));
  return g_build_filename(dir, "app-serie", NULL);
}

static void _trace(const _work_t *work)
{
  char *path = _trace_path();
  if(work)
  {
    const int done = work->step->photos->len;
    char *text = g_strdup_printf("%d/%d/%d/%d/%" PRIu64, done + (int)work->failed->len, done, work->asked,
                                 work->writing, work->settings);
    g_file_set_contents(path, text, -1, NULL);
    g_free(text);
  }
  else
    g_unlink(path);
  g_free(path);
}

static void _tell(const _work_t *work)
{
  const int done = work->step->photos->len, failed = work->failed->len;
  if(work->step->undone)
  {
    dt_app_toast(done ? "Série arrêtée et annulée" : "Série arrêtée");
    return;
  }
  GString *text = g_string_new(done + failed < work->asked ? "Arrêté : " : NULL);
  g_string_append_printf(text, "%d %s à %d photo%s", work->corrections,
                         work->corrections > 1 ? "corrections appliquées" : "correction appliquée", done,
                         done > 1 ? "s" : "");
  if(done < work->asked) g_string_append_printf(text, " sur %d", work->asked);
  if(work->lost)
    g_string_append_printf(text, ". %d %s rien de propre autour à copier", work->lost,
                           work->lost > 1 ? "n’ont" : "n’a");
  if(failed)
  {
    g_string_append(text, ". Laissées comme elles sont : ");
    const int shown = MIN(failed, 5);
    for(int i = 0; i < shown; i++)
      g_string_append_printf(text, "%s%s", i ? ", " : "", (const char *)g_ptr_array_index(work->failed, i));
    if(failed > shown) g_string_append_printf(text, " et %d autres", failed - shown);
  }
  if(failed || work->lost)
    dt_app_message(text->str, failed > 0, NULL, NULL, NULL);
  else
    dt_app_toast(text->str);
  g_string_free(text, TRUE);
}

static gboolean _finished(gpointer data)
{
  _work_t *work = data;
  _running = NULL;
  _work = NULL;
  dt_app_paste_hold(NULL, NULL);
  dt_app_progress_end(work->batch->progress);
  _trace(NULL);
  _tell(work);
  if(work->step->undone) _put(work->step);
  _undo_free(work->step);
  g_ptr_array_free(work->failed, TRUE);
  dt_app_batch_free(work->batch);
  g_free(work);
  dt_app_refresh();
  dt_control_queue_redraw_center();
  return G_SOURCE_REMOVE;
}

static int32_t _apply(dt_job_t *job)
{
  _work_t *work = _work;
  dt_app_batch_t *batch = dt_control_job_get_params(job);
  int seen = 0;
  for(guint i = 0; i < batch->photos->len && _goes_on(batch); i++)
  {
    dt_app_batch_photo_t *photo = g_ptr_array_index(batch->photos, i);
    int count = 0, asked = 0;
    for(int k = 0; k < photo->count; k++) asked += photo->list[k].found && !photo->refused[k];
    if(!asked) continue;
    const _part_t part = { batch, (double)seen++ / work->asked, 1.0 / work->asked };
    dt_app_progress_set(batch->progress, part.from);
    const _end_t end = _make(work, photo, &part);
    if(end == _MADE)
    {
      g_free(_kept(photo, &count));
      work->corrections += count;
      work->lost += MAX(0, asked - count);
    }
    else if(end != _OTHER || _goes_on(batch))
      g_ptr_array_add(work->failed, g_strdup(photo->name));
    _trace(work);
  }
  // quitting: nothing on the GUI thread runs any more, the next start tells it
  if(dt_control_running()) g_idle_add(_finished, work);
  return 0;
}

void dt_app_batch_apply(dt_app_batch_t *batch)
{
  int asked = 0;
  for(guint i = 0; i < batch->photos->len; i++)
  {
    const dt_app_batch_photo_t *photo = g_ptr_array_index(batch->photos, i);
    int count = 0;
    g_free(_kept(photo, &count));
    asked += count > 0;
  }
  if(!asked || _running || dt_app_batch_refuses())
  {
    dt_app_batch_free(batch);
    return;
  }
  dt_app_paste_hold("Attends la fin de la série", "La correction de la série n’est pas finie");
  g_atomic_int_set(&batch->stop, 0);
  _work = g_new0(_work_t, 1);
  _work->batch = batch;
  _work->asked = asked;
  _work->failed = g_ptr_array_new_with_free_func(g_free);
  _work->step = g_new0(_undo_t, 1);
  _work->step->users = 2;
  _work->step->photos = g_ptr_array_new_with_free_func(_done_free);
  // as a paste of the settings: see dt_app_paste_start()
  dt_undo_start_group(darktable.undo, DT_UNDO_APP_SETTINGS);
  dt_undo_record(darktable.undo, NULL, DT_UNDO_APP_SETTINGS, _work->step, _pop, _undo_free);
  dt_undo_end_group(darktable.undo);
  _trace(_work);
  _start(batch, "Correction de la série…", _apply);
}

void dt_app_batch_tell_interrupted(void)
{
  int seen = 0, done = 0, count = 0;
  dt_imgid_t writing = NO_IMGID;
  dt_hash_t settings = 0;
  char *path = _trace_path(), *trace = NULL;
  g_file_get_contents(path, &trace, NULL, NULL);
  g_free(path);
  const int read = trace ? sscanf(trace, "%d/%d/%d/%d/%" SCNu64, &seen, &done, &count, &writing, &settings) : 0;
  if(read == 5 && dt_is_valid_imgid(writing) && dt_image_exists(writing)
     && dt_app_state_hash(writing) != settings)
  {
    // it was written, but not counted, nor its .xmp
    dt_app_state_changed(writing);
    seen++;
    done++;
  }
  if(read >= 3 && seen < count)
  {
    char *text = g_strdup_printf("La correction de la série a été interrompue après %d photo%s sur %d.",
                                 done, done > 1 ? "s" : "", count);
    dt_app_message(text, TRUE, NULL, NULL, NULL);
    g_free(text);
  }
  if(trace) _trace(NULL);
  g_free(trace);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
