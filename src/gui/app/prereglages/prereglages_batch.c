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

#include "gui/app/prereglages/prereglages.h"

#include "common/atomic.h"
#include "common/file_location.h"
#include "common/image.h"
#include "common/image_cache.h"
#include "control/control.h"
#include "control/jobs.h"
#include "control/signal.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_shell.h"
#include "gui/app/prereglages/prereglages_apply.h"
#include "gui/app/prereglages/prereglages_panel.h"
#include "gui/app/revue/revue_batch.h"
#include "gui/app/versions/versions_paste.h"

#include <glib/gstdio.h>
#include <stdio.h>

/* a preset on the chosen photos of the grid */

typedef struct _batch_t
{
  dt_app_preset_t *preset;
  GList *photos;
  int total, done, failed;
  gboolean stopped;
  GString *failures;
  guint pill;
} _batch_t;

static _batch_t *_running;
static dt_atomic_int _stop;

// "photos seen/changed/asked for" while they are changed, as for a paste
static char *_trace_path(void)
{
  char dir[PATH_MAX] = { 0 };
  dt_loc_get_user_config_dir(dir, sizeof(dir));
  return g_build_filename(dir, "app-prereglage", NULL);
}

// NULL: it is over
static void _trace(const _batch_t *batch)
{
  char *path = _trace_path();
  if(batch)
  {
    char *text = g_strdup_printf("%d/%d/%d", batch->done + batch->failed, batch->done, batch->total);
    g_file_set_contents(path, text, -1, NULL);
    g_free(text);
  }
  else
    g_unlink(path);
  g_free(path);
}

static void _tell_interrupted(void)
{
  int seen = 0, done = 0, count = 0;
  char *path = _trace_path(), *trace = NULL;
  g_file_get_contents(path, &trace, NULL, NULL);
  g_free(path);
  if(trace && sscanf(trace, "%d/%d/%d", &seen, &done, &count) == 3 && seen < count)
  {
    char *text = g_strdup_printf("Le préréglage a été interrompu après %d photo%s sur %d.",
                                 done, done > 1 ? "s" : "", count);
    dt_app_message(text, TRUE, NULL, NULL, NULL);
    g_free(text);
  }
  if(trace) _trace(NULL);
  g_free(trace);
}

// messages have a place from here on
static void _started(gpointer instance,
                     gpointer old_view,
                     gpointer new_view,
                     gpointer data)
{
  static gboolean told = FALSE;
  if(!told) _tell_interrupted();
  told = TRUE;
}

static void _batch_free(_batch_t *batch)
{
  dt_app_preset_unref(batch->preset);
  g_list_free(batch->photos);
  g_string_free(batch->failures, TRUE);
  g_free(batch);
}

static gboolean _finished(gpointer data)
{
  _batch_t *batch = data;
  _running = NULL;
  _trace(NULL);
  dt_app_paste_hold(NULL, NULL);
  dt_app_progress_end(batch->pill);
  char *done = batch->done == 1 ? g_strdup_printf("Préréglage %s sur 1 photo", batch->preset->name)
    : g_strdup_printf("Préréglage %s sur %d photos", batch->preset->name, batch->done);
  if(batch->failed)
  {
    char *text = g_strdup_printf(batch->failed > 1 ? "%s ; %d n’ont pas pu être lues et n’ont pas changé"
                                 : "%s ; %d n’a pas pu être lue et n’a pas changé",
                                 done, batch->failed);
    dt_app_error(text, batch->failures->str, NULL, NULL);
    g_free(text);
  }
  else if(batch->stopped)
  {
    char *text = g_strdup_printf("%s, arrêté avant la fin", done);
    dt_app_toast(text);
    g_free(text);
  }
  else dt_app_toast(done);
  g_free(done);
  _batch_free(batch);
  dt_app_refresh();
  dt_control_queue_redraw_center();
  return G_SOURCE_REMOVE;
}

// opened while its settings were written: what is on screen is older
static gboolean _reread(gpointer data)
{
  if(dt_app_in_darkroom() && darktable.develop->image_storage.id == GPOINTER_TO_INT(data))
    dt_dev_reload_history_items(darktable.develop);
  return G_SOURCE_REMOVE;
}

static void _fail(_batch_t *batch,
                  const dt_imgid_t imgid,
                  const char *why)
{
  const dt_image_t *image = dt_image_cache_get(imgid, 'r');
  g_string_append_printf(batch->failures, "%s : %s\n", image ? image->filename : "?", why);
  if(image) dt_image_cache_read_release(image);
  batch->failed++;
}

static int32_t _run(dt_job_t *job)
{
  _batch_t *batch = *(_batch_t **)dt_control_job_get_params(job);
  dt_app_preset_run_t *run = NULL;
  int i = 0;
  for(const GList *l = batch->photos; l; l = g_list_next(l), i++)
  {
    batch->stopped = dt_atomic_get_int(&_stop) || !dt_control_running();
    if(batch->stopped) break;
    dt_app_progress_set(batch->pill, (double)i / batch->total);
    const dt_imgid_t imgid = GPOINTER_TO_INT(l->data);
    char path[PATH_MAX] = { 0 };
    dt_image_full_path(imgid, path, sizeof(path), NULL);
    if(!g_file_test(path, G_FILE_TEST_IS_REGULAR))
      _fail(batch, imgid, "original introuvable");
    else if(dt_app_preset_apply_with(&run, imgid, dt_app_preset_put, batch->preset))
    {
      batch->done++;
      g_idle_add(_reread, GINT_TO_POINTER(imgid));
    }
    else
      _fail(batch, imgid, "photo illisible");
    _trace(batch);
  }
  dt_app_preset_record(run);
  dt_app_preset_forget(run);
  // quitting: nothing on the GUI thread runs any more, the next start tells it
  if(dt_control_running()) g_idle_add(_finished, batch);
  return 0;
}

static void _ask_stop(gpointer data)
{
  dt_atomic_set_int(&_stop, TRUE);
}

static void _start(dt_app_preset_t *preset)
{
  if(_running)
  {
    dt_app_toast("Un préréglage est déjà en cours d’application");
    return;
  }
  if(dt_app_batch_refuses()) return;
  GList *photos = dt_app_photos();
  if(!photos) return;
  _batch_t *batch = g_new0(_batch_t, 1);
  batch->preset = dt_app_preset_ref(preset);
  batch->photos = photos;
  batch->total = g_list_length(photos);
  batch->failures = g_string_new(NULL);
  char *text = g_strdup_printf(batch->total > 1 ? "Préréglage %s sur %d photos…"
                               : "Préréglage %s sur %d photo…", preset->name, batch->total);
  batch->pill = dt_app_progress_start(text, _ask_stop, NULL);
  g_free(text);
  dt_atomic_set_int(&_stop, FALSE);
  _running = batch;
  _trace(batch);
  dt_app_paste_hold("Attends la fin du préréglage", "Le préréglage n’est pas fini");
  dt_job_t *job = dt_control_job_create(&_run, "app preset on photos");
  _batch_t **params = g_new(_batch_t *, 1);
  *params = batch;
  dt_control_job_set_params(job, params, g_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_BG, job);
}

/* ---- the menu ----
   a menu of the app does not scroll, and a pack has hundreds of presets */

typedef struct _choice_t
{
  GtkWidget *popover;
  dt_app_preset_t *preset;
} _choice_t;

static void _choice_free(gpointer data)
{
  _choice_t *choice = data;
  dt_app_preset_unref(choice->preset);
  g_free(choice);
}

static void _chosen(gpointer data)
{
  const _choice_t *choice = data;
  gtk_popover_popdown(GTK_POPOVER(choice->popover));
  _start(choice->preset);
}

static gboolean _destroy(gpointer popover)
{
  gtk_widget_destroy(popover);
  return G_SOURCE_REMOVE;
}

static void _closed(GtkPopover *popover,
                    gpointer data)
{
  // the click on a row comes after
  g_idle_add(_destroy, popover);
}

static void _add_title(GtkWidget *box,
                       const char *text)
{
  GtkWidget *label = gtk_label_new(text);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0);
  dt_gui_add_class(label, "app-menu-title");
  dt_gui_box_add(box, label);
}

static void _open_menu(gpointer data)
{
  GtkWidget *button = *(GtkWidget **)data;
  GtkWidget *popover = gtk_popover_new(button);
  dt_gui_add_class(popover, "app-menu");
  gtk_widget_set_name(popover, "app-preset-menu");
  GtkWidget *box = dt_gui_vbox();
  GPtrArray *list = dt_app_presets_list();
  for(guint i = 0; i < list->len; i++)
  {
    dt_app_preset_t *preset = g_ptr_array_index(list, i);
    if(!i || (preset->path && !((dt_app_preset_t *)g_ptr_array_index(list, i - 1))->path))
      _add_title(box, preset->path ? "Venus de Lightroom" : "Fournis");
    _choice_t *choice = g_new0(_choice_t, 1);
    choice->popover = popover;
    choice->preset = dt_app_preset_ref(preset);
    GtkWidget *row = dt_app_preset_row_new(preset->name, NULL, _chosen, choice);
    dt_gui_add_class(row, "app-menu-row");
    char *name = g_strdup_printf("app-preset-menu-%d", i);
    gtk_widget_set_name(row, name);
    g_free(name);
    g_object_set_data_full(G_OBJECT(row), "app-choice", choice, _choice_free);
    dt_gui_box_add(box, row);
  }
  g_ptr_array_unref(list);

  GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
  gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 420);
  gtk_container_add(GTK_CONTAINER(scroll), box);
  gtk_container_add(GTK_CONTAINER(popover), scroll);
  gtk_popover_set_position(GTK_POPOVER(popover), GTK_POS_BOTTOM);
  g_signal_connect(popover, "closed", G_CALLBACK(_closed), NULL);
  gtk_widget_show_all(scroll);
  gtk_popover_popup(GTK_POPOVER(popover));
}

GtkWidget *dt_app_preset_button_new(void)
{
  GtkWidget **self = g_new0(GtkWidget *, 1);
  GtkWidget *button = dt_app_button_new("Préréglage…", _open_menu, self);
  *self = button;
  g_object_set_data_full(G_OBJECT(button), "app-self", self, g_free);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_VIEWMANAGER_VIEW_CHANGED, _started, NULL);
  return button;
}

/* ---- by name ---- */

char **dt_app_preset_names(void)
{
  GPtrArray *list = dt_app_presets_list();
  char **names = g_new0(char *, list->len + 1);
  for(guint i = 0; i < list->len; i++)
    names[i] = g_strdup(((dt_app_preset_t *)g_ptr_array_index(list, i))->name);
  g_ptr_array_unref(list);
  return names;
}

gboolean dt_app_preset_apply_named(dt_app_preset_run_t **run,
                                   const char *name,
                                   const dt_imgid_t imgid,
                                   gboolean *done)
{
  dt_app_preset_t *preset = dt_app_presets_find(name);
  if(!preset) return FALSE;
  const gboolean applied = dt_app_preset_apply_with(run, imgid, dt_app_preset_put, preset);
  if(done) *done = applied;
  dt_app_preset_unref(preset);
  return TRUE;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
