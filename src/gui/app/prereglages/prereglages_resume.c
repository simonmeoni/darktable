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

#include "gui/app/prereglages/prereglages_resume.h"

#include "common/database.h"
#include "common/datetime.h"
#include "common/debug.h"
#include "common/film.h"
#include "common/image_cache.h"
#include "common/mipmap_cache.h"
#include "common/tags.h"
#include "develop/lightroom.h"
#include "gui/app/importer/importer_names.h"
#include "gui/app/prereglages/prereglages_apply.h"
#include "imageio/imageio_common.h"

#include <glib/gstdio.h>
#include <libxml/parser.h>
#include <math.h>
#include <string.h>

/* ---- names ---- */

char *dt_app_resume_album(const char *top,
                          const char *photo)
{
  char *folder = g_path_get_dirname(photo);
  char *root = g_path_get_basename(top);
  char *album = dt_app_import_album_name(root);
  g_free(root);
  const size_t length = strlen(top);
  const char *rest = g_str_has_prefix(folder, top) ? folder + length : "";
  char **parts = g_strsplit(rest, G_DIR_SEPARATOR_S, -1);
  for(int i = 0; parts[i]; i++)
  {
    char *part = parts[i][0] ? dt_app_import_album_name(parts[i]) : NULL;
    if(!part) continue;
    char *longer = album ? g_strconcat(album, "|", part, NULL) : g_strdup(part);
    g_free(album);
    g_free(part);
    album = longer;
  }
  g_strfreev(parts);
  g_free(folder);
  return album;
}

typedef enum _own_t
{
  _OWN_NONE = 0, // as if it were not there
  _OWN_GOOD,
  _OWN_DAMAGED,
  _OWN_FOREIGN,
} _own_t;

static void _quiet(void *data,
                   const char *text,
                   ...)
{
}

static _own_t _kind_of(const char *path)
{
  dt_app_lr_error_t error = DT_APP_LR_OK;
  gsize size = 0;
  char *text = dt_app_lr_load(path, DT_APP_LR_PHOTO_MAX, &size, &error);
  if(!text) return _OWN_DAMAGED;
  if(!size)
  {
    g_free(text);
    return _OWN_NONE;
  }
  xmlParserCtxtPtr parser = xmlNewParserCtxt();
  if(parser && parser->sax)
  {
    parser->sax->error = _quiet;
    parser->sax->warning = _quiet;
    parser->sax->serror = NULL;
  }
  xmlDocPtr doc = parser
    ? xmlCtxtReadMemory(parser, text, size, NULL, NULL,
                        XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING) : NULL;
  // one of darktable begins with its own name space
  const _own_t kind = !doc ? _OWN_DAMAGED
    : g_strstr_len(text, size, "http://darktable.sf.net/") ? _OWN_GOOD : _OWN_FOREIGN;
  if(doc) xmlFreeDoc(doc);
  if(parser) xmlFreeParserCtxt(parser);
  g_free(text);
  return kind;
}

// "a.cr2.xmp" and, for the versions, "a_01.cr2.xmp", in any case: that is how a
// Mac sees them
static GPtrArray *_own_files(const char *path)
{
  GPtrArray *files = g_ptr_array_new_with_free_func(g_free);
  char *folder = g_path_get_dirname(path), *name = g_path_get_basename(path);
  const char *dot = strrchr(name, '.');
  GDir *dir = dot ? g_dir_open(folder, 0, NULL) : NULL;
  if(dir)
  {
    char *stem = g_strndup(name, dot - name);
    char *stem_text = g_regex_escape_string(stem, -1), *end = g_regex_escape_string(dot, -1);
    char *pattern = g_strdup_printf("^%s(_[0-9]+)?%s\\.xmp$", stem_text, end);
    GRegex *regex = g_regex_new(pattern, G_REGEX_CASELESS | G_REGEX_RAW, 0, NULL);
    const char *other;
    while(regex && (other = g_dir_read_name(dir)))
      if(g_regex_match(regex, other, 0, NULL))
        g_ptr_array_add(files, g_build_filename(folder, other, NULL));
    if(regex) g_regex_unref(regex);
    g_free(pattern);
    g_free(end);
    g_free(stem_text);
    g_free(stem);
    g_dir_close(dir);
  }
  g_free(name);
  g_free(folder);
  return files;
}

const char *dt_app_resume_obstacle(const char *path)
{
  GPtrArray *files = _own_files(path);
  const char *why = NULL;
  for(guint i = 0; i < files->len && !why; i++)
  {
    const _own_t kind = _kind_of(g_ptr_array_index(files, i));
    if(kind == _OWN_FOREIGN)
      why = "un fichier .xmp d’un autre logiciel est à la place du nôtre ; rien n’a été écrit";
    else if(kind == _OWN_DAMAGED)
      why = "son fichier .xmp d’ici est abîmé ou illisible ; il est laissé tel quel, et la photo de côté";
  }
  g_ptr_array_unref(files);
  return why;
}

// the ids of a photo and of its versions, from any of them
#define VERSIONS "SELECT v.id FROM main.images AS v JOIN main.images AS o" \
                 " ON o.film_id = v.film_id AND o.filename = v.filename WHERE o.id = ?1"

/* ---- our own files that stay as they were ---- */

typedef struct _kept_t
{
  char *path, *data;
  gsize size;
  GFileInfo *info; // its date and its rights
} _kept_t;

static void _kept_free(gpointer data)
{
  _kept_t *kept = data;
  if(kept->info) g_object_unref(kept->info);
  g_free(kept->path);
  g_free(kept->data);
  g_free(kept);
}

static GFileInfo *_info(const char *path)
{
  GFile *file = g_file_new_for_path(path);
  GFileInfo *info = g_file_query_info(file, G_FILE_ATTRIBUTE_TIME_MODIFIED ","
                                      G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC ","
                                      G_FILE_ATTRIBUTE_UNIX_MODE, G_FILE_QUERY_INFO_NONE, NULL, NULL);
  g_object_unref(file);
  return info;
}

static GPtrArray *_keep_files(const char *path)
{
  GPtrArray *all = g_ptr_array_new_with_free_func(_kept_free);
  GPtrArray *files = _own_files(path);
  for(guint i = 0; i < files->len; i++)
  {
    _kept_t *kept = g_new0(_kept_t, 1);
    kept->path = g_strdup(g_ptr_array_index(files, i));
    kept->info = _info(kept->path);
    // an empty one is as none, and is to be written
    if(kept->info && g_file_get_contents(kept->path, &kept->data, &kept->size, NULL) && kept->size)
      g_ptr_array_add(all, kept);
    else
      _kept_free(kept);
  }
  g_ptr_array_unref(files);
  return all;
}

// TRUE if darktable had written it again
static gboolean _put_back(const _kept_t *kept)
{
  char *now = NULL;
  gsize size = 0;
  const gboolean read = g_file_get_contents(kept->path, &now, &size, NULL);
  const gboolean same = read && size == kept->size && !memcmp(now, kept->data, size);
  g_free(now);
  // darktable leaves the file alone if it would write the same
  if(same) return FALSE;
  // the new one takes its name in one go
  if(!g_file_set_contents(kept->path, kept->data, kept->size, NULL)) return FALSE;
  GFile *file = g_file_new_for_path(kept->path);
  g_file_set_attributes_from_info(file, kept->info, G_FILE_QUERY_INFO_NONE, NULL, NULL);
  g_object_unref(file);
  return TRUE;
}

// what a person can change in a photo, with all its versions: the .xmp that
// darktable writes after that is the good one
static char *_fingerprint(const dt_imgid_t imgid)
{
  static const char *const queries[] =
  {
    // the stars, "rejected", the place, the date
    "SELECT id, flags & 15, history_end, longitude, latitude, altitude, datetime_taken"
    " FROM main.images WHERE id IN (" VERSIONS ") ORDER BY 1",
    "SELECT imgid, color FROM main.color_labels WHERE imgid IN (" VERSIONS ") ORDER BY 1, 2",
    "SELECT imgid, key, value FROM main.meta_data WHERE imgid IN (" VERSIONS ") ORDER BY 1, 2, 3",
    "SELECT i.imgid, i.tagid FROM main.tagged_images AS i JOIN data.tags AS t ON t.id = i.tagid"
    " WHERE i.imgid IN (" VERSIONS ") AND t.name NOT LIKE 'darktable|%' ORDER BY 1, 2",
    "SELECT imgid, num, operation, enabled, hex(op_params), hex(blendop_params), multi_name"
    " FROM main.history WHERE imgid IN (" VERSIONS ") ORDER BY 1, 2",
  };
  GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA256);
  for(int i = 0; i < G_N_ELEMENTS(queries); i++)
  {
    sqlite3_stmt *stmt;
    DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db), queries[i], -1, &stmt, NULL);
    DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
    while(sqlite3_step(stmt) == SQLITE_ROW)
      for(int c = 0; c < sqlite3_column_count(stmt); c++)
      {
        const char *text = (const char *)sqlite3_column_text(stmt, c);
        g_checksum_update(sum, (const guchar *)(text ? text : ""), text ? strlen(text) + 1 : 1);
      }
    sqlite3_finalize(stmt);
    g_checksum_update(sum, (const guchar *)"|", 1);
  }
  char *print = g_strdup(g_checksum_get_string(sum));
  g_checksum_free(sum);
  return print;
}

/* ---- waiting for darktable ---- */

// put instead of the date with settings whose .xmp is still to come. NULL
// would not do: it is also that of a photo we have never written. Later than
// any file: control/crawler.c shows a window for a .xmp that is newer
#define AWAITED (G_GINT64_CONSTANT(1) << 40)
// in seconds, of a file against the library; that of control/crawler.c
#define SKEW 2

// a kill came between the settings and their .xmp, and the file is the one from
// before. Not if it was changed since: that is the work of someone
static gboolean _is_awaited(const dt_imgid_t imgid,
                            const time_t modified)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT 1 FROM main.images WHERE id = ?1 AND write_timestamp = ?2",
                              -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  DT_DEBUG_SQLITE3_BIND_INT64(stmt, 2, AWAITED);
  const gboolean awaited = sqlite3_step(stmt) == SQLITE_ROW;
  sqlite3_finalize(stmt);
  if(!awaited) return FALSE;
  const dt_image_t *image = dt_image_cache_get(imgid, 'r');
  if(!image) return FALSE;
  GDateTime *changed = dt_datetime_gtimespan_to_gdatetime(image->change_timestamp);
  dt_image_cache_read_release(image);
  const gboolean older = changed && modified <= g_date_time_to_unix(changed) + SKEW;
  if(changed) g_date_time_unref(changed);
  return older;
}

// darktable dates each .xmp it has written, and only those
static gboolean _is_written(const dt_imgid_t imgid)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT write_timestamp FROM main.images WHERE id = ?1",
                              -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  gboolean written = sqlite3_step(stmt) != SQLITE_ROW;
  if(!written)
  {
    const gint64 date = sqlite3_column_int64(stmt, 0);
    written = date > 0 && date != AWAITED;
  }
  sqlite3_finalize(stmt);
  return written;
}

static void _set_unwritten(const dt_imgid_t imgid)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "UPDATE main.images SET write_timestamp = ?2 WHERE id = ?1",
                              -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  DT_DEBUG_SQLITE3_BIND_INT64(stmt, 2, AWAITED);
  sqlite3_step(stmt);
  sqlite3_finalize(stmt);
}

// else there is nothing to wait for
static gboolean _can_write(const dt_imgid_t imgid)
{
  char path[PATH_MAX] = { 0 };
  dt_image_full_path(imgid, path, sizeof(path), NULL);
  char *folder = g_path_get_dirname(path);
  GPtrArray *files = _own_files(path);
  gboolean good = files->len || !g_access(folder, W_OK);
  for(guint i = 0; i < files->len; i++) good &= !g_access(g_ptr_array_index(files, i), W_OK);
  g_ptr_array_unref(files);
  g_free(folder);
  return good;
}

// of the writer of darktable, which sleeps for a second when it has nothing
#define QUIET 1500000
#define NO_PROGRESS 5000000

void dt_app_resume_settle(GPtrArray *photos)
{
  GPtrArray *waiting = g_ptr_array_new();
  gboolean keep = FALSE, unwritten = FALSE;
  for(guint i = 0; i < photos->len; i++)
  {
    dt_app_resumed_t *photo = g_ptr_array_index(photos, i);
    keep |= photo->kept != NULL;
    if(!photo->t && !photo->kept && !photo->rewritten) continue;
    if(_can_write(photo->imgid)) g_ptr_array_add(waiting, photo);
    else unwritten |= photo->unwritten = photo->t || photo->rewritten;
  }
  gint64 last = g_get_monotonic_time();
  while(waiting->len && g_get_monotonic_time() - last < NO_PROGRESS)
  {
    const guint before = waiting->len;
    for(guint i = waiting->len; i-- > 0;)
      if(_is_written(((dt_app_resumed_t *)g_ptr_array_index(waiting, i))->imgid))
        g_ptr_array_remove_index(waiting, i);
    if(waiting->len < before) last = g_get_monotonic_time();
    if(waiting->len) g_usleep(100000);
  }
  for(guint i = 0; i < waiting->len; i++)
  {
    dt_app_resumed_t *photo = g_ptr_array_index(waiting, i);
    photo->unwritten = photo->t || photo->rewritten;
  }
  g_ptr_array_unref(waiting);
  // it tries all the same, and what it says is to come before the end
  if(unwritten && !keep) g_usleep(QUIET);

  // a raw that joins its JPEG makes darktable write the JPEG's a second time
  for(int turn = 0; keep && turn < 5; turn++)
  {
    keep = FALSE;
    g_usleep(QUIET);
    for(guint i = 0; i < photos->len; i++)
    {
      const dt_app_resumed_t *photo = g_ptr_array_index(photos, i);
      if(!photo->kept) continue;
      // if it changes from here on, darktable writes after us
      char *print = _fingerprint(photo->imgid);
      const gboolean touched = g_strcmp0(print, photo->print) != 0;
      g_free(print);
      for(guint k = 0; !touched && k < photo->kept->len; k++)
        keep |= _put_back(g_ptr_array_index(photo->kept, k));
    }
  }
}

/* ---- the file of Lightroom ---- */

// a.jpg and a.cr2 have one a.xmp for two: it is that of the raw
static gboolean _has_raw_beside(const char *path)
{
  char *folder = g_path_get_dirname(path), *name = g_path_get_basename(path);
  const char *dot = strrchr(name, '.');
  gboolean found = FALSE;
  GDir *dir = dot && !dt_imageio_is_raw_by_extension(dot + 1) ? g_dir_open(folder, 0, NULL) : NULL;
  if(dir)
  {
    const size_t stem = dot - name;
    const char *other;
    while(!found && (other = g_dir_read_name(dir)))
    {
      const char *end = strrchr(other, '.');
      found = end && (size_t)(end - other) == stem && !strncmp(other, name, stem)
        && dt_imageio_is_raw_by_extension(end + 1);
    }
    g_dir_close(dir);
  }
  g_free(name);
  g_free(folder);
  return found;
}

static dt_app_lr_file_t *_read_settings(const char *path,
                                        const dt_imgid_t imgid,
                                        gboolean *beside,
                                        dt_app_lr_error_t *error)
{
  *beside = FALSE;
  *error = DT_APP_LR_NO_SETTINGS;
  const char *dot = strrchr(path, '.');
  char *sidecar = dt_get_lightroom_xmp(imgid);
  dt_app_lr_file_t *file = NULL;
  if(sidecar && dot)
  {
    file = dt_app_lr_read(sidecar, DT_APP_LR_PHOTO_MAX, error);
    const gboolean other = file && file->extension
      ? g_ascii_strcasecmp(file->extension, dot + 1) != 0 : _has_raw_beside(path);
    if(other || (file && file->by_darktable))
    {
      if(file) dt_app_lr_file_free(file);
      file = NULL;
      *error = DT_APP_LR_NO_SETTINGS;
    }
    *beside = file != NULL;
  }
  g_free(sidecar);
  // a damaged one is said, not replaced by older settings
  if(!file && *error == DT_APP_LR_NO_SETTINGS) file = dt_app_lr_read_inside(path, error);
  return file;
}

/* ---- the frame ---- */

static double _number(const dt_app_lr_file_t *file,
                      const char *name,
                      const double usual)
{
  const dt_app_lr_entry_t *entry = dt_app_lr_entry(file, name);
  if(!entry || entry->structure) return usual;
  const double v = g_ascii_strtod(entry->value, NULL);
  return isfinite(v) ? v : usual;
}

static void _swap(double *a,
                  double *b)
{
  const double c = *a;
  *a = *b;
  *b = c;
}

static void _flip(double *a,
                  double *b)
{
  const double c = *a;
  *a = 1.0 - *b;
  *b = 1.0 - c;
}

gboolean dt_app_resume_frame(const dt_app_lr_file_t *file,
                             const double width,
                             const double height,
                             const dt_image_orientation_t orientation,
                             dt_app_frame_t *frame)
{
  const dt_app_lr_entry_t *has = dt_app_lr_entry(file, "HasCrop");
  if(!has || g_ascii_strcasecmp(has->value, "True") || width <= 0.0 || height <= 0.0) return FALSE;
  const double left = _number(file, "CropLeft", 0.0), right = _number(file, "CropRight", 1.0);
  const double top = _number(file, "CropTop", 0.0), bottom = _number(file, "CropBottom", 1.0);
  frame->angle = CLAMP(_number(file, "CropAngle", 0.0), -45.0, 45.0);

  // the corners turn around the middle of the photo, whose sides grow
  const double a = frame->angle * M_PI / 180.0, s = sin(a), c = cos(a);
  const double x0 = (left - 0.5) * width, y0 = (top - 0.5) * height;
  const double x1 = (right - 0.5) * width, y1 = (bottom - 0.5) * height;
  const double w = width * c + height * fabs(s), h = height * c + width * fabs(s);
  frame->left = (x0 * c + y0 * s) / w + 0.5;
  frame->top = (y0 * c - x0 * s) / h + 0.5;
  frame->right = (x1 * c + y1 * s) / w + 0.5;
  frame->bottom = (y1 * c - x1 * s) / h + 0.5;

  if(orientation & ORIENTATION_FLIP_X) _flip(&frame->left, &frame->right);
  if(orientation & ORIENTATION_FLIP_Y) _flip(&frame->top, &frame->bottom);
  if(orientation & ORIENTATION_SWAP_XY)
  {
    _swap(&frame->left, &frame->top);
    _swap(&frame->right, &frame->bottom);
  }
  frame->left = CLAMP(frame->left, 0.0, 1.0);
  frame->top = CLAMP(frame->top, 0.0, 1.0);
  frame->right = CLAMP(frame->right, 0.0, 1.0);
  frame->bottom = CLAMP(frame->bottom, 0.0, 1.0);
  return frame->right - frame->left > 0.01 && frame->bottom - frame->top > 0.01;
}

static void _set(dt_iop_module_t *module,
                 const char *name,
                 const float value)
{
  float *place = module->so->get_p(module->params, name);
  if(place) *place = value;
}

static gboolean _put_frame(dt_develop_t *dev,
                           const dt_app_lr_file_t *file)
{
  dt_iop_module_t *crop = dt_iop_get_module_by_op_priority(dev->iop, "crop", 0);
  dt_iop_module_t *ashift = dt_iop_get_module_by_op_priority(dev->iop, "ashift", 0);
  dt_iop_module_t *flip = dt_iop_get_module_by_op_priority(dev->iop, "flip", 0);
  const dt_image_t *img = &dev->image_storage;
  dt_image_orientation_t orientation = dt_image_orientation(img);
  if(flip && flip->enabled)
  {
    const dt_image_orientation_t *own = flip->so->get_p(flip->params, "orientation");
    if(own && *own != ORIENTATION_NULL) orientation = *own;
  }
  dt_app_frame_t frame;
  if(!crop || !ashift
     || !dt_app_resume_frame(file, img->width - img->crop_x - img->crop_right,
                             img->height - img->crop_y - img->crop_bottom, orientation, &frame))
    return FALSE;
  if(frame.angle != 0.0)
  {
    memcpy(ashift->params, ashift->default_params, ashift->params_size);
    _set(ashift, "rotation", frame.angle);
    // the crop below does it
    int *mode = ashift->so->get_p(ashift->params, "cropmode");
    if(mode) *mode = 0;
    ashift->enabled = TRUE;
    dt_dev_add_history_item_ext(dev, ashift, FALSE, TRUE);
  }
  memcpy(crop->params, crop->default_params, crop->params_size);
  _set(crop, "cx", frame.left);
  _set(crop, "cy", frame.top);
  _set(crop, "cw", frame.right);
  _set(crop, "ch", frame.bottom);
  int *n = crop->so->get_p(crop->params, "ratio_n"), *d = crop->so->get_p(crop->params, "ratio_d");
  if(n && d) *n = *d = 0; // any shape
  crop->enabled = TRUE;
  dt_dev_add_history_item_ext(dev, crop, FALSE, TRUE);
  return TRUE;
}

/* ---- the spots ----
   darktable reads them, with much else that our translation does better or that
   would be there twice: its other steps are taken out again */

static void _run(const char *query,
                 const dt_imgid_t imgid,
                 const int num)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db), query, -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, num);
  sqlite3_step(stmt);
  sqlite3_finalize(stmt);
}

// TRUE if there are spots
static gboolean _read_spots(const dt_imgid_t imgid,
                            dt_develop_t *dev,
                            const gboolean off)
{
  if(!dt_lightroom_import(imgid, dev, TRUE)) return FALSE;
  GList *others = NULL; // the last one first
  gboolean spots = FALSE;
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT num, operation FROM main.history"
                              " WHERE imgid = ?1 AND multi_name = 'lr import'"
                              " ORDER BY num", -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  while(sqlite3_step(stmt) == SQLITE_ROW)
  {
    const char *op = (const char *)sqlite3_column_text(stmt, 1);
    if(!g_strcmp0(op, "retouch")) spots = TRUE;
    else if(g_strcmp0(op, "flip"))
      others = g_list_prepend(others, GINT_TO_POINTER(sqlite3_column_int(stmt, 0)));
  }
  sqlite3_finalize(stmt);
  for(const GList *l = others; l; l = g_list_next(l))
  {
    const int num = GPOINTER_TO_INT(l->data);
    _run("DELETE FROM main.history WHERE imgid = ?1 AND num = ?2", imgid, num);
    _run("UPDATE main.history SET num = num - 1 WHERE imgid = ?1 AND num > ?2", imgid, num);
    _run("UPDATE main.masks_history SET num = num - 1 WHERE imgid = ?1 AND num > ?2", imgid, num);
  }
  g_list_free(others);
  _run("UPDATE main.history SET multi_name = '' WHERE imgid = ?1 AND multi_name = 'lr import'"
       " AND num >= ?2", imgid, 0);
  if(off)
    _run("UPDATE main.history SET enabled = 0 WHERE imgid = ?1 AND operation = 'retouch'"
         " AND num >= ?2", imgid, 0);
  dt_image_sync_history_end(imgid);
  return spots;
}

/* ---- a photo ---- */

typedef struct _settings_t
{
  const dt_app_lr_file_t *file;
  dt_app_translation_t *t;
  gboolean beside;
} _settings_t;

static gboolean _put(const dt_imgid_t imgid,
                     gpointer data)
{
  const _settings_t *settings = data;
  dt_develop_t *dev = dt_app_develop_open(imgid);
  if(!dev) return FALSE;
  const gboolean off = dt_app_lr_is_off(settings->file, "EnableRetouch");
  gboolean spots = FALSE;
  // the spots are rows of their own: with a kill before the settings the photo
  // would be kept with nothing else. What needs a while comes before
  dt_mipmap_buffer_t buf = { 0 };
  dt_develop_t *again = NULL;
  if(settings->beside)
  {
    // held, so that it is not decoded again
    dt_mipmap_cache_get(&buf, imgid, DT_MIPMAP_FULL, DT_MIPMAP_BLOCKING, 'r');
    if(!buf.buf || !buf.width || !buf.height)
    {
      dt_mipmap_cache_release(&buf);
      dt_app_develop_close(dev);
      return FALSE;
    }
    again = dt_app_develop_prepare(imgid);
  }
  // a thumbnail of the photo has it while it waits for the others to be read:
  // not to wait for that in the transaction
  dt_lock_image(imgid);
  if(again)
  {
    dt_database_start_transaction(darktable.db);
    spots = _read_spots(imgid, dev, off);
    dt_app_develop_close(dev);
    dev = again;
    dt_app_develop_read(dev);
  }
  const gboolean framed = _put_frame(dev, settings->file);
  dt_app_translation_put(dev, settings->t, 100.0);
  if(!again) dt_database_start_transaction(darktable.db);
  dt_app_develop_write_rows(dev);
  // the .xmp written from here on is the one with the settings
  _set_unwritten(imgid);
  dt_database_release_transaction(darktable.db);
  dt_unlock_image(imgid);
  if(again) dt_mipmap_cache_release(&buf);
  dt_app_develop_close(dev);

  const dt_app_lr_entry_t *entry = dt_app_lr_entry(settings->file, "HasCrop");
  if(entry && !g_ascii_strcasecmp(entry->value, "True"))
  {
    const dt_app_lr_entry_t *angle = dt_app_lr_entry(settings->file, "CropAngle");
    char *value = angle && g_ascii_strtod(angle->value, NULL) != 0.0
      ? g_strdelimit(g_strdup_printf("%s°", angle->value), ".", ',') : g_strdup("Oui");
    dt_app_translation_say(settings->t, "Recadrage", value, framed ? DT_APP_VERDICT_NEAR : DT_APP_VERDICT_LEFT,
         framed ? "Même cadre ; à vérifier si l’objectif est corrigé" : "Cadre illisible");
    g_free(value);
  }
  static const char *const names[] = { "RetouchInfo", "RetouchAreas" };
  for(int i = 0; i < G_N_ELEMENTS(names) && !off; i++)
  {
    entry = dt_app_lr_entry(settings->file, names[i]);
    if(!entry || !entry->value[0] || entry->value[0] == '0') continue;
    if(spots)
      dt_app_translation_say(settings->t, "Taches retirées", entry->value, DT_APP_VERDICT_NEAR,
           "Ronds et traits simples repris ; l’effacement récent est à refaire");
    else
      dt_app_translation_say(settings->t, "Taches retirées", entry->value, DT_APP_VERDICT_LEFT,
           "À refaire avec l’outil Retouche");
    break;
  }
  return TRUE;
}

// darktable would read them by itself the first time the photo is opened, and
// change what was put here
static void _set_read(const dt_imgid_t imgid)
{
  dt_image_t *image = dt_image_cache_get(imgid, 'w');
  if(!image) return;
  image->flags |= DT_IMAGE_FOREIGN_XMP_APPLIED;
  dt_image_cache_write_release(image, DT_IMAGE_CACHE_SAFE);
}

static GList *_versions(const dt_imgid_t imgid)
{
  GList *ids = NULL;
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db), VERSIONS, -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  while(sqlite3_step(stmt) == SQLITE_ROW)
    ids = g_list_prepend(ids, GINT_TO_POINTER(sqlite3_column_int(stmt, 0)));
  sqlite3_finalize(stmt);
  return ids;
}

// even all undone
static gboolean _has_rows(const dt_imgid_t imgid)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT 1 FROM main.history WHERE imgid IN (" VERSIONS ")",
                              -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  const gboolean some = sqlite3_step(stmt) == SQLITE_ROW;
  sqlite3_finalize(stmt);
  return some;
}

static gboolean _has_history(const dt_imgid_t imgid)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT 1 FROM main.history AS h JOIN main.images AS i ON i.id = h.imgid"
                              " WHERE h.imgid = ?1 AND h.num < i.history_end", -1, &stmt, NULL);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  const gboolean some = sqlite3_step(stmt) == SQLITE_ROW;
  sqlite3_finalize(stmt);
  return some;
}

// the photo or a version of it; not those that darktable gives to any photo
// it opens
static gboolean _has_own_settings(const dt_imgid_t imgid)
{
  GList *ids = _versions(imgid);
  gboolean some = FALSE;
  for(const GList *l = ids; l && !some; l = g_list_next(l))
    some = _has_history(GPOINTER_TO_INT(l->data)) && dt_image_altered(GPOINTER_TO_INT(l->data));
  g_list_free(ids);
  return some;
}

static void _keep_not(GPtrArray *own,
                      const char *path)
{
  for(guint i = own ? own->len : 0; i-- > 0;)
    if(!g_strcmp0(((_kept_t *)g_ptr_array_index(own, i))->path, path)) g_ptr_array_remove_index(own, i);
}

// a kill may come between the settings in the library and their .xmp. TRUE if
// one is asked for: it is not in own any more, which is put back
static gboolean _repair(const dt_imgid_t imgid,
                        GPtrArray *own)
{
  if(dt_image_get_xmp_mode() == DT_WRITE_XMP_NEVER) return FALSE;
  gboolean asked = FALSE;
  GList *ids = _versions(imgid);
  for(const GList *l = ids; l; l = g_list_next(l))
  {
    const dt_imgid_t id = GPOINTER_TO_INT(l->data);
    char path[PATH_MAX] = { 0 };
    dt_image_full_path(id, path, sizeof(path), NULL);
    dt_image_path_append_version(id, path, sizeof(path));
    g_strlcat(path, ".xmp", sizeof(path));
    GStatBuf info;
    const gboolean there = !g_stat(path, &info) && info.st_size;
    if((there && !_is_awaited(id, info.st_mtime)) || !_has_history(id)) continue;
    _keep_not(own, path);
    _set_unwritten(id);
    dt_image_synch_xmp(id);
    asked = TRUE;
  }
  g_list_free(ids);
  return asked;
}

// the import reads the photo and its .xmp between its rows. With their bytes in
// the memory of the system, a slow disk does not hold the transaction. The raw
// is read whole for its thumbnail in any case
static void _read_ahead(const char *path)
{
  const char *dot = strrchr(path, '.');
  char *beside = g_strdup_printf("%.*s.xmp", dot ? (int)(dot - path) : (int)strlen(path), path);
  const char *const files[] = { path, beside };
  const size_t size = 1 << 20;
  char *bytes = g_malloc(size);
  for(int i = 0; i < G_N_ELEMENTS(files); i++)
  {
    FILE *file = g_fopen(files[i], "rb");
    if(!file) continue;
    while(fread(bytes, 1, size, file) == size);
    fclose(file);
  }
  g_free(bytes);
  g_free(beside);
}

// not dt_app_import_add(), that has the .xmp written again in any case
static dt_imgid_t _add(const char *path,
                       const char *album)
{
  dt_imgid_t imgid = dt_image_get_id_full_path(path);
  if(!dt_is_valid_imgid(imgid))
  {
    char *folder = g_path_get_dirname(path);
    dt_film_t film;
    dt_film_init(&film);
    const dt_filmid_t filmid = dt_film_new(&film, folder);
    dt_film_cleanup(&film);
    g_free(folder);
    if(dt_is_valid_filmid(filmid))
    {
      _read_ahead(path);
      // cut in the middle it would stay without its camera and its lens
      dt_database_start_transaction(darktable.db);
      imgid = dt_image_import(filmid, path, TRUE, FALSE);
      dt_database_release_transaction(darktable.db);
    }
  }
  if(!dt_is_valid_imgid(imgid) || !album) return imgid;
  char *tag = g_strconcat("albums|", album, NULL);
  guint id = 0;
  if(dt_tag_new(tag, &id)) dt_tag_attach(id, imgid, FALSE, FALSE);
  g_free(tag);
  return imgid;
}

static gboolean _is(const dt_app_lr_file_t *file,
                    const char *name,
                    const char *value)
{
  const dt_app_lr_entry_t *entry = dt_app_lr_entry(file, name);
  return entry && !g_ascii_strcasecmp(entry->value, value);
}

dt_app_resumed_t *dt_app_resume_photo(const char *path,
                                      const char *album,
                                      dt_app_preset_run_t **run)
{
  dt_app_resumed_t *resumed = g_new0(dt_app_resumed_t, 1);
  resumed->name = g_filename_display_basename(path);
  resumed->why = dt_app_resume_obstacle(path);
  if(resumed->why)
  {
    resumed->status = DT_APP_RESUME_REFUSED;
    return resumed;
  }
  const gboolean known = dt_is_valid_imgid(dt_image_get_id_full_path(path));
  GPtrArray *own = known ? NULL : _keep_files(path);
  char *beside = g_strconcat(path, ".xmp", NULL);
  GStatBuf info;
  const gboolean empty = !known && !g_stat(beside, &info) && !info.st_size;
  g_free(beside);
  const dt_imgid_t imgid = resumed->imgid = _add(path, album);
  if(!dt_is_valid_imgid(imgid))
  {
    if(own) g_ptr_array_unref(own);
    resumed->status = DT_APP_RESUME_REFUSED;
    resumed->why = "impossible à ouvrir";
    return resumed;
  }
  gboolean lost = FALSE;
  for(guint i = 0; own && i < own->len; i++)
  {
    const _kept_t *kept = g_ptr_array_index(own, i);
    // good for us, and not for darktable
    lost |= !!g_strstr_len(kept->data, kept->size, "darktable:operation=");
  }
  const gboolean altered = _has_own_settings(imgid);
  lost &= !altered && !_has_rows(imgid);
  if(altered || lost)
  {
    resumed->status = altered ? DT_APP_RESUME_KNOWN : DT_APP_RESUME_NO_SETTINGS_READ;
    resumed->why = altered ? "déjà réglée ici, ses réglages sont gardés"
      : "les réglages de son fichier .xmp d’ici n’ont pas pu être lus ; il est laissé tel quel";
    resumed->rewritten = altered && _repair(imgid, own);
    if(own && own->len)
    {
      resumed->kept = own;
      resumed->print = _fingerprint(imgid);
    }
    else if(own)
      g_ptr_array_unref(own);
    return resumed;
  }
  if(own) g_ptr_array_unref(own);
  // darktable took the empty one for its own, and did not look for the stars
  // and the words of Lightroom
  if(empty) dt_lightroom_import(imgid, NULL, TRUE);
  _set_read(imgid);

  _settings_t settings = { 0 };
  dt_app_lr_error_t error = DT_APP_LR_OK;
  dt_app_lr_file_t *file = _read_settings(path, imgid, &settings.beside, &error);
  if(file && (_is(file, "AlreadyApplied", "True") || _is(file, "HasSettings", "False")))
  {
    const gboolean applied = _is(file, "AlreadyApplied", "True");
    resumed->status = applied ? DT_APP_RESUME_APPLIED : DT_APP_RESUME_PLAIN;
    resumed->why = applied ? "réglages déjà appliqués dans le fichier, rien à ajouter"
      : "aucun réglage de Lightroom";
    dt_app_lr_file_free(file);
    return resumed;
  }
  if(!file)
  {
    const char *dot = strrchr(path, '.');
    // Lightroom writes nothing in a raw, but for the DNG
    if(error == DT_APP_LR_NOT_LOOKED && dt_imageio_is_raw_by_extension(dot + 1))
      error = DT_APP_LR_NO_SETTINGS;
    resumed->status = error == DT_APP_LR_NO_SETTINGS || error == DT_APP_LR_EMPTY
      ? DT_APP_RESUME_PLAIN
      : error == DT_APP_LR_NOT_LOOKED ? DT_APP_RESUME_NOT_LOOKED : DT_APP_RESUME_NO_SETTINGS_READ;
    resumed->why = resumed->status == DT_APP_RESUME_PLAIN ? "aucun réglage de Lightroom"
      : resumed->status == DT_APP_RESUME_NOT_LOOKED ? dt_app_lr_error_text(error)
      : "réglages de Lightroom illisibles";
    return resumed;
  }
  settings.file = file;
  settings.t = dt_app_lr_translate(file, TRUE);
  if(dt_app_preset_apply_with(run, imgid, _put, NULL, &settings))
    resumed->t = settings.t;
  else
  {
    dt_app_translation_free(settings.t);
    resumed->status = DT_APP_RESUME_NO_SETTINGS_READ;
    resumed->why = "photo illisible, réglages non repris";
  }
  dt_app_lr_file_free(file);
  return resumed;
}

void dt_app_resumed_free(gpointer data)
{
  dt_app_resumed_t *resumed = data;
  if(!resumed) return;
  g_free(resumed->name);
  if(resumed->t) dt_app_translation_free(resumed->t);
  if(resumed->kept) g_ptr_array_unref(resumed->kept);
  g_free(resumed->print);
  g_free(resumed);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
