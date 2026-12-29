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

#include "gui/app/versions/versions_hand.h"
#include "control/control.h"
#include "develop/develop.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_shell.h"

static GMutex _lock;
// the photos that jobs have, several of them may run
static GList *_given = NULL;

static gboolean _give(const dt_imgid_t imgid)
{
  g_mutex_lock(&_lock);
  const gboolean free = !g_list_find(_given, GINT_TO_POINTER(imgid));
  if(free) _given = g_list_prepend(_given, GINT_TO_POINTER(imgid));
  g_mutex_unlock(&_lock);
  return free;
}

void dt_app_hand_back(const dt_imgid_t imgid)
{
  g_mutex_lock(&_lock);
  _given = g_list_remove(_given, GINT_TO_POINTER(imgid));
  g_mutex_unlock(&_lock);
}

gboolean dt_app_shell_photo_waits(const dt_imgid_t imgid)
{
  g_mutex_lock(&_lock);
  const gboolean waits = g_list_find(_given, GINT_TO_POINTER(imgid)) != NULL;
  g_mutex_unlock(&_lock);
  return waits;
}

gboolean dt_app_hand_is_open(const dt_imgid_t imgid)
{
  return dt_app_in_darkroom() && darktable.develop->image_storage.id == imgid;
}

/* ---- the job asks the GUI thread ---- */

typedef struct _call_t
{
  GMutex lock;
  GCond told;
  gint users;
  gboolean over, left; // left: the job does not wait any more
  dt_imgid_t imgid;
  gboolean (*open)(gpointer data);
  gpointer data;
  dt_app_hand_t answer;
} _call_t;

static void _call_free(_call_t *call)
{
  if(!g_atomic_int_dec_and_test(&call->users)) return;
  g_mutex_clear(&call->lock);
  g_cond_clear(&call->told);
  g_free(call);
}

static gboolean _called(gpointer data)
{
  _call_t *call = data;
  g_mutex_lock(&call->lock);
  if(call->left)
    call->answer = DT_APP_HAND_LATER;
  else if(!dt_app_hand_is_open(call->imgid))
    call->answer = _give(call->imgid) ? DT_APP_HAND_GIVEN : DT_APP_HAND_LATER;
  // an undo lets GTK handle what waits, this may come in the middle of it
  else if(!dt_app_undoing() && call->open(call->data))
    call->answer = DT_APP_HAND_OPEN;
  call->over = TRUE;
  g_cond_signal(&call->told);
  g_mutex_unlock(&call->lock);
  _call_free(call);
  return G_SOURCE_REMOVE;
}

// nothing is opened any more, but the photo view still writes the photo it
// leaves (dt_cleanup(), before it waits for the jobs), and has none after that
static dt_app_hand_t _ask_when_quitting(const dt_imgid_t imgid)
{
  while(darktable.develop && g_atomic_int_get(&darktable.develop->image_storage.id) == imgid)
    g_usleep(10000);
  return _give(imgid) ? DT_APP_HAND_GIVEN : DT_APP_HAND_LATER;
}

dt_app_hand_t dt_app_hand_ask(const dt_imgid_t imgid,
                              gboolean (*open)(gpointer data),
                              gpointer data)
{
  if(!dt_control_running()) return _ask_when_quitting(imgid);
  _call_t *call = g_new0(_call_t, 1);
  g_mutex_init(&call->lock);
  g_cond_init(&call->told);
  call->users = 2;
  call->imgid = imgid;
  call->open = open;
  call->data = data;
  g_idle_add_full(G_PRIORITY_DEFAULT, _called, call, NULL);
  g_mutex_lock(&call->lock);
  // the GUI thread may be waiting for this one to quit
  while(!call->over && dt_control_running())
    g_cond_wait_until(&call->told, &call->lock,
                      g_get_monotonic_time() + 100 * G_TIME_SPAN_MILLISECOND);
  call->left = TRUE;
  const dt_app_hand_t answer = call->answer;
  g_mutex_unlock(&call->lock);
  _call_free(call);
  return answer;
}

dt_app_hand_t dt_app_hand_wait(const dt_imgid_t imgid,
                               gboolean (*open)(gpointer data),
                               gpointer data)
{
  dt_app_hand_t answer;
  while((answer = dt_app_hand_ask(imgid, open, data)) == DT_APP_HAND_LATER) g_usleep(50000);
  return answer;
}

/* ---- for the tests ---- */

static gint _slowly_ms = 0;

void dt_app_hand_slowly(const int ms)
{
  g_atomic_int_set(&_slowly_ms, ms);
}

void dt_app_hand_pause(void)
{
  g_usleep(1000 * g_atomic_int_get(&_slowly_ms));
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
