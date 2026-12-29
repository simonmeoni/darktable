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
#include "gui/app/revue/revue_batch.h"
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

// the photo view keeps its own copy of the settings, and writes it later
static void _reload_open(const GPtrArray *photos)
{
  if(!dt_app_in_darkroom()) return;
  for(guint i = 0; i < photos->len; i++)
    if(((_photo_t *)g_ptr_array_index(photos, i))->imgid == darktable.develop->image_storage.id)
    {
      dt_dev_reload_history_items(darktable.develop);
      DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_DEVELOP_HISTORY_INVALIDATED);
      dt_app_photo_changed();
      return;
    }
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
  dt_database_start_transaction(darktable.db);
  for(guint i = 0; i < photos->len; i++)
  {
    const _photo_t *photo = g_ptr_array_index(photos, i);
    if(!dt_image_exists(photo->imgid)) continue;
    // changed since: that work is not thrown away
    if(!dt_app_state_replace(photo->imgid, undo ? &photo->after : &photo->before,
                             undo ? &photo->before : &photo->after))
      newer++;
  }
  dt_database_release_transaction(darktable.db);
  _reload_open(photos);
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
    char *name = _name(GPOINTER_TO_INT(run->asked->data));
    g_string_printf(text, "Négatif converti : %s", name);
    dt_app_toast(text->str);
    g_free(name);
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
  if(run->step->undone)
    _put(run->step->photos, TRUE);
  else
    _reload_open(run->step->photos);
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
    photo->before = dt_app_state_read(imgid);
    gboolean positive;
    if(dt_app_dev_write(imgid, &run->copied, &positive))
    {
      run->positives += positive;
      dt_app_state_changed(imgid);
      photo->after = dt_app_state_read(imgid);
      g_ptr_array_add(run->step->photos, photo);
    }
    else
    {
      dt_app_state_clear(imgid, &photo->before);
      g_free(photo);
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

static gboolean _try_left(gpointer data)
{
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
