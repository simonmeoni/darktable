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

#include "gui/app/importer/importer_tether.h"
#include "common/darktable.h"

#ifdef HAVE_GPHOTO2

#include "common/camera_control.h"
#include "control/control.h"
#include "control/jobs.h"
#include "gui/app/importer/importer_copy.h"

static struct
{
  gboolean running;
  gint received, single;
  dt_app_import_order_t *order; // not changed while it runs
  GList *old;                   // orders whose last photos may still be added
  void (*changed)(void);
} _t;

GList *dt_app_tether_cameras(void)
{
  GList *models = NULL;
  dt_camctl_t *camctl = (dt_camctl_t *)darktable.camctl;
  // held during a capture: the camera in use is the only one then
  if(!camctl || _t.running || dt_pthread_mutex_trylock(&camctl->lock)) return NULL;
  for(const GList *l = camctl->cameras; l; l = g_list_next(l))
  {
    const dt_camera_t *camera = l->data;
    if(camera->can_tether) models = g_list_append(models, g_strdup(camera->model));
  }
  dt_pthread_mutex_unlock(&camctl->lock);
  return models;
}

/* the functions below are called by the thread of the camera */

static const char *_folder(const dt_camera_t *camera,
                           const dt_image_basic_exif_t *exif,
                           void *data)
{
  return _t.order->folder;
}

static const char *_name(const dt_camera_t *camera,
                         const char *filename,
                         const dt_image_basic_exif_t *exif,
                         void *data)
{
  // camera_control.c writes over a file of that name: give a free one
  const char *dot = strrchr(filename, '.');
  const int stem = dot ? dot - filename : (int)strlen(filename);
  char *name = g_strdup(filename);
  for(int i = 1;; i++)
  {
    char *path = g_build_filename(_t.order->folder, name, NULL);
    char *sidecar = g_strconcat(path, ".xmp", NULL);
    const gboolean taken = g_file_test(path, G_FILE_TEST_EXISTS)
                           || g_file_test(path, G_FILE_TEST_IS_SYMLINK)
                           || g_file_test(sidecar, G_FILE_TEST_EXISTS);
    g_free(sidecar);
    g_free(path);
    if(!taken) return name;
    g_free(name);
    name = g_strdup_printf("%.*s_%d%s", stem, filename, i, dot ? dot : "");
  }
}

typedef struct _photo_t
{
  char *path;
  const dt_app_import_order_t *order;
} _photo_t;

static void _photo_free(gpointer data)
{
  _photo_t *photo = data;
  g_free(photo->path);
  g_free(photo);
}

static gboolean _added(gpointer data)
{
  dt_app_import_refresh();
  if(_t.changed) _t.changed();
  return G_SOURCE_REMOVE;
}

static int32_t _add(dt_job_t *job)
{
  const _photo_t *photo = dt_control_job_get_params(job);
  const dt_app_import_order_t *order = photo->order;
  if(order->second_folder)
  {
    char *journal = dt_app_import_journal("capture");
    dt_app_copy_t copy = { .root = order->folder, .folders = { order->second_folder },
                           .n_folders = 1, .failed_folder = -1, .journal = journal };
    // a disk that was taken out must not be replaced by a folder of its name
    const gboolean there = g_file_test(order->second_disk, G_FILE_TEST_IS_DIR)
                           && !g_mkdir_with_parents(order->second_folder, 0755);
    if(there) dt_app_copy_clean(&copy);
    if(there) copy.need[0] = dt_app_copy_bytes(photo->path, order->second_folder);
    if(!there || dt_app_copy_photo(&copy, photo->path) != DT_APP_COPY_DONE)
      g_atomic_int_inc(&_t.single);
    dt_app_copy_clear(&copy);
    g_free(journal);
  }
  dt_app_preset_run_t *presets = NULL;
  if(dt_app_import_add(photo->path, photo->path, order->album, order->style, &presets, NULL))
    g_atomic_int_inc(&_t.received);
  // here each photo is a step of its own
  dt_app_preset_record(presets);
  dt_app_preset_forget(presets);
  g_idle_add(_added, NULL);
  return 0;
}

static void _downloaded(const dt_camera_t *camera,
                        const char *in_path,
                        const char *in_filename,
                        const char *filename,
                        void *data)
{
  _photo_t *photo = g_new0(_photo_t, 1);
  photo->path = g_strdup(filename);
  photo->order = _t.order;
  dt_job_t *job = dt_control_job_create(&_add, "app capture");
  dt_control_job_set_params(job, photo, _photo_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_BG, job);
}

static gboolean _lost_now(gpointer data)
{
  dt_app_tether_stop();
  return G_SOURCE_REMOVE;
}

static void _lost(const dt_camera_t *camera,
                  void *data)
{
  // not from here: the list of listeners is locked
  g_idle_add(_lost_now, NULL);
}

static dt_camctl_listener_t _listener =
{
  .request_image_path = _folder,
  .request_image_filename = _name,
  .image_downloaded = _downloaded,
  .camera_disconnected = _lost,
};

/* the GUI thread again */

gboolean dt_app_tether_start(const char *model,
                             dt_app_import_order_t *order,
                             void (*changed)(void))
{
  dt_camctl_t *camctl = (dt_camctl_t *)darktable.camctl;
  const dt_camera_t *camera = NULL;
  for(const GList *l = camctl && !_t.running ? camctl->cameras : NULL; l; l = g_list_next(l))
    if(!g_strcmp0(((dt_camera_t *)l->data)->model, model)) camera = l->data;
  if(!camera || g_mkdir_with_parents(order->folder, 0755))
  {
    dt_app_import_order_free(order);
    return FALSE;
  }
  // photos of the last capture may still be on their way
  if(_t.order) _t.old = g_list_prepend(_t.old, _t.order);
  _t.order = order;
  _t.changed = changed;
  g_atomic_int_set(&_t.received, 0);
  g_atomic_int_set(&_t.single, 0);
  dt_camctl_register_listener(camctl, &_listener);
  dt_camctl_select_camera(camctl, camera);
  dt_camctl_tether_mode(camctl, camera, TRUE);
  _t.running = camera->is_tethering;
  if(!_t.running) dt_camctl_unregister_listener(camctl, &_listener);
  return _t.running;
}

void dt_app_tether_stop(void)
{
  if(!_t.running) return;
  _t.running = FALSE;
  dt_camctl_tether_mode(darktable.camctl, NULL, FALSE);
  dt_camctl_unregister_listener(darktable.camctl, &_listener);
  if(_t.changed) _t.changed();
}

gboolean dt_app_tether_running(void)
{
  return _t.running;
}

int dt_app_tether_received(void)
{
  return g_atomic_int_get(&_t.received);
}

int dt_app_tether_single(void)
{
  return g_atomic_int_get(&_t.single);
}

#else

GList *dt_app_tether_cameras(void)
{
  return NULL;
}

gboolean dt_app_tether_start(const char *model,
                             dt_app_import_order_t *order,
                             void (*changed)(void))
{
  dt_app_import_order_free(order);
  return FALSE;
}

void dt_app_tether_stop(void)
{
}

gboolean dt_app_tether_running(void)
{
  return FALSE;
}

int dt_app_tether_received(void)
{
  return 0;
}

int dt_app_tether_single(void)
{
  return 0;
}

#endif


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
