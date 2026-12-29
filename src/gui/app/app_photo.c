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

#include "gui/app/app_format.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_module.h"
#include "gui/app/export/export_job.h"
#include "gui/app/revue/revue_batch.h"
#include "common/collection.h"
#include "common/colorlabels.h"
#include "common/database.h"
#include "common/debug.h"
#include "common/image_cache.h"
#include "common/mipmap_cache.h"
#include "common/ratings.h"
#include "common/selection.h"
#include "common/undo.h"
#include "control/conf.h"
#include "control/control.h"
#include "develop/blend.h"
#include "develop/develop.h"
#include "develop/masks.h"
#include "dtgtk/thumbtable.h"
#include "gui/gtk.h"
#include "views/view.h"

#include <math.h>

#define MAX_FILTERS 10
#define KEPT_LABEL DT_COLORLABELS_GREEN

static struct
{
  int offset, y;        // the place in the grid when it was left
  dt_imgid_t opened;    // the photo it was left for
  gboolean remembered;
  guint restore_id, size_id;
  struct { char *name, *text; int property; } filters[MAX_FILTERS];
  int n_filters;
} _p = { .opened = NO_IMGID };

/* ---- a photo that came back ---- */

// the grid has a sign in place of the picture: darktable draws it that small
static gboolean _is_a_sign(const dt_imgid_t imgid)
{
  gboolean found = FALSE;
  for(dt_mipmap_size_t k = DT_MIPMAP_0; k <= DT_MIPMAP_LDR_MAX && !found; k++)
  {
    dt_mipmap_buffer_t buf;
    dt_mipmap_cache_get(&buf, imgid, k, DT_MIPMAP_TESTLOCK, 'r');
    found = buf.buf && buf.width <= 30 && buf.height <= 30;
    dt_mipmap_cache_release(&buf);
  }
  return found;
}

void dt_app_photo_retry(const dt_imgid_t imgid)
{
  char path[PATH_MAX] = { 0 };
  dt_image_full_path(imgid, path, sizeof(path), NULL);
  if(!g_file_test(path, G_FILE_TEST_IS_REGULAR)) return;
  const dt_image_t *image = dt_image_cache_get(imgid, 'r');
  if(!image) return;
  const gboolean failed = image->load_status != DT_IMAGEIO_OK;
  dt_image_cache_read_release(image);
  if(failed)
  {
    dt_mipmap_cache_evict_at_size(imgid, DT_MIPMAP_F);
    dt_mipmap_cache_evict_at_size(imgid, DT_MIPMAP_FULL);
    dt_mipmap_buffer_t buf;
    // this writes whether it could be read
    dt_mipmap_cache_get(&buf, imgid, DT_MIPMAP_FULL, DT_MIPMAP_BLOCKING, 'r');
    const gboolean read = buf.buf && buf.width > 0;
    dt_mipmap_cache_release(&buf);
    if(!read) return;
  }
  else if(!_is_a_sign(imgid))
    return;
  dt_mipmap_cache_remove(imgid);
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_DEVELOP_MIPMAP_UPDATED, imgid);
}

/* ---- which photo ---- */

dt_app_view_t dt_app_view(void)
{
  const dt_view_t *view = dt_view_manager_get_current_view(darktable.view_manager);
  return view && view->view(view) == DT_VIEW_DARKROOM ? DT_APP_PHOTO : DT_APP_GRID;
}

gboolean dt_app_in_darkroom(void)
{
  const dt_develop_t *dev = darktable.develop;
  return dt_app_view() == DT_APP_PHOTO && dev && !dev->gui_leaving && dev->iop
         && dt_is_valid_imgid(dev->image_storage.id);
}

// an arrow only asks for the next photo: darktable reads it a little later
static dt_imgid_t _asked_photo(void)
{
  const dt_develop_t *dev = darktable.develop;
  if(dt_app_view() == DT_APP_PHOTO && dev && dt_is_valid_imgid(dev->requested_id))
    return dev->requested_id;
  return dt_app_photo();
}

GList *dt_app_photos(void)
{
  if(dt_app_view() == DT_APP_PHOTO)
  {
    const dt_imgid_t imgid = _asked_photo();
    return dt_is_valid_imgid(imgid) ? g_list_prepend(NULL, GINT_TO_POINTER(imgid)) : NULL;
  }
  return dt_selection_get_list(darktable.selection, FALSE, TRUE);
}

dt_imgid_t dt_app_photo(void)
{
  if(dt_app_view() == DT_APP_PHOTO)
    return darktable.develop ? darktable.develop->image_storage.id : NO_IMGID;

  GList *all = dt_selection_get_list(darktable.selection, FALSE, TRUE);
  const dt_imgid_t imgid = all ? GPOINTER_TO_INT(all->data) : NO_IMGID;
  g_list_free(all);
  return imgid;
}

static dt_imgid_t _photo_at(const int row)
{
  dt_imgid_t imgid = NO_IMGID;
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT imgid FROM memory.collected_images WHERE rowid = ?1",
                              -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, row);
  if(sqlite3_step(stmt) == SQLITE_ROW) imgid = sqlite3_column_int(stmt, 0);
  sqlite3_finalize(stmt);
  return imgid;
}

static int _row_of(const dt_imgid_t imgid)
{
  int row = 0;
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT rowid FROM memory.collected_images WHERE imgid = ?1",
                              -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  if(sqlite3_step(stmt) == SQLITE_ROW) row = sqlite3_column_int(stmt, 0);
  sqlite3_finalize(stmt);
  return row;
}

/* ---- grid and photo ---- */

void dt_app_grid_remember(void)
{
  if(dt_app_view() != DT_APP_GRID) return;
  const dt_thumbtable_t *table = dt_ui_thumbtable(darktable.gui->ui);
  _p.offset = table->offset;
  _p.y = table->thumbs_area.y;
  _p.remembered = TRUE;
}

static gboolean _restore(gpointer data)
{
  _p.restore_id = 0;
  if(dt_app_view() != DT_APP_GRID) return G_SOURCE_REMOVE;

  dt_thumbtable_t *table = dt_ui_thumbtable(darktable.gui->ui);
  // the film strip shares this table and left its own place in it
  table->offset = _p.offset;
  table->thumbs_area.y = _p.y;
  dt_conf_set_int("plugins/lighttable/collect/history_pos0", _p.offset);
  dt_thumbtable_full_redraw(table, TRUE);
  if(dt_is_valid_imgid(_p.opened))
    dt_thumbtable_ensure_imgid_visibility(table, _p.opened);
  return G_SOURCE_REMOVE;
}

void dt_app_grid_restore(void)
{
  if(!_p.remembered) return;
  if(dt_is_valid_imgid(_p.opened) && _row_of(_p.opened) > 0)
    dt_selection_select_single(darktable.selection, _p.opened);
  // the table only knows its new size once it is laid out again
  if(!_p.restore_id) _p.restore_id = g_idle_add_full(GDK_PRIORITY_REDRAW - 1, _restore, NULL, NULL);
}

static void _photo_activated(gpointer instance,
                             const dt_imgid_t imgid,
                             gpointer data)
{
  dt_app_grid_remember();
}

// raised before the history of the photo that is left is written, whatever the
// way to the other one (_dev_change_image() of views/darkroom.c)
static void _photo_is_left(gpointer instance,
                           gpointer data)
{
  dt_app_canvas_settle();
}

void dt_app_open_photo(const dt_imgid_t imgid)
{
  if(!dt_is_valid_imgid(imgid)) return;
  if(dt_app_view() == DT_APP_PHOTO)
  {
    if(imgid != _asked_photo())
      DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_VIEWMANAGER_THUMBTABLE_ACTIVATE, imgid);
    return;
  }
  dt_app_grid_remember();
  dt_selection_select_single(darktable.selection, imgid);
  dt_control_set_mouse_over_id(imgid);
  dt_ctl_switch_mode_to("darkroom");
}

void dt_app_show(const dt_app_view_t view)
{
  if(view == dt_app_view()) return;
  if(view == DT_APP_PHOTO)
  {
    dt_imgid_t imgid = dt_app_photo();
    if(!dt_is_valid_imgid(imgid)) imgid = _photo_at(1);
    if(dt_is_valid_imgid(imgid))
      dt_app_open_photo(imgid);
    else
      dt_app_toast("Aucune photo à ouvrir");
    return;
  }
  dt_app_shell_set_full(FALSE);
  dt_app_shell_leave_photo();
  _p.opened = _asked_photo();
  dt_ctl_switch_mode_to("lighttable");
}

void dt_app_step_photo(const int step)
{
  const int row = _row_of(_asked_photo());
  // a photo the filter has just hidden has no row: start again at the first
  const dt_imgid_t next = _photo_at(row ? row + step : 1);
  if(!dt_is_valid_imgid(next)) return;
  if(dt_app_view() == DT_APP_PHOTO)
  {
    dt_app_open_photo(next);
    return;
  }
  dt_selection_select_single(darktable.selection, next);
  dt_thumbtable_ensure_imgid_visibility(dt_ui_thumbtable(darktable.gui->ui), next);
}

gboolean dt_app_grid_move(const int move)
{
  if(dt_app_view() != DT_APP_GRID) return FALSE;
  dt_thumbtable_t *table = dt_ui_thumbtable(darktable.gui->ui);
  const dt_imgid_t under = dt_control_get_mouse_over_id();
  // from the photo chosen, whatever way it was
  table->key_pos = dt_app_photo();
  dt_thumbtable_key_move(table, move, FALSE);
  // a click takes the photo under the pointer, that did not move
  dt_control_set_mouse_over_id(under);
  return TRUE;
}

// where the pointer is in the view, FALSE when it is not over the photo
static gboolean _pointer_on_photo(int *x,
                                  int *y)
{
  GdkRectangle shown;
  GdkWindow *view = gtk_widget_get_window(dt_ui_center(darktable.gui->ui));
  GdkSeat *seat = gdk_display_get_default_seat(gdk_display_get_default());
  return view && seat && dt_app_photo_shown(&shown)
         && gdk_device_get_window_at_position(gdk_seat_get_pointer(seat), x, y) == view
         && *x >= shown.x && *y >= shown.y
         && *x < shown.x + shown.width && *y < shown.y + shown.height;
}

// what is under the pointer stays there. From a button, the center does
void dt_app_set_detail(const gboolean detail)
{
  if(!dt_app_in_darkroom()) return;
  int x = -1, y = -1;
  if(!detail || !_pointer_on_photo(&x, &y)) x = y = -1;
  dt_dev_zoom_move(&darktable.develop->full, detail ? DT_ZOOM_1 : DT_ZOOM_FIT,
                   0.0f, 0, x, y, TRUE);
  dt_app_refresh();
}

// a module that changes the crop while it is in use can leave the photo beside
// the center of the view, with "Ajuster" still on (develop.c, _dev_zoom_move)
void dt_app_center_photo(void)
{
  static int tried_x = 0, tried_y = 0;
  GdkRectangle shown;
  if(!dt_app_shell_active() || dt_app_get_detail() || !dt_app_photo_shown(&shown)) return;
  const dt_dev_viewport_t *port = &darktable.develop->full;
  const int x = shown.x + shown.width / 2 - port->border_size - port->width / 2;
  const int y = shown.y + shown.height / 2 - port->border_size - port->height / 2;
  // once for the same shift: if it does not help, it never will
  if((abs(x) > 2 || abs(y) > 2) && (x != tried_x || y != tried_y)) dt_app_set_detail(FALSE);
  tried_x = x;
  tried_y = y;
}

gboolean dt_app_get_detail(void)
{
  if(!dt_app_in_darkroom()) return FALSE;
  dt_dev_zoom_t zoom;
  dt_dev_get_viewport_params(&darktable.develop->full, &zoom, NULL, NULL, NULL);
  return zoom != DT_ZOOM_FIT;
}

/* ---- stars and flags ---- */

int dt_app_rating(const dt_imgid_t imgid)
{
  const int rating = dt_is_valid_imgid(imgid) ? dt_ratings_get(imgid) : 0;
  return rating == DT_VIEW_REJECT ? 0 : rating;
}

static void _advance(void)
{
  if(dt_app_view() == DT_APP_PHOTO && dt_conf_get_bool("app/advance_after_rating"))
    dt_app_step_photo(1);
  dt_app_refresh();
}

void dt_app_rate(const int stars)
{
  GList *photos = dt_app_photos(), *change = NULL;
  // darktable takes a second "1" for "no star": here a digit is its rating
  for(const GList *l = photos; l; l = g_list_next(l))
    if(dt_ratings_get(GPOINTER_TO_INT(l->data)) != stars)
      change = g_list_prepend(change, l->data);
  if(change)
  {
    // a group: two notes given in a hurry are two steps
    dt_undo_start_group(darktable.undo, DT_UNDO_RATINGS);
    dt_ratings_apply_on_list(change, stars, TRUE);
    dt_undo_end_group(darktable.undo);
  }
  g_list_free(change);
  if(photos) _advance();
  g_list_free(photos);
}

dt_app_flag_t dt_app_flag_of(const dt_imgid_t imgid)
{
  if(!dt_is_valid_imgid(imgid)) return DT_APP_FLAG_NONE;
  if(dt_ratings_get(imgid) == DT_VIEW_REJECT) return DT_APP_FLAG_REJECTED;
  return dt_colorlabels_check_label(imgid, KEPT_LABEL) ? DT_APP_FLAG_KEPT : DT_APP_FLAG_NONE;
}

void dt_app_flag(const dt_app_flag_t flag)
{
  GList *photos = dt_app_photos(), *reject = NULL, *keep = NULL;
  // both darktable functions toggle: they get only the photos to be changed
  for(const GList *l = photos; l; l = g_list_next(l))
  {
    const dt_imgid_t imgid = GPOINTER_TO_INT(l->data);
    if((dt_ratings_get(imgid) == DT_VIEW_REJECT) != (flag == DT_APP_FLAG_REJECTED))
      reject = g_list_prepend(reject, l->data);
    if(dt_colorlabels_check_label(imgid, KEPT_LABEL) != (flag == DT_APP_FLAG_KEPT))
      keep = g_list_prepend(keep, l->data);
  }
  if(reject || keep)
  {
    dt_undo_start_group(darktable.undo, DT_UNDO_RATINGS);
    if(reject) dt_ratings_apply_on_list(reject, DT_VIEW_REJECT, TRUE);
    if(keep) dt_colorlabels_toggle_label_on_list(keep, KEPT_LABEL, TRUE);
    dt_undo_end_group(darktable.undo);
    dt_collection_hint_message(darktable.collection);
    GList *changed = g_list_copy(photos);
    DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_IMAGE_INFO_CHANGED, changed);
  }
  g_list_free(reject);
  g_list_free(keep);
  if(photos && flag != DT_APP_FLAG_NONE) _advance();
  g_list_free(photos);
  dt_app_refresh();
}

/* ---- undo ---- */

static uint32_t _undo_filter(void)
{
  if(dt_app_view() != DT_APP_PHOTO) return DT_UNDO_LIGHTTABLE;
  // the photo on screen is being left: its own steps are not those of the next one
  return _asked_photo() == dt_app_photo()
    ? DT_UNDO_DEVELOP : DT_UNDO_RATINGS | DT_UNDO_COLORLABELS | DT_UNDO_APP_SETTINGS;
}

// a note or a flag may belong to another photo than the one shown: say which
static void _say(const char *done,
                 const dt_undo_type_t type)
{
  const dt_imgid_t imgid = darktable.undo->last_image;
  if((type & DT_UNDO_DEVELOP & ~DT_UNDO_LIGHTTABLE) || !dt_is_valid_imgid(imgid)
     || imgid == _asked_photo())
  {
    dt_app_toast(done);
    return;
  }
  const dt_image_t *image = dt_image_cache_get(imgid, 'r');
  gchar *text = image ? g_strdup_printf("%s sur %s", done, image->filename) : g_strdup(done);
  if(image) dt_image_cache_read_release(image);
  dt_app_toast(text);
  g_free(text);
}

// some of the exported photos would have the settings, and others not. The step
// cannot refuse by itself: it has moved already
static gboolean _waits_for_export(const dt_undo_type_t type)
{
  if(!(type & (DT_UNDO_APP_SETTINGS | DT_UNDO_LT_HISTORY)) || !dt_app_export_is_running()) return FALSE;
  dt_app_batch_refuses();
  return TRUE;
}

static void _undo(void)
{
  dt_app_canvas_settle();
  dt_app_shape_cancel();
  if(!dt_app_can_undo()) return;
  const dt_undo_type_t type =
    dt_undo_next_type(darktable.undo, _undo_filter(), DT_ACTION_UNDO);
  if(_waits_for_export(type)) return;
  dt_undo_do_undo(darktable.undo, _undo_filter());
  _say("Annulé", type);
  dt_app_photo_changed();
}

static void _redo(void)
{
  dt_app_canvas_settle();
  const dt_undo_type_t type =
    dt_undo_next_type(darktable.undo, _undo_filter(), DT_ACTION_REDO);
  if(type == DT_UNDO_NONE || _waits_for_export(type)) return;
  dt_undo_do_redo(darktable.undo, _undo_filter());
  _say("Rétabli", type);
  dt_app_photo_changed();
}

// an undo lets GTK handle what waits: a second click then comes inside the
// first undo, and must be done after it
static gboolean _undoing = FALSE;

static void _one_by_one(void (*step)(void))
{
  static GQueue steps = G_QUEUE_INIT;
  g_queue_push_tail(&steps, step);
  if(_undoing) return;
  _undoing = TRUE;
  void (*next)(void);
  while((next = g_queue_pop_head(&steps))) next();
  _undoing = FALSE;
}

gboolean dt_app_undoing(void)
{
  return _undoing;
}

void dt_app_undo(void)
{
  _one_by_one(_undo);
}

void dt_app_redo(void)
{
  _one_by_one(_redo);
}

gboolean dt_app_can_undo(void)
{
  return dt_undo_next_type(darktable.undo, _undo_filter(), DT_ACTION_UNDO) != DT_UNDO_NONE;
}

gboolean dt_app_can_redo(void)
{
  return dt_undo_next_type(darktable.undo, _undo_filter(), DT_ACTION_REDO) != DT_UNDO_NONE;
}

uint64_t dt_app_history_hash(void)
{
  if(!dt_app_in_darkroom()) return 0;
  dt_develop_t *dev = darktable.develop;
  dt_hash_t hash = DT_INITHASH;
  GList *forms = NULL;
  int i = 0;
  dt_pthread_mutex_lock(&dev->history_mutex);
  for(const GList *l = dev->history; l && i < dev->history_end; l = g_list_next(l), i++)
  {
    const dt_dev_history_item_t *item = l->data;
    hash = dt_hash(hash, item->op_name, strlen(item->op_name));
    hash = dt_hash(hash, &item->enabled, sizeof(item->enabled));
    hash = dt_hash(hash, &item->iop_order, sizeof(item->iop_order));
    hash = dt_hash(hash, &item->multi_priority, sizeof(item->multi_priority));
    hash = dt_hash(hash, item->params, item->module->params_size);
    hash = dt_hash(hash, item->blend_params, sizeof(dt_develop_blend_params_t));
    if(item->forms) forms = item->forms;
  }
  // each step has a copy of all the shapes: the last one is what is used
  for(const GList *l = forms; l; l = g_list_next(l))
    hash = dt_masks_group_hash_ext(hash, l->data, forms);
  dt_pthread_mutex_unlock(&dev->history_mutex);
  return i ? hash : 0;
}

gboolean dt_app_shape_armed(void)
{
  return dt_app_in_darkroom() && darktable.develop->form_gui
         && darktable.develop->form_gui->creation;
}

gboolean dt_app_shape_cancel(void)
{
  return dt_app_shape_armed() && dt_masks_cancel_creation();
}

/* ---- order, filters, size of the grid ---- */

static int _collate(void *data,
                    const int length_a,
                    const void *a,
                    const int length_b,
                    const void *b)
{
  return dt_app_compare_names(a, length_a, b, length_b);
}

const char *dt_app_name_order(void)
{
  if(!dt_app_shell_active()) return "";
  // of this connection only: nothing of it goes in the library
  static sqlite3 *known = NULL;
  sqlite3 *db = dt_database_get(darktable.db);
  if(known != db)
  {
    if(sqlite3_create_collation(db, "app_names", SQLITE_UTF8, NULL, _collate) != SQLITE_OK) return "";
    known = db;
  }
  return " COLLATE app_names";
}

void dt_app_sort_set(const dt_app_sort_t sort)
{
  static const int by[] = { DT_COLLECTION_SORT_CUSTOM_ORDER, DT_COLLECTION_SORT_FILENAME,
                            DT_COLLECTION_SORT_RATING };
  dt_conf_set_int("plugins/lighttable/filtering/num_sort", 1);
  dt_conf_set_int("plugins/lighttable/filtering/sort0", by[sort]);
  // best notes first
  dt_conf_set_int("plugins/lighttable/filtering/sortorder0", sort == DT_APP_SORT_RATING);
  dt_collection_update_query(darktable.collection, DT_COLLECTION_CHANGE_FILTER,
                             DT_COLLECTION_PROP_UNDEF, NULL);
}

dt_app_sort_t dt_app_sort_get(void)
{
  switch(dt_conf_get_int("plugins/lighttable/filtering/sort0"))
  {
    case DT_COLLECTION_SORT_CUSTOM_ORDER: return DT_APP_SORT_ALBUM;
    case DT_COLLECTION_SORT_RATING: return DT_APP_SORT_RATING;
    default: return DT_APP_SORT_NAME;
  }
}

static void _filter_conf(const int i,
                         const int property,
                         const char *text)
{
  char key[64];
#define KEY(name) (g_snprintf(key, sizeof(key), "plugins/lighttable/filtering/" name "%d", i), key)
  dt_conf_set_int(KEY("item"), property);
  dt_conf_set_string(KEY("string"), text);
  dt_conf_set_int(KEY("mode"), 0);
  dt_conf_set_int(KEY("off"), 0);
  dt_conf_set_int(KEY("top"), 0);
#undef KEY
}

void dt_app_filter_set(const char *name,
                       const int property,
                       const char *text)
{
  int i = 0;
  while(name && i < _p.n_filters && g_strcmp0(_p.filters[i].name, name)) i++;
  if(name && i == _p.n_filters)
  {
    if(i == MAX_FILTERS || !text || !text[0]) return;
    _p.filters[i].name = g_strdup(name);
    _p.n_filters++;
  }
  if(name)
  {
    if(!g_strcmp0(_p.filters[i].text, text) && _p.filters[i].property == property) return;
    g_free(_p.filters[i].text);
    _p.filters[i].text = g_strdup(text);
    _p.filters[i].property = property;
  }

  int n = 0;
  for(int k = 0; k < _p.n_filters; k++)
    if(_p.filters[k].text && _p.filters[k].text[0])
      _filter_conf(n++, _p.filters[k].property, _p.filters[k].text);
  // darktable's own count is never 0: one empty rule filters nothing
  if(!n) _filter_conf(n++, DT_COLLECTION_PROP_FILENAME, "");
  dt_conf_set_int("plugins/lighttable/filtering/num_rules", n);
  dt_collection_update_query(darktable.collection, DT_COLLECTION_CHANGE_FILTER,
                             DT_COLLECTION_PROP_UNDEF, NULL);
}

void dt_app_show_all_photos(void)
{
  dt_conf_set_int("plugins/lighttable/collect/num_rules", 1);
  dt_conf_set_int("plugins/lighttable/collect/item0", DT_COLLECTION_PROP_FILMROLL);
  dt_conf_set_int("plugins/lighttable/collect/mode0", 0);
  dt_conf_set_string("plugins/lighttable/collect/string0", "%");
  dt_collection_update_query(darktable.collection, DT_COLLECTION_CHANGE_NEW_QUERY,
                             DT_COLLECTION_PROP_UNDEF, NULL);
  dt_app_show(DT_APP_GRID);
}

int dt_app_thumb_size_get(void)
{
  const int size = dt_conf_get_int("app/thumb_size");
  return size ? CLAMP(size, 110, 300) : 170;
}

static gboolean _apply_thumb_size(gpointer data)
{
  _p.size_id = 0;
  if(dt_app_view() != DT_APP_GRID || !dt_app_shell_active()) return G_SOURCE_REMOVE;
  const int width = gtk_widget_get_allocated_width(dt_ui_center_base(darktable.gui->ui));
  const int per_row = CLAMP(width / dt_app_thumb_size_get(), 1, DT_LIGHTTABLE_MAX_ZOOM);
  dt_thumbtable_t *table = dt_ui_thumbtable(darktable.gui->ui);
  if(width > 1 && per_row != dt_view_lighttable_get_zoom(darktable.view_manager))
    dt_view_lighttable_set_zoom(darktable.view_manager, per_row);
  // set_zoom() forgets the old value before it tells the table, that then sees
  // no change (libs/tools/lighttable.c, _lib_lighttable_set_zoom).
  // it divides by its width over the columns (thumbtable.c:1047), and has no
  // width yet when the app quits just after the grid came: it then takes the
  // zoom with its first allocation
  if(table->view_width >= per_row && table->thumbs_per_row != per_row)
    dt_thumbtable_zoom_changed(table, table->thumbs_per_row, per_row);
  return G_SOURCE_REMOVE;
}

void dt_app_thumb_size_set(const int size)
{
  dt_conf_set_int("app/thumb_size", size);
  if(!_p.size_id) _p.size_id = g_idle_add(_apply_thumb_size, NULL);
}

static void _center_allocated(GtkWidget *widget,
                              GdkRectangle *allocation,
                              gpointer data)
{
  // the size stays, the number of columns follows the panels
  if(!_p.size_id) _p.size_id = g_idle_add(_apply_thumb_size, NULL);
}

void dt_app_photo_init(void)
{
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_ACTIVE_IMAGES_CHANGE, _photo_is_left, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_VIEWMANAGER_THUMBTABLE_ACTIVATE, _photo_activated, NULL);
  g_signal_connect(dt_ui_center_base(darktable.gui->ui), "size-allocate",
                   G_CALLBACK(_center_allocated), NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
