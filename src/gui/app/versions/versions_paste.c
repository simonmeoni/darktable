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

#include "gui/app/versions/versions_paste.h"
#include "common/file_location.h"
#include "common/image_cache.h"
#include "common/undo.h"
#include "control/control.h"
#include "control/jobs.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "gui/app/app_internal.h"
#include "gui/app/export/export_job.h"
#include "gui/app/reglages/reglages_panel.h"
#include "gui/app/revue/revue_batch.h"
#include "gui/app/versions/versions_calc.h"
#include "gui/app/versions/versions_session.h"
#include "gui/app/versions/versions_state.h"

#include <glib/gstdio.h>
#include <stdio.h>

typedef struct _photo_t
{
  dt_imgid_t imgid;
  dt_app_state_t before, after;
} _photo_t;

// what an undo gives back. In the list of undos from the start of the paste: an
// undo meanwhile is one of this paste, not of what was done before it
typedef struct _step_t
{
  int users;           // the list of undos, and the paste
  GPtrArray *photos;   // of _photo_t
  gboolean undone;     // as last asked for
} _step_t;

typedef struct _run_t
{
  dt_app_copied_t copied;
  GList *asked;
  int count;
  _step_t *step;
  GPtrArray *failed;   // names of the files
  int positives;       // that a negative was put on
  gint stop;
  guint message;
} _run_t;

static _run_t *_running = NULL;
// the photo that the job has to itself, from before it reads it to after it has
// written it. Given to it by the GUI thread, that opens the photos: the one that
// is open is never given, and this one is not opened before it is given back
static gint _given = NO_IMGID;
// steps that were undone or done again while a paste was stopping
static GList *_waiting = NULL;
// photos left before the end of a conversion, to write after what runs: _left_t
static GList *_left = NULL;
static guint _left_id = 0;
// why nothing may be pasted now, NULL: nothing prevents it
static const char *_held = NULL, *_unfinished = NULL;

typedef struct _left_t
{
  dt_imgid_t imgid;
  dt_app_copied_t copied;
} _left_t;

void dt_app_paste_hold(const char *why,
                       const char *unfinished)
{
  _held = why;
  _unfinished = unfinished;
  if(!why) dt_app_export_question_ends();
}

const char *dt_app_paste_unfinished(void)
{
  return (_running && _running->copied.turned) || (_left && !_running && !_unfinished)
           ? "La conversion d’un négatif n’est pas finie"
         : _running ? "Le collage des réglages n’est pas fini" : _unfinished;
}

gboolean dt_app_paste_running(void)
{
  return _running != NULL;
}

gboolean dt_app_paste_refuses(void)
{
  if(_running || _held)
    dt_app_toast(_held                     ? _held
                 : _running->copied.turned ? "Attends la fin de la conversion du négatif"
                                           : "Attends la fin du collage des réglages");
  return _running != NULL || _held;
}

static void _photo_free(gpointer data)
{
  _photo_t *photo = data;
  dt_app_state_clear(photo->imgid, &photo->before);
  dt_app_state_clear(photo->imgid, &photo->after);
  g_free(photo);
}

static char *_name(const dt_imgid_t imgid)
{
  const dt_image_t *image = dt_image_cache_get(imgid, 'r');
  char *name = g_strdup(image ? image->filename : "?");
  dt_image_cache_read_release(image);
  return name;
}

static gboolean _is_open(const dt_imgid_t imgid)
{
  return dt_app_in_darkroom() && darktable.develop->image_storage.id == imgid;
}

// the photo view keeps its own copy of the settings, and writes it later
static void _reload_open(void)
{
  dt_dev_reload_history_items(darktable.develop);
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_DEVELOP_HISTORY_INVALIDATED);
  dt_app_photo_changed();
}

/* ---- the step to undo ---- */

static void _step_free(gpointer data)
{
  _step_t *step = data;
  if(--step->users) return;
  g_ptr_array_free(step->photos, TRUE);
  g_free(step);
}

static void _put(const GPtrArray *photos,
                 const gboolean undo)
{
  if(dt_app_in_darkroom()) dt_dev_write_history(darktable.develop);
  int newer = 0;
  gboolean open = FALSE;
  dt_database_start_transaction(darktable.db);
  for(guint i = 0; i < photos->len; i++)
  {
    const _photo_t *photo = g_ptr_array_index(photos, i);
    if(!dt_image_exists(photo->imgid)) continue;
    const dt_app_state_t *from = undo ? &photo->after : &photo->before;
    const dt_app_state_t *to = undo ? &photo->before : &photo->after;
    if(dt_app_state_replace(photo->imgid, from, to))
      open |= _is_open(photo->imgid);
    // changed since: that work is not thrown away. The photo that was open has a
    // step of its own, that may have been undone already
    else if(dt_app_state_hash(photo->imgid) != to->settings)
      newer++;
  }
  dt_database_release_transaction(darktable.db);
  if(open) _reload_open();
  if(newer)
  {
    char *text = newer == 1
      ? g_strdup("1 photo a été modifiée depuis : elle reste comme elle est")
      : g_strdup_printf("%d photos ont été modifiées depuis : elles restent comme elles sont",
                        newer);
    dt_app_message(text, FALSE, NULL, NULL, NULL);
    g_free(text);
  }
}

static void _pop(gpointer user_data,
                 const dt_undo_type_t type,
                 const dt_undo_data_t data,
                 const dt_undo_action_t action,
                 GList **imgs)
{
  // imgs stays empty: darktable would date the last change of its photos to now
  _step_t *step = data;
  step->undone = action == DT_ACTION_UNDO;
  if(!_running)
    _put(step->photos, step->undone);
  else if(step == _running->step)
    // the photo at work is finished first, see _finished()
    g_atomic_int_set(&_running->stop, 1);
  else
  {
    step->users++;
    _waiting = g_list_append(_waiting, step);
  }
}

/* ---- the work ---- */

// "photos seen/changed/asked for" while they are changed. A file: a crash
// leaves no other trace of the photos that were not done
static char *_trace_path(void)
{
  char dir[PATH_MAX] = { 0 };
  dt_loc_get_user_config_dir(dir, sizeof(dir));
  return g_build_filename(dir, "app-paste", NULL);
}

static void _trace(const char *text)
{
  char *path = _trace_path();
  if(text)
    g_file_set_contents(path, text, -1, NULL);
  else
    g_unlink(path);
  g_free(path);
}

static void _run_free(gpointer data)
{
  _run_t *run = data;
  g_list_free(run->asked);
  _step_free(run->step);
  g_ptr_array_free(run->failed, TRUE);
  g_free(run);
}

static void _tell_converted(const dt_imgid_t imgid)
{
  char *name = _name(imgid);
  char *text = g_strdup_printf("Négatif converti : %s", name);
  dt_app_toast(text);
  g_free(text);
  g_free(name);
}

static void _tell(const _run_t *run)
{
  const int done = run->step->photos->len, failed = run->failed->len;
  GString *text = g_string_new(NULL);
  if(run->step->undone)
  {
    dt_app_toast(run->copied.turned ? "Conversion annulée"
                 : done ? "Collage arrêté et annulé" : "Collage arrêté");
    g_string_free(text, TRUE);
    return;
  }
  if(run->copied.turned && done)
  {
    _tell_converted(GPOINTER_TO_INT(run->asked->data));
    g_string_free(text, TRUE);
    return;
  }
  if(done + failed < run->count) g_string_append(text, "Arrêté : ");
  g_string_append_printf(text, done + failed < run->count ? "réglages collés sur %d photo%s"
                         : "Réglages collés sur %d photo%s", done, done > 1 ? "s" : "");
  if(done < run->count) g_string_append_printf(text, " sur %d", run->count);
  if(run->positives)
    g_string_append_printf(text, run->positives == 1 ? ". %d ne ressemble pas à un négatif"
                                                     : ". %d ne ressemblent pas à des négatifs",
                           run->positives);
  if(failed)
  {
    g_string_append(text, failed == 1 ? ". Illisible, laissée comme elle est : "
                                      : ". Illisibles, laissées comme elles sont : ");
    const int shown = MIN(failed, 5);
    for(int i = 0; i < shown; i++)
      g_string_append_printf(text, "%s%s", i ? ", " : "",
                             (const char *)g_ptr_array_index(run->failed, i));
    if(failed > shown) g_string_append_printf(text, " et %d autres", failed - shown);
    dt_app_message(text->str, TRUE, NULL, NULL, NULL);
  }
  else
    dt_app_toast(text->str);
  g_string_free(text, TRUE);
}

static gboolean _finished(gpointer data)
{
  _run_t *run = data;
  _running = NULL;
  dt_app_export_question_ends();
  dt_app_progress_end(run->message);
  _trace(NULL);
  _tell(run);
  if(run->step->undone || _waiting) dt_app_reglages_end();
  if(run->step->undone) _put(run->step->photos, TRUE);
  while(_waiting)
  {
    _step_t *step = _waiting->data;
    _waiting = g_list_delete_link(_waiting, _waiting);
    _put(step->photos, step->undone);
    _step_free(step);
  }
  dt_app_refresh();
  return G_SOURCE_REMOVE;
}

static void _keep_count(const _run_t *run)
{
  // the next start tells of a paste
  if(run->copied.turned) return;
  const int done = run->step->photos->len;
  char *text = g_strdup_printf("%d/%d/%d", done + (int)run->failed->len, done, run->count);
  _trace(text);
  g_free(text);
}

/* ---- the photo that is open ---- */

gboolean dt_app_paste_open(const dt_app_copied_t *copied,
                           const dt_app_negative_seen_t *seen)
{
  // an undo lets GTK handle what waits, this may come in the middle of it
  if(dt_app_undoing()) return FALSE;
  dt_app_reglages_end();
  dt_app_photo_settings_t p;
  if(!dt_app_photo_settings_read(&p)) return FALSE;
  // without a group, what was done half a second before is undone with it
  dt_undo_start_group(darktable.undo, DT_UNDO_HISTORY);
  if(copied->turned)
  {
    if(dt_app_negative_apply(&p.negative, copied->reason, &copied->seen))
      dt_app_photo_settings_write(&p, DT_APP_NEGATIVE_BIT);
  }
  else
  {
    if(seen)
    {
      p.negative.converted = TRUE;
      p.negative.off = copied->negative.off;
      p.negative.n = dt_app_negative_for_roll(&copied->negative, seen);
      dt_app_photo_settings_write(&p, DT_APP_NEGATIVE_BIT);
      // temperature and tint are not the same sliders any more
      dt_app_photo_settings_read(&p);
    }
    dt_app_copy_onto(&copied->s, &copied->camera, copied->parts, &p.camera, &p.s);
    dt_app_session_label("Réglages collés");
    dt_app_photo_settings_write(&p, copied->parts);
  }
  dt_undo_end_group(darktable.undo);
  dt_dev_write_history(darktable.develop);
  dt_app_photo_changed();
  return TRUE;
}

/* ---- the job asks the GUI thread for each photo ---- */

typedef enum _answer_t
{
  _LATER,  // it cannot be said yet
  _GIVEN,  // the job writes it
  _LOOK,   // it is open: its scan has to be looked at first
  _DONE,   // it was open, and is written
} _answer_t;

typedef struct _call_t
{
  GMutex lock;
  GCond told;
  int users;
  gboolean over;
  const dt_app_copied_t *copied;
  dt_imgid_t imgid;
  gboolean looked;
  dt_app_negative_seen_t seen;
  _photo_t *photo;
  _answer_t answer;
} _call_t;

static void _call_free(_call_t *call)
{
  g_mutex_lock(&call->lock);
  const gboolean last = !--call->users;
  g_mutex_unlock(&call->lock);
  if(!last) return;
  g_mutex_clear(&call->lock);
  g_cond_clear(&call->told);
  g_free(call);
}

static _answer_t _write_open(_call_t *call)
{
  if(dt_app_undoing()) return _LATER;
  const dt_app_copied_t *copied = call->copied;
  if(copied->parts & DT_APP_NEGATIVE_BIT && !copied->turned && !call->looked) return _LOOK;
  dt_app_session_flush();
  dt_app_state_t before = dt_app_state_read(call->imgid);
  if(!dt_app_paste_open(copied, call->looked ? &call->seen : NULL))
  {
    dt_app_state_clear(call->imgid, &before);
    return _LATER;
  }
  dt_app_state_changed(call->imgid);
  call->photo->before = before;
  call->photo->after = dt_app_state_read(call->imgid);
  return _DONE;
}

static gboolean _called(gpointer data)
{
  _call_t *call = data;
  g_mutex_lock(&call->lock);
  // or the job has given up: the app quits
  if(call->users > 1)
  {
    if(_is_open(call->imgid))
      call->answer = _write_open(call);
    else
    {
      g_atomic_int_set(&_given, call->imgid);
      call->answer = _GIVEN;
    }
  }
  call->over = TRUE;
  g_cond_signal(&call->told);
  g_mutex_unlock(&call->lock);
  _call_free(call);
  return G_SOURCE_REMOVE;
}

// waits for the GUI thread, that may be waiting for this one to quit
static _answer_t _ask(const dt_app_copied_t *copied,
                      _photo_t *photo,
                      const dt_app_negative_seen_t *seen)
{
  _call_t *call = g_new0(_call_t, 1);
  g_mutex_init(&call->lock);
  g_cond_init(&call->told);
  call->users = 2;
  call->copied = copied;
  call->imgid = photo->imgid;
  call->photo = photo;
  call->looked = seen != NULL;
  if(seen) call->seen = *seen;
  g_idle_add_full(G_PRIORITY_DEFAULT, _called, call, NULL);
  g_mutex_lock(&call->lock);
  while(!call->over && dt_control_running())
    g_cond_wait_until(&call->told, &call->lock, g_get_monotonic_time() + 100 * G_TIME_SPAN_MILLISECOND);
  const _answer_t answer = call->answer;
  g_mutex_unlock(&call->lock);
  _call_free(call);
  return answer;
}

gboolean dt_app_shell_photo_waits(const dt_imgid_t imgid)
{
  return dt_is_valid_imgid(imgid) && g_atomic_int_get(&_given) == imgid;
}

/* ---- one photo after the other ---- */

typedef enum _end_t
{
  _WRITTEN,
  _UNREADABLE,
  _CUT,        // stopped before anything was done to it
} _end_t;

static _end_t _write(const _run_t *run,
                     _photo_t *photo,
                     gboolean *positive)
{
  const dt_imgid_t imgid = photo->imgid;
  dt_app_negative_seen_t seen;
  gboolean looked = FALSE;
  _answer_t answer;
  while((answer = _ask(&run->copied, photo, looked ? &seen : NULL)) != _GIVEN)
  {
    if(answer == _DONE)
    {
      *positive = looked && seen.positive;
      return _WRITTEN;
    }
    if(g_atomic_int_get(&run->stop) || !dt_control_running()) return _CUT;
    if(answer == _LATER)
      g_usleep(50000);
    else if(!(looked = dt_app_dev_look(imgid, &run->copied.negative, &seen)))
      return _UNREADABLE;
  }
  photo->before = dt_app_state_read(imgid);
  const gboolean written = dt_app_dev_write(imgid, &run->copied, positive);
  if(written)
  {
    dt_app_state_changed(imgid);
    photo->after = dt_app_state_read(imgid);
  }
  else
    dt_app_state_clear(imgid, &photo->before);
  g_atomic_int_set(&_given, NO_IMGID);
  return written ? _WRITTEN : _UNREADABLE;
}

static int32_t _work(dt_job_t *job)
{
  _run_t *run = dt_control_job_get_params(job);
  int seen = 0;
  for(const GList *l = run->asked; l; l = g_list_next(l))
  {
    if(g_atomic_int_get(&run->stop) || !dt_control_running()) break;
    const dt_imgid_t imgid = GPOINTER_TO_INT(l->data);
    _photo_t *photo = g_new0(_photo_t, 1);
    photo->imgid = imgid;
    gboolean positive = FALSE;
    const _end_t end = _write(run, photo, &positive);
    if(end == _WRITTEN)
    {
      run->positives += positive;
      g_ptr_array_add(run->step->photos, photo);
    }
    else
    {
      g_free(photo);
      if(end == _CUT) break;
      g_ptr_array_add(run->failed, _name(imgid));
    }
    _keep_count(run);
    dt_app_progress_set(run->message, (double)++seen / run->count);
  }
  // quitting: nothing on the GUI thread runs any more, the next start tells it
  if(dt_control_running())
    g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, _finished, run, _run_free);
  return 0;
}

static void _stop(gpointer data)
{
  if(_running) g_atomic_int_set(&_running->stop, 1);
}

// the caller has seen that nothing prevents it
static void _go(GList *photos,
                const dt_app_copied_t *copied)
{
  _run_t *run = g_new0(_run_t, 1);
  run->copied = *copied;
  run->asked = photos;
  run->count = g_list_length(photos);
  run->step = g_new0(_step_t, 1);
  run->step->users = 2;
  run->step->photos = g_ptr_array_new_with_free_func(_photo_free);
  run->failed = g_ptr_array_new_with_free_func(g_free);
  run->message = dt_app_progress_start(copied->turned ? "Conversion du négatif…"
                                                      : "Collage des réglages…", _stop, NULL);
  _running = run;
  // a group, or a second one in the same half second would be the same step
  dt_undo_start_group(darktable.undo, DT_UNDO_APP_SETTINGS);
  dt_undo_record(darktable.undo, NULL, DT_UNDO_APP_SETTINGS, run->step, _pop, _step_free);
  dt_undo_end_group(darktable.undo);
  _keep_count(run);
  dt_job_t *job = dt_control_job_create(_work, "app paste settings");
  dt_control_job_set_params(job, run, NULL);
  dt_control_add_job(DT_JOB_QUEUE_USER_BG, job);
}

// those that are open again: at once, even if a paste is running, that never
// writes the open photo itself
static void _write_left_open(void)
{
  for(GList *l = _left, *next; l; l = next)
  {
    next = g_list_next(l);
    _left_t *t = l->data;
    if(!t->copied.turned || !_is_open(t->imgid)) continue;
    if(!dt_app_paste_open(&t->copied, NULL)) return;
    dt_app_state_changed(t->imgid);
    _tell_converted(t->imgid);
    _left = g_list_delete_link(_left, l);
    g_free(t);
    dt_app_export_question_ends();
  }
}

static gboolean _try_left(gpointer data)
{
  if(!_held) _write_left_open();
  if(!_left)
  {
    _left_id = 0;
    return G_SOURCE_REMOVE;
  }
  if(_running || _held) return G_SOURCE_CONTINUE;
  _left_t *t = _left->data;
  _left = g_list_delete_link(_left, _left);
  _go(g_list_append(NULL, GINT_TO_POINTER(t->imgid)), &t->copied);
  g_free(t);
  if(_left) return G_SOURCE_CONTINUE;
  _left_id = 0;
  return G_SOURCE_REMOVE;
}

void dt_app_paste_left(const dt_imgid_t imgid,
                       const dt_app_copied_t *copied)
{
  _left_t *t = g_new0(_left_t, 1);
  t->imgid = imgid;
  t->copied = *copied;
  _left = g_list_append(_left, t);
  if(!_left_id && _try_left(NULL)) _left_id = g_timeout_add(100, _try_left, NULL);
}

void dt_app_paste_start(GList *photos,
                        const dt_app_copied_t *copied)
{
  if(_running || _held)
  {
    dt_app_toast(_held ? _held : "Un collage est déjà en cours");
    g_list_free(photos);
    return;
  }
  if(dt_app_batch_refuses())
  {
    g_list_free(photos);
    return;
  }
  _go(photos, copied);
}

void dt_app_paste_tell_interrupted(void)
{
  int seen = 0, done = 0, count = 0;
  char *path = _trace_path(), *trace = NULL;
  g_file_get_contents(path, &trace, NULL, NULL);
  g_free(path);
  if(trace && sscanf(trace, "%d/%d/%d", &seen, &done, &count) == 3 && seen < count)
  {
    char *text = g_strdup_printf
      ("Le collage des réglages a été interrompu après %d photo%s sur %d.",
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
