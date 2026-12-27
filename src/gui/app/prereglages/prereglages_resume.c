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
#include "common/debug.h"
#include "common/image_cache.h"
#include "develop/lightroom.h"
#include "gui/app/importer/importer_job.h"
#include "gui/app/importer/importer_names.h"
#include "gui/app/prereglages/prereglages_apply.h"
#include "imageio/imageio_common.h"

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

// one of darktable begins with its own name space
static gboolean _is_foreign(const char *path)
{
  dt_app_lr_error_t error = DT_APP_LR_OK;
  gsize size = 0;
  char *text = dt_app_lr_load(path, DT_APP_LR_PHOTO_MAX, &size, &error);
  const gboolean ours = text && g_strstr_len(text, size, "http://darktable.sf.net/");
  g_free(text);
  return !ours;
}

gboolean dt_app_resume_is_taken(const char *path)
{
  char *folder = g_path_get_dirname(path), *name = g_path_get_basename(path);
  const char *dot = strrchr(name, '.');
  GDir *dir = dot ? g_dir_open(folder, 0, NULL) : NULL;
  gboolean taken = FALSE;
  if(dir)
  {
    // "a.cr2.xmp" and, for the versions, "a_01.cr2.xmp", in any case: that is
    // how a Mac sees them
    char *stem = g_strndup(name, dot - name);
    char *stem_text = g_regex_escape_string(stem, -1), *end = g_regex_escape_string(dot, -1);
    char *pattern = g_strdup_printf("^%s(_[0-9]+)?%s\\.xmp$", stem_text, end);
    GRegex *regex = g_regex_new(pattern, G_REGEX_CASELESS | G_REGEX_RAW, 0, NULL);
    const char *other;
    while(regex && !taken && (other = g_dir_read_name(dir)))
      if(g_regex_match(regex, other, 0, NULL))
      {
        char *full = g_build_filename(folder, other, NULL);
        taken = _is_foreign(full);
        g_free(full);
      }
    if(regex) g_regex_unref(regex);
    g_free(pattern);
    g_free(end);
    g_free(stem_text);
    g_free(stem);
    g_dir_close(dir);
  }
  g_free(name);
  g_free(folder);
  return taken;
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
                            dt_develop_t *dev)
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

static void _say(dt_app_translation_t *t,
                 const char *label,
                 const char *value,
                 const dt_app_verdict_t verdict,
                 const char *why)
{
  dt_app_report_line_t *line = g_new0(dt_app_report_line_t, 1);
  line->label = g_strdup(label);
  line->value = g_strdup(value);
  line->verdict = verdict;
  line->why = why;
  g_ptr_array_add(t->lines, line);
}

static gboolean _put(const dt_imgid_t imgid,
                     gpointer data)
{
  const _settings_t *settings = data;
  dt_develop_t *dev = dt_app_develop_open(imgid);
  if(!dev) return FALSE;
  gboolean spots = FALSE;
  if(settings->beside)
  {
    spots = _read_spots(imgid, dev);
    dt_app_develop_close(dev);
    dev = dt_app_develop_open(imgid);
    if(!dev) return TRUE;
  }
  const gboolean framed = _put_frame(dev, settings->file);
  dt_app_translation_put(dev, settings->t, 100.0);
  dt_app_develop_write(dev);
  dt_app_develop_close(dev);

  const dt_app_lr_entry_t *entry = dt_app_lr_entry(settings->file, "HasCrop");
  if(entry && !g_ascii_strcasecmp(entry->value, "True"))
  {
    const dt_app_lr_entry_t *angle = dt_app_lr_entry(settings->file, "CropAngle");
    char *value = angle && g_ascii_strtod(angle->value, NULL) != 0.0
      ? g_strdup_printf("%s°", angle->value) : g_strdup("Oui");
    _say(settings->t, "Recadrage", value, framed ? DT_APP_VERDICT_NEAR : DT_APP_VERDICT_LEFT,
         framed ? "Même cadre ; à vérifier si l’objectif est corrigé" : "Cadre illisible");
    g_free(value);
  }
  static const char *const names[] = { "RetouchInfo", "RetouchAreas" };
  for(int i = 0; i < G_N_ELEMENTS(names); i++)
  {
    entry = dt_app_lr_entry(settings->file, names[i]);
    if(!entry || !entry->value[0] || entry->value[0] == '0') continue;
    if(spots)
      _say(settings->t, "Taches retirées", entry->value, DT_APP_VERDICT_NEAR,
           "Ronds et traits simples repris ; l’effacement récent est à refaire");
    else
      _say(settings->t, "Taches retirées", entry->value, DT_APP_VERDICT_LEFT,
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

dt_app_resumed_t *dt_app_resume_photo(const char *path,
                                      const char *album,
                                      dt_app_preset_run_t **run)
{
  dt_app_resumed_t *resumed = g_new0(dt_app_resumed_t, 1);
  resumed->name = g_filename_display_basename(path);
  if(dt_app_resume_is_taken(path))
  {
    resumed->status = DT_APP_RESUME_REFUSED;
    resumed->why = "un fichier .xmp d’un autre logiciel est à la place du nôtre ; rien n’a été écrit";
    return resumed;
  }
  const gboolean known = dt_is_valid_imgid(dt_image_get_id_full_path(path));
  if(!dt_app_import_add(path, NULL, album, NULL, NULL))
  {
    resumed->status = DT_APP_RESUME_REFUSED;
    resumed->why = "impossible à ouvrir";
    return resumed;
  }
  if(known)
  {
    resumed->status = DT_APP_RESUME_KNOWN;
    return resumed;
  }
  const dt_imgid_t imgid = dt_image_get_id_full_path(path);
  _set_read(imgid);

  _settings_t settings = { 0 };
  dt_app_lr_error_t error = DT_APP_LR_OK;
  dt_app_lr_file_t *file = _read_settings(path, imgid, &settings.beside, &error);
  if(!file)
  {
    resumed->status = error == DT_APP_LR_NO_SETTINGS || error == DT_APP_LR_EMPTY
      ? DT_APP_RESUME_PLAIN : DT_APP_RESUME_NO_SETTINGS_READ;
    if(resumed->status != DT_APP_RESUME_PLAIN) resumed->why = "réglages de Lightroom illisibles";
    return resumed;
  }
  settings.file = file;
  settings.t = dt_app_lr_translate(file, TRUE);
  if(dt_app_preset_apply_with(run, imgid, _put, &settings))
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
  g_free(resumed);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
