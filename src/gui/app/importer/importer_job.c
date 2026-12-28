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

#include "gui/app/importer/importer_job.h"
#include "common/collection.h"
#include "common/file_location.h"
#include "common/film.h"
#include "common/image.h"
#include "common/metadata.h"
#include "common/tags.h"
#include "control/conf.h"
#include "control/control.h"
#include "common/atomic.h"
#include "control/jobs.h"
#include "gui/app/app_shell.h"
#include "gui/app/importer/importer_copy.h"
#include "gui/app/importer/importer_scan.h"

#include <glib/gstdio.h>

#define TELL_MS 100

typedef struct _item_t
{
  char *path;
  uint64_t size;
  uint64_t need[DT_APP_COPY_FOLDERS];
  gboolean done;
  gboolean before;     // since an earlier pass: to compare again
  char *copy;          // in the library
  char *failure;
  gboolean plain;      // see dt_app_import_state_t
} _item_t;

static struct
{
  GMutex mutex; // for state, items' failures and trouble
  dt_app_import_state_t state;
  char *trouble;
  dt_app_import_order_t *order;
  GList *items;
  GString *unsure;     // a line for each photo of state.unsure and .elsewhere
  GPtrArray *missing;  // char *, the keys of all that is not safe
  GHashTable *safe;    // char *, the keys of those that are
  GPtrArray *folders;  // char *, the keys of those read at the last look
  dt_app_preset_run_t *presets;
  void (*changed)(void);
  dt_atomic_int stop;
  gint told;           // an idle is on its way
  gint64 last_told;
  // of the running job only
  uint64_t bytes, bytes_done, bytes_now;
} _i;

/* ---- telling the GUI ---- */

static gboolean _tell_now(gpointer data)
{
  g_atomic_int_set(&_i.told, 0);
  if(_i.changed) _i.changed();
  return G_SOURCE_REMOVE;
}

static void _tell(const gboolean at_once)
{
  const gint64 now = g_get_monotonic_time();
  if(!at_once && now - _i.last_told < TELL_MS * 1000) return;
  _i.last_told = now;
  if(g_atomic_int_compare_and_exchange(&_i.told, 0, 1)) g_idle_add(_tell_now, NULL);
}

static void _progress(const double fraction,
                      gpointer data)
{
  const double done = _i.bytes_done + fraction * _i.bytes_now;
  g_mutex_lock(&_i.mutex);
  _i.state.fraction = _i.bytes ? CLAMP(done / _i.bytes, 0.0, 1.0) : 0.0;
  g_mutex_unlock(&_i.mutex);
  _tell(FALSE);
}

static gboolean _stopped(gpointer data)
{
  return dt_atomic_get_int(&_i.stop) || !dt_control_running();
}

/* ---- the library ---- */

gboolean dt_app_import_add(const char *path,
                           const char *source,
                           const char *album,
                           const char *style,
                           dt_app_preset_run_t **run,
                           gboolean *plain)
{
  if(plain) *plain = FALSE;
  // found in the library already: its settings are not to be touched
  const gboolean known = dt_is_valid_imgid(dt_image_get_id_full_path(path));

  char *folder = g_path_get_dirname(path);
  dt_film_t film;
  dt_film_init(&film);
  const dt_filmid_t filmid = dt_film_new(&film, folder);
  dt_film_cleanup(&film);
  g_free(folder);
  const dt_imgid_t imgid = dt_is_valid_filmid(filmid)
    ? dt_image_import(filmid, path, TRUE, FALSE) : NO_IMGID;
  if(!dt_is_valid_imgid(imgid)) return FALSE;

  GStatBuf st;
  if(source && !g_stat(source, &st))
  {
    char *name = g_path_get_basename(source), *copied = g_path_get_basename(path);
    char *mark = dt_app_import_mark(name, st.st_mtime);
    dt_metadata_set(imgid, "Xmp.darktable.image_id", mark, FALSE);
    if(g_strcmp0(name, copied)) dt_metadata_set(imgid, "Xmp.xmpMM.PreservedFileName", name, FALSE);
    g_free(mark);
    g_free(copied);
    g_free(name);
  }
  if(album)
  {
    char *tag = g_strconcat("albums|", album, NULL);
    guint id = 0;
    if(dt_tag_new(tag, &id)) dt_tag_attach(id, imgid, FALSE, FALSE);
    g_free(tag);
  }
  if(style && !known && !dt_app_preset_apply(run, style, imgid) && plain) *plain = TRUE;
  dt_image_synch_xmp(imgid);
  return TRUE;
}

char *dt_app_import_journal(const char *kind)
{
  char folder[PATH_MAX] = { 0 };
  dt_loc_get_user_config_dir(folder, sizeof(folder));
  char *name = g_strdup_printf("import-%s.journal", kind);
  char *path = g_build_filename(folder, name, NULL);
  g_free(name);
  return path;
}

void dt_app_import_refresh(void)
{
  dt_set_darktable_tags();
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_FILMROLLS_CHANGED);
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_TAG_CHANGED);
  dt_collection_update_query(darktable.collection, DT_COLLECTION_CHANGE_RELOAD,
                             DT_COLLECTION_PROP_UNDEF, NULL);
  dt_app_refresh();
}

static gboolean _refresh(gpointer data)
{
  dt_app_import_refresh();
  return G_SOURCE_REMOVE;
}

/* ---- what is safe, and what is not ---- */

// from the top of the card: it may be somewhere else the next time
static char *_from_top(const char *key)
{
  const char *top = _i.order->top;
  if(top && g_str_has_prefix(key, top)) key += strlen(top);
  while(key[0] == '/') key++;
  return g_strdup(key);
}

static char *_key(const char *path)
{
  const dt_app_import_order_t *order = _i.order;
  // it was not compared with a copy: this very file is in the library
  if(!order->copy) return g_strconcat("|", path, NULL);
  GStatBuf st;
  char *now = g_stat(path, &st) ? NULL : dt_app_import_key(path, st.st_size, st.st_mtime);
  const char *seen = order->seen ? g_hash_table_lookup(order->seen, path) : NULL;
  // without a date it is never taken for another one
  char *key = now ? _from_top(now) : seen ? _from_top(seen) : g_strconcat("?", path, NULL);
  g_free(now);
  return key;
}

static void _set_missing(const char *path)
{
  char *key = _key(path);
  g_mutex_lock(&_i.mutex);
  if(!_i.missing) _i.missing = g_ptr_array_new_with_free_func(g_free);
  g_ptr_array_add(_i.missing, key);
  g_mutex_unlock(&_i.mutex);
}

static void _set_missing_in(const char *folder,
                            const char *name)
{
  char *path = g_build_filename(folder, name, NULL);
  _set_missing(path);
  g_free(path);
}

static void _set_safe(char *key)
{
  g_mutex_lock(&_i.mutex);
  if(!_i.safe) _i.safe = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
  g_hash_table_add(_i.safe, key);
  g_mutex_unlock(&_i.mutex);
}

/* ---- the job ---- */

static void _set_failure(_item_t *item,
                         const char *why)
{
  char *name = g_path_get_basename(item->path);
  g_mutex_lock(&_i.mutex);
  // it was, in an earlier pass
  if(item->done) _i.state.done--;
  item->done = FALSE;
  item->failure = g_strdup_printf("%s : %s", name, why);
  _i.state.failed++;
  g_mutex_unlock(&_i.mutex);
  g_free(name);
  _set_missing(item->path);
}

static void _finish(const dt_app_import_phase_t phase,
                    const dt_app_copy_t *copy)
{
  g_mutex_lock(&_i.mutex);
  _i.state.phase = phase;
  _i.state.missing = copy ? copy->missing : 0;
  _i.state.second = copy && copy->failed_folder == 1;
  g_free(_i.trouble);
  // for a full disk the size that is missing says it all
  _i.trouble = copy && phase != DT_APP_IMPORT_FULL ? g_strdup(copy->detail) : NULL;
  g_mutex_unlock(&_i.mutex);
}

// it was copied in an earlier pass, its copies are whole now, and nobody took it
// out of the library since
static gboolean _is_as_before(const _item_t *item,
                              const char *path)
{
  return item->done && !g_strcmp0(item->copy, path)
         && dt_is_valid_imgid(dt_image_get_id_full_path(path));
}

// also for one that was copied in an earlier pass: a copy that is there is read
// and compared, one that is not good any more is made again under another name.
// FALSE: nothing more can be done for now
static gboolean _import_item(_item_t *item,
                             dt_app_copy_t *copy)
{
  const dt_app_import_order_t *order = _i.order;
  const char *path = item->path;
  if(order->copy)
  {
    const dt_app_copy_status_t status = dt_app_copy_photo(copy, item->path);
    switch(status)
    {
      case DT_APP_COPY_DONE:
        path = copy->paths[0];
        break;
      case DT_APP_COPY_UNREADABLE:
        _set_failure(item, "illisible");
        return TRUE;
      case DT_APP_COPY_DIFFERENT:
        _set_failure(item, "la copie n’est pas identique");
        return TRUE;
      case DT_APP_COPY_STOPPED:
        _finish(DT_APP_IMPORT_STOPPED, NULL);
        return FALSE;
      case DT_APP_COPY_FULL:
        _finish(DT_APP_IMPORT_FULL, copy);
        return FALSE;
      case DT_APP_COPY_SOURCE_GONE:
        _finish(DT_APP_IMPORT_SOURCE_GONE, copy);
        return FALSE;
      case DT_APP_COPY_NOT_WRITTEN:
        _finish(DT_APP_IMPORT_NOT_WRITTEN, copy);
        return FALSE;
    }
  }
  gboolean plain = item->plain;
  if(!_is_as_before(item, path)
     && !dt_app_import_add(path, order->copy ? item->path : NULL, order->album, order->style,
                           &_i.presets, &plain))
  {
    _set_failure(item, "impossible à ouvrir");
    return TRUE;
  }
  g_free(item->copy);
  item->copy = g_strdup(path);
  _set_safe(_key(item->path));
  dt_app_import_set_doubt(item->path, FALSE);
  g_mutex_lock(&_i.mutex);
  if(!item->done) _i.state.done++;
  item->done = TRUE;
  _i.state.plain += plain - item->plain;
  item->plain = plain;
  g_mutex_unlock(&_i.mutex);
  return TRUE;
}

// FALSE, and the state says why, if a folder cannot be made
static gboolean _make_folders(dt_app_copy_t *copy)
{
  const dt_app_import_order_t *order = _i.order;
  copy->root = order->source;
  copy->folders[0] = order->folder;
  copy->folders[1] = order->second_folder;
  copy->n_folders = order->second_folder ? 2 : 1;
  for(int i = 0; i < copy->n_folders; i++)
  {
    // a disk that was taken out must not be replaced by a folder of its name
    const gboolean lost = i == 1 && !g_file_test(order->second_disk, G_FILE_TEST_IS_DIR);
    if(!lost && !g_mkdir_with_parents(copy->folders[i], 0755)) continue;
    copy->failed_folder = i;
    copy->detail = g_strdup(copy->folders[i]);
    _finish(DT_APP_IMPORT_NOT_WRITTEN, copy);
    return FALSE;
  }
  return TRUE;
}

static void _add_detail(const char *name,
                        const char *why,
                        int *count)
{
  g_mutex_lock(&_i.mutex);
  if(!_i.unsure) _i.unsure = g_string_new(NULL);
  g_string_append_printf(_i.unsure, "%s : %s\n", name, why);
  (*count)++;
  g_mutex_unlock(&_i.mutex);
}

static void _set_unsure(const char *path,
                        const char *why)
{
  dt_app_import_set_doubt(path, TRUE);
  char *name = g_path_get_basename(path);
  _add_detail(name, why, &_i.state.unsure);
  g_free(name);
  _set_missing(path);
}

static uint64_t _size(const char *path)
{
  GStatBuf st;
  return g_stat(path, &st) ? 0 : st.st_size;
}

// does the library have this photo, that stays on the card because of that?
// FALSE: nothing more can be done for now
static gboolean _compare(const char *path,
                         char **originals)
{
  _i.bytes_now = _size(path);
  const dt_app_copy_status_t status =
    dt_app_copy_compare(path, originals, _stopped, _progress, NULL);
  // also for the ones that have nothing to read
  if(status == DT_APP_COPY_STOPPED || _stopped(NULL))
  {
    _finish(DT_APP_IMPORT_STOPPED, NULL);
    return FALSE;
  }
  if(status == DT_APP_COPY_UNREADABLE && dt_app_copy_is_gone(_i.order->source))
  {
    _finish(DT_APP_IMPORT_SOURCE_GONE, NULL);
    return FALSE;
  }
  gboolean there = FALSE;
  for(int i = 0; originals && originals[i]; i++) there |= !g_access(originals[i], R_OK);
  if(status == DT_APP_COPY_UNREADABLE)
    _set_unsure(path, "illisible sur la carte");
  else if(status != DT_APP_COPY_DONE)
    _set_unsure(path, there ? "le fichier de la bibliothèque n’est pas identique"
                            : "pas de copie dans la bibliothèque");
  else
    _set_safe(_key(path));
  _i.bytes_done += _i.bytes_now;
  _i.bytes_now = 0;
  _progress(0.0, NULL);
  return TRUE;
}

static gboolean _stop_scan(gpointer data)
{
  return _stopped(NULL);
}

static gboolean _was_unread(const char *name)
{
  char **unread = _i.order->unread;
  return unread && g_strv_contains((const char *const *)unread, name);
}

// a last look at the folder that was chosen, for what came there since, or at
// the rest of the card. FALSE: nothing more can be done for now
static gboolean _look_again(const gboolean rest)
{
  const dt_app_import_order_t *order = _i.order;
  const char *folder = rest ? order->whole : order->source;
  dt_app_scan_t *scan =
    dt_app_import_scan_but(folder, rest ? order->source : NULL, _stop_scan, NULL);
  for(guint i = 0; i < scan->unread->len; i++)
  {
    const char *name = g_ptr_array_index(scan->unread, i);
    if(!rest && _was_unread(name)) continue;
    _add_detail(name, "illisible", &_i.state.unread);
    _set_missing_in(folder, name);
  }
  if(!_i.folders) _i.folders = g_ptr_array_new_with_free_func(g_free);
  for(guint i = 0; i < scan->folders->len; i++)
    g_ptr_array_add(_i.folders, g_strdup(g_ptr_array_index(scan->folders, i)));
  g_mutex_lock(&_i.mutex);
  _i.state.others += rest ? scan->others : MAX(0, scan->others - order->others);
  g_mutex_unlock(&_i.mutex);

  gboolean go_on = TRUE;
  const size_t root = strlen(folder);
  for(int pass = 0; pass < 2; pass++)
    for(guint i = 0; i < scan->photos->len && go_on; i++)
    {
      const dt_app_found_t *found = g_ptr_array_index(scan->photos, i);
      if(!rest && order->seen && g_hash_table_contains(order->seen, found->path)) continue;
      const int before = dt_app_import_state().unsure;
      gboolean missing = FALSE;
      if(!found->known)
      {
        const char *name = found->path + root;
        while(name[0] == '/') name++;
        if(!pass)
        {
          _add_detail(name, "pas dans la bibliothèque", &_i.state.elsewhere);
          _set_missing(found->path);
        }
        missing = TRUE;
      }
      else if(!pass)
        _i.bytes += _size(found->path);
      else
      {
        go_on = _compare(found->path, found->originals);
        missing = dt_app_import_state().unsure > before;
      }
      if(!rest || !missing) continue;
      g_mutex_lock(&_i.mutex);
      _i.state.wide = TRUE;
      g_mutex_unlock(&_i.mutex);
    }
  dt_app_scan_free(scan);
  return go_on;
}

static gboolean _compare_known(void)
{
  const dt_app_import_order_t *order = _i.order;
  g_mutex_lock(&_i.mutex);
  _i.state.comparing = order->known || order->card;
  g_mutex_unlock(&_i.mutex);
  gboolean go_on = TRUE;
  for(const GList *l = order->known; l && go_on; l = g_list_next(l))
  {
    const dt_app_import_known_t *known = l->data;
    go_on = _compare(known->path, known->originals);
  }
  if(go_on && order->whole) go_on = _look_again(TRUE);
  if(go_on && order->card) go_on = _look_again(FALSE);
  // a look that was stopped has not seen everything
  if(go_on && _stopped(NULL))
  {
    _finish(DT_APP_IMPORT_STOPPED, NULL);
    go_on = FALSE;
  }
  if(go_on && order->card && dt_app_copy_is_gone(order->source))
  {
    _finish(DT_APP_IMPORT_SOURCE_GONE, NULL);
    go_on = FALSE;
  }
  return go_on;
}

// the new ones, or those of an earlier pass. FALSE: nothing more can be done
static gboolean _import_items(dt_app_copy_t *copy,
                              const gboolean before)
{
  for(GList *l = _i.items; l; l = g_list_next(l))
  {
    _item_t *item = l->data;
    if(item->before != before) continue;
    if(_stopped(NULL))
    {
      _finish(DT_APP_IMPORT_STOPPED, NULL);
      return FALSE;
    }
    if(before)
    {
      g_mutex_lock(&_i.mutex);
      _i.state.comparing = TRUE;
      g_mutex_unlock(&_i.mutex);
    }
    _i.bytes_now = item->size;
    if(!_import_item(item, copy)) return FALSE;
    for(int k = 0; k < copy->n_folders; k++) copy->need[k] -= item->need[k];
    _i.bytes_done += item->size;
    _i.bytes_now = 0;
    _progress(0.0, NULL);
  }
  return TRUE;
}

// all is copied and compared, as far as it can be
static void _look_back(void)
{
  const dt_app_import_order_t *order = _i.order;
  for(int i = 0; order->unread && order->unread[i]; i++)
    _set_missing_in(order->source, order->unread[i]);
  // a folder that could not be read before: only when nothing at all is left
  // on the card is it known that it has no more
  const dt_app_import_state_t state = dt_app_import_state();
  if(!order->card || state.failed || state.unsure || state.unread || state.elsewhere
     || state.others || order->left_behind)
    return;
  for(guint i = 0; _i.folders && i < _i.folders->len; i++)
    _set_safe(_from_top(g_ptr_array_index(_i.folders, i)));
}

static int32_t _run(dt_job_t *job)
{
  char *journal = dt_app_import_journal("copie");
  dt_app_copy_t copy = { .stop = _stopped, .progress = _progress, .failed_folder = -1,
                         .journal = journal };
  // without photos the card is only checked: no folder is made for that
  const gboolean copies = _i.order->copy && _i.order->paths;
  dt_app_copy_clean(&copy);
  gboolean go_on = !copies || _make_folders(&copy);

  _i.bytes = _i.bytes_done = 0;
  for(GList *l = _i.items; l && go_on; l = g_list_next(l))
  {
    _item_t *item = l->data;
    GStatBuf st;
    // for the bar only: those that stay in place all weigh the same
    item->size = _i.order->copy && !g_stat(item->path, &st) ? st.st_size : 1;
    _i.bytes += item->size;
    item->before = item->done;
    // those that stay in place have no copy to compare
    if(item->done && !_i.order->copy) _i.bytes_done += item->size;
    for(int k = 0; k < copy.n_folders; k++)
    {
      item->need[k] = dt_app_copy_bytes(item->path, copy.folders[k]);
      copy.need[k] += item->need[k];
    }
  }

  for(const GList *l = _i.order->known; l; l = g_list_next(l))
    _i.bytes += _size(((dt_app_import_known_t *)l->data)->path);

  go_on = go_on && _import_items(&copy, FALSE);
  // a photo that could not be copied keeps the card anyway
  if(go_on && copies && !dt_app_import_state().failed) go_on = _import_items(&copy, TRUE);
  dt_app_copy_clear(&copy);
  g_free(journal);
  dt_app_preset_record(_i.presets);
  if(go_on && !dt_app_import_state().failed) go_on = _compare_known();
  if(go_on)
  {
    _look_back();
    _finish(DT_APP_IMPORT_FINISHED, NULL);
  }
  if(dt_control_running()) g_idle_add(_refresh, NULL);
  _tell(TRUE);
  return 0;
}

void dt_app_import_resume(void)
{
  if(!_i.order || dt_app_import_state().phase == DT_APP_IMPORT_RUNNING) return;
  g_mutex_lock(&_i.mutex);
  for(GList *l = _i.items; l; l = g_list_next(l))
    g_clear_pointer(&((_item_t *)l->data)->failure, g_free);
  if(_i.unsure) g_string_truncate(_i.unsure, 0);
  if(_i.missing) g_ptr_array_set_size(_i.missing, 0);
  if(_i.folders) g_ptr_array_set_size(_i.folders, 0);
  if(_i.safe) g_hash_table_remove_all(_i.safe);
  _i.state.failed = 0;
  _i.state.unsure = 0;
  _i.state.elsewhere = _i.state.others = 0;
  _i.state.wide = FALSE;
  _i.state.unread = _i.order->unread ? g_strv_length(_i.order->unread) : 0;
  _i.state.comparing = FALSE;
  _i.state.missing = 0;
  _i.state.phase = DT_APP_IMPORT_RUNNING;
  g_mutex_unlock(&_i.mutex);
  dt_atomic_set_int(&_i.stop, 0);
  dt_control_add_job(DT_JOB_QUEUE_USER_BG, dt_control_job_create(&_run, "app import"));
  _tell(TRUE);
}

/* ---- the order ---- */

static void _known_free(gpointer data)
{
  dt_app_import_known_t *known = data;
  g_free(known->path);
  g_strfreev(known->originals);
  g_free(known);
}

void dt_app_import_order_free(dt_app_import_order_t *order)
{
  if(!order) return;
  g_list_free_full(order->paths, g_free);
  g_list_free_full(order->known, _known_free);
  g_strfreev(order->unread);
  g_free(order->source);
  g_free(order->whole);
  g_free(order->top);
  if(order->seen) g_hash_table_destroy(order->seen);
  g_free(order->folder);
  g_free(order->second_disk);
  g_free(order->second_folder);
  g_free(order->album);
  g_free(order->style);
  g_free(order);
}

static void _item_free(gpointer data)
{
  _item_t *item = data;
  g_free(item->path);
  g_free(item->copy);
  g_free(item->failure);
  g_free(item);
}

void dt_app_import_forget(void)
{
  if(dt_app_import_state().phase == DT_APP_IMPORT_RUNNING) return;
  g_mutex_lock(&_i.mutex);
  g_list_free_full(_i.items, _item_free);
  _i.items = NULL;
  if(_i.unsure) g_string_truncate(_i.unsure, 0);
  if(_i.missing) g_ptr_array_set_size(_i.missing, 0);
  if(_i.folders) g_ptr_array_set_size(_i.folders, 0);
  if(_i.safe) g_hash_table_remove_all(_i.safe);
  memset(&_i.state, 0, sizeof(_i.state));
  g_mutex_unlock(&_i.mutex);
  dt_app_preset_forget(_i.presets);
  _i.presets = NULL;
  dt_app_import_order_free(_i.order);
  _i.order = NULL;
}

void dt_app_import_start(dt_app_import_order_t *order,
                         void (*changed)(void))
{
  if(dt_app_import_state().phase == DT_APP_IMPORT_RUNNING)
  {
    dt_app_import_order_free(order);
    return;
  }
  dt_app_import_forget();
  _i.order = order;
  _i.changed = changed;
  for(const GList *l = order->paths; l; l = g_list_next(l))
  {
    _item_t *item = g_new0(_item_t, 1);
    item->path = g_strdup(l->data);
    _i.items = g_list_prepend(_i.items, item);
  }
  _i.items = g_list_reverse(_i.items);
  _i.state.total = g_list_length(_i.items);
  dt_app_import_resume();
}

void dt_app_import_stop(void)
{
  dt_atomic_set_int(&_i.stop, 1);
}

dt_app_import_state_t dt_app_import_state(void)
{
  g_mutex_lock(&_i.mutex);
  const dt_app_import_state_t state = _i.state;
  g_mutex_unlock(&_i.mutex);
  return state;
}

const dt_app_import_order_t *dt_app_import_order(void)
{
  return _i.order;
}

char *dt_app_import_detail(void)
{
  GString *text = g_string_new(NULL);
  g_mutex_lock(&_i.mutex);
  if(_i.trouble) g_string_append_printf(text, "%s\n", _i.trouble);
  for(const GList *l = _i.items; l; l = g_list_next(l))
    if(((_item_t *)l->data)->failure)
      g_string_append_printf(text, "%s\n", ((_item_t *)l->data)->failure);
  if(_i.unsure) g_string_append(text, _i.unsure->str);
  for(const GList *l = _i.items; l; l = g_list_next(l))
  {
    const _item_t *item = l->data;
    if(!item->plain) continue;
    char *name = g_path_get_basename(item->path);
    g_string_append_printf(text, "%s : illisible, sans le préréglage\n", name);
    g_free(name);
  }
  if(_i.state.phase == DT_APP_IMPORT_FINISHED)
    for(int i = 0; _i.order->unread && _i.order->unread[i]; i++)
      g_string_append_printf(text, "%s : illisible\n", _i.order->unread[i]);
  g_mutex_unlock(&_i.mutex);
  if(text->len) g_string_truncate(text, text->len - 1);
  return g_string_free(text, FALSE);
}

gboolean dt_app_import_is_safe(const char *key)
{
  g_mutex_lock(&_i.mutex);
  const gboolean safe = _i.safe && g_hash_table_contains(_i.safe, key);
  g_mutex_unlock(&_i.mutex);
  return safe;
}

char **dt_app_import_missing(void)
{
  g_mutex_lock(&_i.mutex);
  const guint count = _i.missing ? _i.missing->len : 0;
  char **keys = g_new0(char *, count + 1);
  for(guint i = 0; i < count; i++) keys[i] = g_strdup(g_ptr_array_index(_i.missing, i));
  g_mutex_unlock(&_i.mutex);
  return keys;
}

void dt_app_import_show(void)
{
  if(!_i.order) return;
  int property = DT_COLLECTION_PROP_FOLDERS;
  char *text = g_strconcat(_i.order->copy ? _i.order->folder : _i.order->source,
                           _i.order->copy ? "" : "*", NULL);
  if(_i.order->album)
  {
    property = DT_COLLECTION_PROP_TAG;
    g_free(text);
    text = g_strconcat("albums|", _i.order->album, NULL);
  }
  dt_conf_set_int("plugins/lighttable/collect/num_rules", 1);
  dt_conf_set_int("plugins/lighttable/collect/item0", property);
  dt_conf_set_int("plugins/lighttable/collect/mode0", 0);
  dt_conf_set_string("plugins/lighttable/collect/string0", text);
  g_free(text);
  dt_collection_update_query(darktable.collection, DT_COLLECTION_CHANGE_NEW_QUERY,
                             DT_COLLECTION_PROP_UNDEF, NULL);
  dt_app_show(DT_APP_GRID);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
