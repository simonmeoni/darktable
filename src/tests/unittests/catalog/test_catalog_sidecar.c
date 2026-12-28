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
/*
 * cmocka unit tests for control/jobs/sidecar_jobs.c: the .xmp are written
 * though the queue of the thumbnails is over its limit at the start, and whole
 * while the settings of the photo are written again.
 */
#include <stdarg.h>
#include <stddef.h>
#include <setjmp.h>
#include <cmocka.h>

#include "catalog_fixture.h"
#include "common/film.h"
#include "common/image.h"
#include "control/conf.h"
#include "control/control.h"
#include "control/jobs/sidecar_jobs.h"
#include "develop/develop.h"

#include <glib/gstdio.h>

static GMutex _mutex;
static GCond _cond;
static int _busy;
static gboolean _free;

// holds a worker until it is told
static int32_t _hold(dt_job_t *job)
{
  g_mutex_lock(&_mutex);
  _busy++;
  g_cond_broadcast(&_cond);
  while(!_free) g_cond_wait(&_cond, &_mutex);
  g_mutex_unlock(&_mutex);
  return 0;
}

static int32_t _nothing(dt_job_t *job)
{
  return 0;
}

// dt_control_shutdown() also waits for threads of the GUI that are not here
static void _stop_workers(void)
{
  dt_control_t *control = darktable.control;
  dt_pthread_mutex_lock(&control->cond_mutex);
  dt_atomic_set_int(&control->running, DT_CONTROL_STATE_DISABLED);
  pthread_cond_broadcast(&control->cond);
  dt_pthread_mutex_unlock(&control->cond_mutex);
  dt_pthread_join(control->kick_on_workers_thread);
  for(int k = 0; k < control->num_threads; k++) dt_pthread_join(control->thread[k]);
  for(int k = 0; k < DT_CTL_WORKER_RESERVED; k++) dt_pthread_join(control->thread_res[k]);
}

// what the reading of a photo does each time, for a thumbnail too: all its
// rows are taken away and put back
static gint _over;
static gpointer _write_again(gpointer data)
{
  dt_develop_t *dev = data;
  while(!g_atomic_int_get(&_over))
  {
    dt_dev_write_history_ext(dev, dev->image_storage.id);
    g_usleep(1000);
  }
  return NULL;
}

static int _modules_of(const char *xmp)
{
  gchar *text = NULL;
  int count = 0;
  if(g_file_get_contents(xmp, &text, NULL, NULL))
    for(const char *s = text; (s = strstr(s, "darktable:operation=")); s++) count++;
  g_free(text);
  return count;
}

static int _write_while_busy(const dt_imgid_t imgid,
                             const char *xmp,
                             int *modules)
{
  dt_develop_t dev;
  dt_dev_init(&dev, FALSE);
  dt_dev_load_image(&dev, imgid);
  *modules = g_list_length(dev.history);
  GThread *thread = g_thread_new("history", _write_again, &dev);
  int cut = 0;
  for(int turn = 0; turn < 10; turn++)
  {
    g_remove(xmp);
    dt_image_synch_xmp(imgid);
    for(int i = 0; i < 100 && !g_file_test(xmp, G_FILE_TEST_EXISTS); i++) g_usleep(50000);
    g_usleep(100000);
    cut += _modules_of(xmp) != *modules;
  }
  g_atomic_int_set(&_over, 1);
  g_thread_join(thread);
  dt_dev_cleanup(&dev);
  return cut;
}

static void test_full_queue(void **state)
{
  // a copy: its .xmp is written beside it
  gchar *folder = g_dir_make_tmp("dt-sidecar-test-XXXXXX", NULL);
  gchar *path = g_build_filename(folder, "a.cr2", NULL), *xmp = g_strconcat(path, ".xmp", NULL);
  gchar *source = g_build_filename(DT_TEST_IMAGES, "mire1.cr2", NULL), *data = NULL;
  gsize size = 0;
  assert_true(g_file_get_contents(source, &data, &size, NULL));
  assert_true(g_file_set_contents(path, data, size, NULL));
  g_free(data);
  g_free(source);
  dt_film_t film;
  dt_film_init(&film);
  const dt_filmid_t filmid = dt_film_new(&film, folder);
  dt_film_cleanup(&film);
  const dt_imgid_t imgid = dt_image_import(filmid, path, TRUE, FALSE);
  assert_true(dt_is_valid_imgid(imgid));
  assert_false(g_file_test(xmp, G_FILE_TEST_EXISTS));

  // the workers, that dt_init() starts with a GUI only
  dt_control_init(TRUE);
  // the fixture has it on the command line
  g_hash_table_remove(darktable.conf->override_entries, "write_sidecar_files");
  dt_conf_set_string("write_sidecar_files", "on import");
  const int workers = darktable.control->num_threads;
  for(int i = 0; i < workers; i++)
    dt_control_add_job(DT_JOB_QUEUE_USER_FG, dt_control_job_create(_hold, "hold %d", i));
  g_mutex_lock(&_mutex);
  while(_busy < workers) g_cond_wait(&_cond, &_mutex);
  g_mutex_unlock(&_mutex);

  // the thumbnails of a full grid come behind the writer, and more than the
  // queue keeps
  dt_control_sidecar_synch_start();
  for(int i = 0; i < 100; i++)
    dt_control_add_job(DT_JOB_QUEUE_SYSTEM_FG, dt_control_job_create(_nothing, "thumbnail %d", i));
  dt_image_synch_xmp(imgid);
  assert_false(g_file_test(xmp, G_FILE_TEST_EXISTS));

  g_mutex_lock(&_mutex);
  _free = TRUE;
  g_cond_broadcast(&_cond);
  g_mutex_unlock(&_mutex);
  // long: only a writer that is gone gets there
  for(int i = 0; i < 300 && !g_file_test(xmp, G_FILE_TEST_EXISTS); i++) g_usleep(100000);
  const gboolean written = g_file_test(xmp, G_FILE_TEST_EXISTS);
  int modules = 0;
  const int cut = _write_while_busy(imgid, xmp, &modules);

  _stop_workers();
  g_remove(xmp);
  g_remove(path);
  g_rmdir(folder);
  g_free(xmp);
  g_free(path);
  g_free(folder);
  assert_true(written);
  assert_true(modules > 5);
  assert_int_equal(cut, 0);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(test_full_queue),
  };
  return cmocka_run_group_tests(tests, dt_test_catalog_setup, dt_test_catalog_teardown);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
