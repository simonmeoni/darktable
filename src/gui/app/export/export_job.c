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

#include "gui/app/export/export_job.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/export/export_check.h"
#include "gui/app/export/export_file.h"
#include "gui/app/export/print_job.h"
#include "gui/app/importer/importer_copy.h"
#include "gui/app/importer/importer_job.h"
#include "gui/app/versions/versions_paste.h"
#include "common/exif.h"
#include "common/file_location.h"
#include "common/image.h"
#include "common/image_cache.h"
#include "common/metadata.h"
#include "common/mipmap_cache.h"
#include "common/tags.h"
#include "control/conf.h"
#include "control/control.h"
#include "control/jobs.h"
#include "develop/develop.h"
#include "gui/gtk.h"
#include "imageio/imageio_common.h"
#include "imageio/imageio_module.h"
#include "views/view.h"

#include <errno.h>
#include <glib/gstdio.h>

#define TIFF_CONF "plugins/imageio/format/tiff/"
#define NAMES_SHOWN 2
#define REASONS_SHOWN 2

typedef struct _photo_t
{
  dt_imgid_t imgid;
  int rank;
  char *name;          // of its file, once known
  const char *problem; // in French; NULL when it is exported
  char *detail;
  gboolean tried;
} _photo_t;

typedef struct _run_t
{
  _photo_t *photos;
  int n, count;        // count: of the first order, for the numbers
  char *what, *folder;
  dt_app_export_settings_t settings;
  guint pill;
  gint stop;           // atomic, as done
  gint done;
  gboolean full, ended;
  uint64_t missing;    // bytes, when full
} _run_t;

// GUI thread only: a click on "Arrêter" may come for a run that has just ended
static GList *_runs = NULL;

// the last answer, for the message and for the tests
static struct
{
  guint done_message;
  char *folder;
  int exported, failed;
  char *text, *problem;
} _last;

/* ---- settings ---- */

void dt_app_export_settings_copy(dt_app_export_settings_t *to,
                                 const dt_app_export_settings_t *from)
{
  *to = *from;
  to->icc = g_strdup(from->icc);
  to->pattern = g_strdup(from->pattern);
}

void dt_app_export_settings_clear(dt_app_export_settings_t *settings)
{
  g_clear_pointer(&settings->icc, g_free);
  g_clear_pointer(&settings->pattern, g_free);
}

static void _run_free(_run_t *run)
{
  for(int i = 0; i < run->n; i++)
  {
    g_free(run->photos[i].name);
    g_free(run->photos[i].detail);
  }
  g_free(run->photos);
  g_free(run->what);
  g_free(run->folder);
  dt_app_export_settings_clear(&run->settings);
  g_free(run);
}

static char *_journal(void)
{
  char config[PATH_MAX] = { 0 };
  dt_loc_get_user_config_dir(config, sizeof(config));
  return g_build_filename(config, "app-export.journal", NULL);
}

/* ---- between darktable and its writers ---- */

// what goes through the writer of the photo being exported: the queue runs one
// job at a time
static struct
{
  const dt_app_export_settings_t *settings;
  int (*write)(dt_imageio_module_data_t *, const char *, const void *,
               dt_colorspaces_color_profile_type_t, const char *, void *, int, dt_imgid_t, int, int,
               struct dt_dev_pixelpipe_t *, const gboolean);
  int bpp;
  gboolean called, failed;
  int width, height;
  char *checksum;
} _w;

static gboolean _bare(const dt_app_export_settings_t *settings)
{
  return settings->metadata == DT_APP_EXPORT_METADATA_TITLE
         || settings->metadata == DT_APP_EXPORT_METADATA_NONE;
}

static int _write(dt_imageio_module_data_t *data,
                  const char *filename,
                  const void *in,
                  dt_colorspaces_color_profile_type_t over_type,
                  const char *over_filename,
                  void *exif,
                  int exif_len,
                  dt_imgid_t imgid,
                  int num,
                  int total,
                  struct dt_dev_pixelpipe_t *pipe,
                  const gboolean export_masks)
{
  _w.called = TRUE;
  _w.failed = TRUE;
  // the buffer is that of the export, that has no more use for it
  if(!dt_app_export_sharpen((void *)in, data->width, data->height, _w.bpp, _w.settings->sharpen))
    return 1;
  const int border = dt_app_export_border(&_w.settings->size);
  void *framed = NULL;
  if(border)
  {
    framed = dt_app_export_add_border(in, data->width, data->height, _w.bpp, border);
    if(!framed) return 1;
    data->width += 2 * border;
    data->height += 2 * border;
  }
  const void *out = framed ? framed : in;
  _w.width = data->width;
  _w.height = data->height;
  _w.checksum = dt_app_export_checksum(out, data->width, data->height, _w.bpp);
  const gboolean bare = _bare(_w.settings);
  const int result = _w.write(data, filename, out, over_type, over_filename, bare ? NULL : exif,
                              bare ? 0 : exif_len, imgid, num, total, pipe, export_masks);
  dt_free_align(framed);
  _w.failed = result != 0;
  return result;
}

// darktable's writers read these when they write. They are those of its own
// export panel: put back after each photo
static const struct { const char *key, *value; } _conf[] =
{
  { TIFF_CONF "bpp", "16" },
  { TIFF_CONF "pixelformat", "FALSE" },
  // as it is, for the labs that read nothing else
  { TIFF_CONF "compress", "0" },
  { TIFF_CONF "shortfile", "FALSE" },
  { "plugins/imageio/format/png/bpp", "8" },
  { "plugins/imageio/format/jpeg/subsample", "0" },
  { "plugins/imageio/format/jpeg/quality", NULL },
  { "metadata/resolution", NULL },
};

static void _hold_conf(const dt_app_export_settings_t *settings,
                       char **before)
{
  for(int i = 0; i < G_N_ELEMENTS(_conf); i++)
  {
    before[i] = dt_conf_get_string(_conf[i].key);
    if(_conf[i].value) dt_conf_set_string(_conf[i].key, _conf[i].value);
  }
  dt_conf_set_int("plugins/imageio/format/jpeg/quality",
                  settings->format == DT_APP_EXPORT_JPEG95 ? 95 : 85);
  if(settings->size.unit == DT_APP_EXPORT_CM)
    dt_conf_set_int("metadata/resolution", settings->size.dpi);
}

static void _release_conf(char **before)
{
  for(int i = 0; i < G_N_ELEMENTS(_conf); i++)
  {
    dt_conf_set_string(_conf[i].key, before[i]);
    g_clear_pointer(&before[i], g_free);
  }
}

// name, formula; an empty one takes the name away. darktable leaves some of
// the place in the file, and all of what the original says of it in words
static const char *const _place[] =
{
  "Exif.GPSInfo.GPSTimeStamp", "Exif.GPSInfo.GPSSatellites", "Exif.GPSInfo.GPSStatus",
  "Exif.GPSInfo.GPSMeasureMode", "Exif.GPSInfo.GPSDOP", "Exif.GPSInfo.GPSSpeedRef",
  "Exif.GPSInfo.GPSSpeed", "Exif.GPSInfo.GPSTrackRef", "Exif.GPSInfo.GPSTrack",
  "Exif.GPSInfo.GPSImgDirectionRef", "Exif.GPSInfo.GPSImgDirection", "Exif.GPSInfo.GPSMapDatum",
  "Exif.GPSInfo.GPSDestLatitudeRef", "Exif.GPSInfo.GPSDestLatitude",
  "Exif.GPSInfo.GPSDestLongitudeRef", "Exif.GPSInfo.GPSDestLongitude",
  "Exif.GPSInfo.GPSDestBearingRef", "Exif.GPSInfo.GPSDestBearing",
  "Exif.GPSInfo.GPSDestDistanceRef", "Exif.GPSInfo.GPSDestDistance",
  "Exif.GPSInfo.GPSProcessingMethod", "Exif.GPSInfo.GPSAreaInformation",
  "Exif.GPSInfo.GPSDateStamp", "Exif.GPSInfo.GPSDifferential", "Exif.GPSInfo.GPSHPositioningError",
  "Xmp.exif.GPSTimeStamp", "Xmp.exif.GPSImgDirection", "Xmp.exif.GPSImgDirectionRef",
  "Xmp.exif.GPSMapDatum", "Xmp.exif.GPSDestLatitude", "Xmp.exif.GPSDestLongitude",
  "Xmp.exif.GPSAreaInformation", "Xmp.exif.GPSProcessingMethod",
  "Iptc.Application2.City", "Iptc.Application2.SubLocation", "Iptc.Application2.ProvinceState",
  "Iptc.Application2.CountryCode", "Iptc.Application2.CountryName",
  "Iptc.Application2.LocationCode", "Iptc.Application2.LocationName",
  "Xmp.photoshop.City", "Xmp.photoshop.State", "Xmp.photoshop.Country",
  "Xmp.iptc.Location", "Xmp.iptc.CountryCode",
};

// the same in the places of IPTC, several for one photo: what is under a name
// has to be taken away with it, or darktable cannot write any metadata
static const char *const _place_parts[] =
{
  "", "/Iptc4xmpExt:City", "/Iptc4xmpExt:CountryCode", "/Iptc4xmpExt:CountryName",
  "/Iptc4xmpExt:ProvinceState", "/Iptc4xmpExt:Sublocation", "/Iptc4xmpExt:WorldRegion",
  "/Iptc4xmpExt:LocationId", "/Iptc4xmpExt:LocationId[1]", "/Iptc4xmpExt:LocationName",
  "/Iptc4xmpExt:LocationName[1]", "/Iptc4xmpExt:LocationName[1]/?xml:lang", "/exif:GPSLatitude",
  "/exif:GPSLongitude", "/exif:GPSAltitude", "/exif:GPSAltitudeRef",
};

static void _take_away(dt_export_metadata_t *metadata,
                       char *name)
{
  metadata->list = g_list_append(metadata->list, name);
  metadata->list = g_list_append(metadata->list, g_strdup(""));
}

static dt_export_metadata_t _metadata(const dt_app_export_settings_t *settings)
{
  dt_export_metadata_t found = { .flags = DT_META_EXIF | DT_META_METADATA | DT_META_TAG };
  // what is written in IPTC is UTF-8
  found.list = g_list_append(found.list, g_strdup("Iptc.Envelope.CharacterSet"));
  found.list = g_list_append(found.list, g_strdup("\x1b%G"));
  if(settings->metadata == DT_APP_EXPORT_METADATA_ALL)
    found.flags |= DT_META_GEOTAG | DT_META_HIERARCHICAL_TAG;
  else
  {
    static const char *const kinds[] = { "Created", "Shown" };
    for(int i = 0; i < G_N_ELEMENTS(_place); i++) _take_away(&found, g_strdup(_place[i]));
    for(int k = 0; k < G_N_ELEMENTS(kinds); k++)
    {
      _take_away(&found, g_strdup_printf("Xmp.iptcExt.Location%s", kinds[k]));
      for(int n = 1; n <= 5; n++)
        for(int i = 0; i < G_N_ELEMENTS(_place_parts); i++)
          _take_away(&found, g_strdup_printf("Xmp.iptcExt.Location%s[%d]%s", kinds[k], n,
                                             _place_parts[i]));
    }
  }
  if(settings->xmp) found.flags |= DT_META_DT_HISTORY;
  return found;
}

/* ---- one photo ---- */

static void _fail(_photo_t *photo,
                  const char *problem,
                  char *detail)
{
  photo->problem = problem;
  g_free(photo->detail);
  photo->detail = detail;
}

// before anything is computed: is there a file to read?
const char *dt_app_export_original_problem(const dt_imgid_t imgid,
                                           char **detail)
{
  char path[PATH_MAX] = { 0 };
  gboolean from_cache = TRUE;
  dt_image_full_path(imgid, path, sizeof(path), &from_cache);
  *detail = NULL;
  if(!g_file_test(path, G_FILE_TEST_IS_REGULAR))
  {
    *detail = g_strdup(path);
    return "original introuvable";
  }
  FILE *f = g_fopen(path, "rb");
  const int error = errno;
  if(f)
  {
    fclose(f);
    return NULL;
  }
  *detail = g_strdup_printf("%s: %s", path, g_strerror(error));
  return "original illisible";
}

static char *_first_value(const dt_imgid_t imgid,
                          const char *key)
{
  GList *values = dt_metadata_get_lock(imgid, key, NULL);
  char *value = values ? g_strdup(values->data) : NULL;
  g_list_free_full(values, g_free);
  return value;
}

static gboolean _develop(_run_t *run,
                         _photo_t *photo,
                         const char *path,
                         const gboolean portrait,
                         const int index)
{
  const dt_app_export_settings_t *s = &run->settings;
  static const char *const names[] = { "tiff", "jpeg", "jpeg", "png" };
  dt_imageio_module_format_t *format = dt_imageio_get_format_by_name(names[s->format]);
  char *before[G_N_ELEMENTS(_conf)] = { NULL };
  _hold_conf(s, before);
  dt_imageio_module_data_t *data = format ? format->get_params(format) : NULL;
  gboolean ok = FALSE;
  if(data)
  {
    data->style[0] = '\0';
    data->style_append = FALSE;
    dt_app_export_box(&s->size, portrait, &data->max_width, &data->max_height);
    // the module, with one door of ours
    dt_imageio_module_format_t ours = *format;
    g_free(_w.checksum);
    memset(&_w, 0, sizeof(_w));
    _w.settings = s;
    _w.write = format->write_image;
    _w.bpp = format->bpp(data);
    ours.write_image = _write;
    dt_export_metadata_t metadata = _metadata(s);
    ok = !dt_imageio_export(photo->imgid, path, &ours, data, TRUE,
                            s->size.unit == DT_APP_EXPORT_CM, FALSE, 1.0, !_bare(s), FALSE,
                            s->profile, s->icc, DT_INTENT_LAST, NULL, NULL, index + 1, run->n,
                            &metadata);
    g_list_free_full(metadata.list, g_free);
    format->free_params(format, data);
  }
  _release_conf(before);
  return ok;
}

static gboolean _same_files(const char *a,
                            const char *b)
{
  char *x = NULL, *y = NULL;
  gsize nx = 0, ny = 0;
  const gboolean same = g_file_get_contents(a, &x, &nx, NULL) && g_file_get_contents(b, &y, &ny, NULL)
                        && nx > 0 && nx == ny && !memcmp(x, y, nx);
  g_free(x);
  g_free(y);
  return same;
}

typedef enum _develop_t
{
  _DEVELOPED,
  _NOT_DEVELOPED,
  _NO_SETTINGS,
  _ALWAYS_CHANGED, // or stopped before it was right
} _develop_t;

// a photo and its .xmp from the same settings: they may be changed while the
// photo is computed, so they are written before and after, and have to be the
// same. xmp NULL: the photo alone
static _develop_t _develop_with_settings(_run_t *run,
                                         _photo_t *photo,
                                         const char *path,
                                         const char *xmp,
                                         const gboolean portrait,
                                         const int index)
{
  if(!xmp) return _develop(run, photo, path, portrait, index) ? _DEVELOPED : _NOT_DEVELOPED;
  char *after = g_strconcat(xmp, ".after", NULL);
  _develop_t result = _ALWAYS_CHANGED;
  for(int i = 0; i < 5 && result == _ALWAYS_CHANGED && !g_atomic_int_get(&run->stop); i++)
  {
    // an existing one would be read first
    g_unlink(xmp);
    g_unlink(after);
    g_unlink(path);
    dt_exif_xmp_write(photo->imgid, xmp, TRUE);
    if(!_develop(run, photo, path, portrait, index)) result = _NOT_DEVELOPED;
    else
    {
      dt_exif_xmp_write(photo->imgid, after, TRUE);
      if(_same_files(xmp, after)) result = _DEVELOPED;
      else if(!g_file_test(xmp, G_FILE_TEST_EXISTS) || !g_file_test(after, G_FILE_TEST_EXISTS))
        result = _NO_SETTINGS;
    }
  }
  g_unlink(after);
  g_free(after);
  return result;
}

void dt_app_export_photo_size(const dt_imgid_t imgid,
                              int *width,
                              int *height)
{
  *width = *height = 0;
  dt_develop_t dev;
  dt_dev_init(&dev, FALSE);
  dt_dev_load_image(&dev, imgid);
  const int w = dev.image_storage.width, h = dev.image_storage.height;
  dt_dev_pixelpipe_t pipe;
  if(dt_dev_pixelpipe_init_dummy(&pipe, w, h))
  {
    dt_dev_pixelpipe_set_input(&pipe, &dev, NULL, w, h, 1.0f);
    dt_dev_pixelpipe_create_nodes(&pipe, &dev);
    dt_dev_pixelpipe_synch_all(&pipe, &dev);
    dt_dev_pixelpipe_get_dimensions(&pipe, &dev, pipe.iwidth, pipe.iheight, width, height);
    dt_dev_pixelpipe_cleanup(&pipe);
  }
  dt_dev_cleanup(&dev);
}

// FALSE: the disk is full, no need to go on
static gboolean _export_one(_run_t *run,
                            const int index,
                            const char *journal)
{
  _photo_t *photo = &run->photos[index];
  const dt_app_export_settings_t *s = &run->settings;
  const dt_image_t *image = dt_image_cache_get(photo->imgid, 'r');
  if(!image || !dt_is_valid_imgid(image->id))
  {
    if(image) dt_image_cache_read_release(image);
    _fail(photo, "plus dans la bibliothèque", NULL);
    return TRUE;
  }
  g_free(photo->name);
  photo->name = g_strdup(image->filename);
  dt_image_cache_read_release(image);
  char *detail = NULL;
  const char *problem = dt_app_export_original_problem(photo->imgid, &detail);
  if(problem)
  {
    _fail(photo, problem, detail);
    return TRUE;
  }

  int width = 0, height = 0;
  dt_app_export_photo_size(photo->imgid, &width, &height);
  const uint64_t weight = dt_app_export_weight(&s->size, s->format, width, height);
  int error = 0;
  char *hidden = dt_app_export_hidden_new(run->folder, journal, &error);
  if(!hidden)
  {
    _fail(photo, error == ENOSPC || error == EDQUOT ? "disque plein" : "dossier impossible à écrire",
          g_strdup_printf("%s: %s", run->folder, g_strerror(error)));
    run->full = error == ENOSPC || error == EDQUOT;
    return !run->full;
  }
  if(dt_app_export_space(run->folder) < weight)
  {
    // not computed for nothing
    dt_app_export_hidden_end(hidden, journal);
    g_free(hidden);
    _fail(photo, "disque plein", NULL);
    run->full = TRUE;
    return FALSE;
  }

  char *name = dt_app_export_file_name(s->pattern, photo->name, s->number ? photo->rank : 0,
                                       run->count);
  const char *ending = dt_app_export_ending(s->format);
  char *file = g_strconcat(name, ending, NULL);
  char *path = g_build_filename(hidden, file, NULL);
  g_free(file);
  file = g_strconcat(name, ".xmp", NULL);
  char *xmp = s->xmp ? g_build_filename(hidden, file, NULL) : NULL;
  g_free(file);

  const _develop_t developed = _develop_with_settings(run, photo, path, xmp, height > width, index);
  gboolean ok = developed == _DEVELOPED;
  if(developed == _ALWAYS_CHANGED)
  {
    _fail(photo, "modifiée pendant l’export", NULL);
    photo->tried = !g_atomic_int_get(&run->stop);
  }
  else if(developed == _NO_SETTINGS) _fail(photo, "ses réglages n’ont pas pu être écrits", NULL);
  else if(!ok && !_w.called)
  {
    _fail(photo, "illisible", NULL);
    // darktable remembers that it could not read it: the file may come back
    dt_mipmap_cache_evict_at_size(photo->imgid, DT_MIPMAP_FULL);
  }
  else if(!ok) _fail(photo, "n’a pas pu être écrite", NULL);
  if(ok && s->metadata == DT_APP_EXPORT_METADATA_TITLE)
  {
    char *title = _first_value(photo->imgid, "Xmp.dc.title");
    char *author = _first_value(photo->imgid, "Xmp.dc.creator");
    ok = dt_app_export_sign(path, s->format, title, author);
    if(!ok) _fail(photo, "n’a pas pu être écrite", NULL);
    g_free(title);
    g_free(author);
  }
  if(ok && s->metadata == DT_APP_EXPORT_METADATA_NO_PLACE && dt_app_export_may_say_place(path))
  {
    ok = FALSE;
    _fail(photo, "le lieu n’a pas pu être retiré", NULL);
  }
  if(ok && s->format == DT_APP_EXPORT_TIFF16 && !dt_app_export_hide_path(path))
  {
    ok = FALSE;
    _fail(photo, "n’a pas pu être écrite", NULL);
  }
  if(ok && !dt_app_export_check(path, s->format, _w.width, _w.height, _w.checksum, &detail))
  {
    ok = FALSE;
    _fail(photo, "le fichier écrit n’est pas bon", detail);
  }
  if(ok)
  {
    const char *const files[] = { xmp ? xmp : path, xmp ? path : NULL, NULL };
    const char *const endings[] = { xmp ? ".xmp" : ending, xmp ? ending : NULL, NULL };
    char *final = dt_app_export_publish(files, run->folder, name, endings, &error);
    ok = final != NULL;
    if(!ok)
      _fail(photo, "n’a pas pu être écrite", g_strdup_printf("%s: %s", run->folder, g_strerror(error)));
    g_free(final);
  }
  // a writer does not say why it failed
  if(!ok && _w.called)
  {
    GStatBuf st;
    const uint64_t wanted = weight > (uint64_t)(!g_stat(path, &st) ? st.st_size : 0)
                              ? weight - (!g_stat(path, &st) ? st.st_size : 0) : 0;
    if(error == ENOSPC || error == EDQUOT
       || dt_app_export_space(run->folder) < MAX(MIN(wanted, 1 << 20), 1 << 16))
    {
      run->full = TRUE;
      _fail(photo, "disque plein", NULL);
    }
  }
  dt_app_export_hidden_end(hidden, journal);
  g_free(hidden);
  g_free(xmp);
  g_free(path);
  g_free(name);
  if(ok) _fail(photo, NULL, NULL);
  return !run->full;
}

/* ---- the job ---- */

static uint64_t _weight_from(const _run_t *run,
                             const int first)
{
  uint64_t weight = 0;
  for(int i = first; i < run->n; i++)
  {
    int width = 0, height = 0;
    // may be wrong, see dt_app_export_photo_size(), but this only is a hint, and
    // reading all the photos would take minutes
    dt_image_get_final_size(run->photos[i].imgid, &width, &height);
    weight += dt_app_export_weight(&run->settings.size, run->settings.format, width, height);
  }
  return weight;
}

static gboolean _finished(gpointer data);

static int32_t _work(dt_job_t *job)
{
  _run_t *run = dt_control_job_get_params(job);
  char *journal = _journal();
  dt_app_export_clean(journal);
  guint changed = 0, exported = 0;
  dt_tag_new("darktable|changed", &changed);
  dt_tag_new("darktable|exported", &exported);
  gboolean tagged = FALSE;
  int i = 0;
  for(; i < run->n && !g_atomic_int_get(&run->stop) && dt_control_running(); i++)
  {
    dt_app_progress_set(run->pill, run->n > 1 ? (double)i / run->n : -1.0);
    run->photos[i].tried = TRUE;
    if(!_export_one(run, i, journal)) break;
    if(run->photos[i].problem) continue;
    g_atomic_int_inc(&run->done);
    // as darktable's own export
    if(dt_tag_detach(changed, run->photos[i].imgid, FALSE, FALSE)) tagged = TRUE;
    if(dt_tag_attach(exported, run->photos[i].imgid, FALSE, FALSE)) tagged = TRUE;
    dt_image_cache_set_export_timestamp(run->photos[i].imgid);
  }
  run->ended = i == run->n;
  // those that were not tried
  for(int k = i; k < run->n; k++)
    if(!run->photos[k].problem) run->photos[k].problem = run->full ? "disque plein" : "pas encore exportée";
  if(run->full && dt_control_running())
  {
    const uint64_t need = _weight_from(run, i), space = dt_app_export_space(run->folder);
    run->missing = need > space ? need - space : 0;
  }
  g_free(journal);
  if(tagged) DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_TAG_CHANGED);
  g_idle_add(_finished, run);
  return 0;
}

static void _stop(gpointer data)
{
  _run_t *run = data;
  if(!g_list_find(_runs, run) || g_atomic_int_get(&run->stop)) return;
  g_atomic_int_set(&run->stop, 1);
  // darktable cannot leave a photo in the middle
  dt_app_progress_end(run->pill);
  run->pill = dt_app_progress_start("Arrêt de l’export après cette photo…", NULL, NULL);
  dt_app_progress_set(run->pill, -1.0);
}

static void _launch(_run_t *run)
{
  char *photos = run->n == 1 ? g_strdup("1 photo") : g_strdup_printf("%d photos", run->n);
  char *text = run->what ? g_strdup_printf("%s : export de %s…", run->what, photos)
                         : g_strdup_printf("Export de %s…", photos);
  run->pill = dt_app_progress_start(text, _stop, run);
  g_free(text);
  g_free(photos);
  _runs = g_list_append(_runs, run);
  dt_job_t *job = dt_control_job_create(_work, "app export");
  // the run lives on until its message is shown
  dt_control_job_set_params(job, run, NULL);
  dt_control_add_job(DT_JOB_QUEUE_USER_EXPORT, job);
}

/* ---- what is said at the end ---- */

static void _open_folder(gpointer data)
{
  if(!_last.folder) return;
  char *uri = g_filename_to_uri(_last.folder, NULL, NULL);
  GError *error = NULL;
  if(!uri || !g_app_info_launch_default_for_uri(uri, NULL, &error))
    dt_app_toast("Le dossier n’a pas pu être ouvert.");
  g_clear_error(&error);
  g_free(uri);
}

// the photos that are still to be exported, with the same settings
static _run_t *_rest(const _run_t *run)
{
  _run_t *rest = g_new0(_run_t, 1);
  rest->photos = g_new0(_photo_t, run->n);
  rest->count = run->count;
  rest->what = g_strdup(run->what);
  rest->folder = g_strdup(run->folder);
  dt_app_export_settings_copy(&rest->settings, &run->settings);
  for(int i = 0; i < run->n; i++)
    if(run->photos[i].problem)
    {
      rest->photos[rest->n].imgid = run->photos[i].imgid;
      rest->photos[rest->n++].rank = run->photos[i].rank;
    }
  return rest;
}

typedef struct _retry_t
{
  guint message;
  _run_t *run;
  char *text, *detail;
} _retry_t;

// one for each message about failures that is still on screen: the end of
// another export must not take it away
static GList *_retries = NULL;

static void _retry_free(_retry_t *r)
{
  g_free(r->text);
  g_free(r->detail);
  g_free(r);
}

static void _forget_closed(void)
{
  for(GList *l = _retries, *next; l; l = next)
  {
    next = g_list_next(l);
    _retry_t *r = l->data;
    if(dt_app_message_is_open(r->message)) continue;
    _run_free(r->run);
    _retry_free(r);
    _retries = g_list_delete_link(_retries, l);
  }
}

static void _retry(gpointer data)
{
  _retry_t *r = data;
  if(!g_list_find(_retries, r)) return;
  if(dt_app_paste_unfinished())
  {
    // the click has closed it. First: it takes the place of a toast
    r->message = dt_app_error(r->text, r->detail, _retry, r);
    dt_app_paste_refuses();
    return;
  }
  _retries = g_list_remove(_retries, r);
  _launch(r->run);
  _retry_free(r);
}

static void _add_name(GString *text,
                      const char *name)
{
  const int most = 20;
  if(!name) name = "sans nom";
  char *start = g_utf8_substring(name, 0, MIN(most, g_utf8_strlen(name, -1)));
  g_string_append_printf(text, "%s%s", start, strcmp(start, name) ? "…" : "");
  g_free(start);
}

// the message is cut in its middle when a line is too long for the window, so
// the reasons have lines of their own. All of it is under "Copier le détail"
static char *_list_of_failures(const _run_t *run,
                               const int failed)
{
  const char *reasons[REASONS_SHOWN + 1] = { NULL };
  int counts[REASONS_SHOWN + 1] = { 0 }, n = 0;
  for(int i = 0; i < run->n; i++)
  {
    const char *problem = run->photos[i].problem;
    if(!problem) continue;
    int k = 0;
    while(k < n && strcmp(reasons[k], problem)) k++;
    // the last place is for all the others
    k = MIN(k, REASONS_SHOWN);
    if(k == n) reasons[n++] = k < REASONS_SHOWN ? problem : "autre raison";
    counts[k]++;
  }
  const char *s = failed > 1 ? "s" : "";
  GString *text = g_string_new(NULL);
  g_string_printf(text, "%d photo%s non exportée%s", failed, s, s);
  for(int k = 0; k < n; k++)
  {
    g_string_append_printf(text, "\n%s", reasons[k]);
    if(n > 1) g_string_append_printf(text, " : %d", counts[k]);
  }
  int shown = 0;
  for(int i = 0; i < run->n && shown < NAMES_SHOWN; i++)
  {
    if(!run->photos[i].problem) continue;
    g_string_append(text, shown++ ? ", " : "\n");
    _add_name(text, run->photos[i].name);
  }
  if(failed > shown)
    g_string_append_printf(text, " et %d autre%s", failed - shown, failed - shown > 1 ? "s" : "");
  return g_string_free(text, FALSE);
}

static gboolean _finished(gpointer data)
{
  _run_t *run = data;
  dt_app_progress_end(run->pill);
  _runs = g_list_remove(_runs, run);
  dt_app_export_question_ends();
  const int done = g_atomic_int_get(&run->done), left = run->n - done;
  const gboolean stopped = !run->ended && !run->full;
  // those that nobody tried to export are no failures: the person stopped it
  int failed = 0;
  for(int i = 0; i < run->n; i++)
  {
    _photo_t *photo = &run->photos[i];
    if(stopped && !photo->tried) photo->problem = NULL;
    if(photo->problem) failed++;
  }

  // one good news at a time on screen
  dt_app_message_end(_last.done_message);
  _last.done_message = 0;
  _forget_closed();
  g_clear_pointer(&_last.text, g_free);
  g_clear_pointer(&_last.problem, g_free);
  _last.exported = done;
  _last.failed = left;
  g_free(_last.folder);
  _last.folder = g_strdup(run->folder);

  if(done || stopped)
  {
    const char *s = done > 1 ? "s" : "";
    _last.text = stopped ? g_strdup_printf("Export arrêté : %d photo%s exportée%s sur %d", done, s, s,
                                           run->n)
                         : g_strdup_printf("%d photo%s exportée%s", done, s, s);
    _last.done_message = dt_app_message(_last.text, FALSE, done ? "Ouvrir le dossier" : NULL,
                                        _open_folder, NULL);
  }
  if(failed)
  {
    GString *detail = g_string_new(NULL);
    for(int i = 0; i < run->n; i++)
      if(run->photos[i].problem)
        g_string_append_printf(detail, "%s : %s%s%s\n",
                               run->photos[i].name ? run->photos[i].name : "?", run->photos[i].problem,
                               run->photos[i].detail ? " ; " : "",
                               run->photos[i].detail ? run->photos[i].detail : "");
    const char *s = failed > 1 ? "s" : "";
    if(run->full)
    {
      char *size = dt_app_copy_size_text(run->missing);
      char *missing = run->missing ? g_strdup_printf("Il manque %s sur le disque", size)
                                   : g_strdup("Le disque est plein");
      _last.problem = g_strdup_printf("%s\n%d photo%s non exportée%s", missing, failed, s, s);
      g_free(missing);
      g_free(size);
    }
    else
      _last.problem = _list_of_failures(run, failed);
    _retry_t *r = g_new0(_retry_t, 1);
    r->run = _rest(run);
    r->text = g_strdup(_last.problem);
    r->detail = g_string_free(detail, FALSE);
    r->message = dt_app_error(r->text, r->detail, _retry, r);
    _retries = g_list_append(_retries, r);
  }
  dt_app_refresh();
  _run_free(run);
  return G_SOURCE_REMOVE;
}

void dt_app_export_start(const GList *photos,
                         const char *what,
                         const char *folder,
                         const dt_app_export_settings_t *settings)
{
  if(!photos) return;
  // what is being changed on the open photo is exported too
  if(dt_view_get_current() == DT_VIEW_DARKROOM) dt_dev_write_history(darktable.develop);
  _run_t *run = g_new0(_run_t, 1);
  run->n = run->count = g_list_length((GList *)photos);
  run->photos = g_new0(_photo_t, run->n);
  int i = 0;
  for(const GList *l = photos; l; l = g_list_next(l), i++)
  {
    run->photos[i].imgid = GPOINTER_TO_INT(l->data);
    run->photos[i].rank = i + 1;
  }
  run->what = g_strdup(what);
  run->folder = g_strdup(folder);
  dt_app_export_settings_copy(&run->settings, settings);
  _launch(run);
}

static gboolean _printing(void)
{
#ifdef DT_APP_PRINT
  return dt_app_print_is_running();
#else
  return FALSE;
#endif
}

static struct
{
  gboolean yes;
  guint message, follow;
} _quit;

static void _quit_anyway(gpointer data)
{
  _quit.yes = TRUE;
  gtk_window_close(GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)));
}

gboolean dt_app_export_is_running(void)
{
  return _runs || _printing();
}

// what is not finished, a line for each. NULL: nothing. Also an import: the next
// start neither goes on with it nor says it, and the card may be erased
static char *_unfinished(void)
{
  const char *changed = dt_app_paste_unfinished();
  const dt_app_import_state_t import = dt_app_import_state();
  const gboolean imports = import.phase == DT_APP_IMPORT_RUNNING;
  if(!dt_app_export_is_running() && !changed && !imports) return NULL;
  GString *text = g_string_new(NULL);
  if(_runs)
  {
    int done = 0, total = 0;
    for(const GList *l = _runs; l; l = g_list_next(l))
    {
      done += g_atomic_int_get(&((_run_t *)l->data)->done);
      total += ((_run_t *)l->data)->n;
    }
    g_string_append_printf(text, "L’export n’est pas fini\n%d photo%s sur %d", done, done > 1 ? "s" : "",
                           total);
  }
  if(_printing())
    g_string_append(text, _runs ? "\nL’impression non plus" : "L’impression n’est pas finie");
  if(changed) g_string_append_printf(text, "%s%s", text->len ? "\n" : "", changed);
  if(imports)
  {
    g_string_append_printf(text, "%sL’import des photos n’est pas fini", text->len ? "\n" : "");
    if(import.done < import.total)
      g_string_append_printf(text, "\n%d photo%s sur %d", import.done, import.done > 1 ? "s" : "",
                             import.total);
  }
  return g_string_free(text, FALSE);
}

// an import does not tell its end here
static gboolean _follow_import(gpointer data)
{
  if(dt_app_import_state().phase == DT_APP_IMPORT_RUNNING && dt_app_message_is_open(_quit.message))
    return G_SOURCE_CONTINUE;
  _quit.follow = 0;
  dt_app_export_question_ends();
  return G_SOURCE_REMOVE;
}

static void _ask_to_quit(char *text)
{
  if(!_quit.follow && dt_app_import_state().phase == DT_APP_IMPORT_RUNNING)
    _quit.follow = g_timeout_add(500, _follow_import, NULL);
  dt_app_message_end(_quit.message);
  _quit.message = dt_app_message(text, TRUE, "Quitter quand même", _quit_anyway, NULL);
  g_free(text);
}

gboolean dt_app_export_may_quit(void)
{
  char *text = _quit.yes ? NULL : _unfinished();
  if(!text) return TRUE;
  // a sheet covers the question. The import goes on without its own
  if(!g_strcmp0(dt_app_sheet_current(), "importer")) dt_app_sheet_close();
  _ask_to_quit(text);
  return FALSE;
}

void dt_app_export_question_ends(void)
{
  if(!dt_app_message_is_open(_quit.message)) return;
  char *text = _unfinished();
  if(text)
    _ask_to_quit(text);
  else
    dt_app_message_end(_quit.message);
}

static int32_t _clean_work(dt_job_t *job)
{
  char *journal = _journal();
  dt_app_export_clean(journal);
  g_free(journal);
  return 0;
}

void dt_app_export_clean_later(void)
{
  // the same queue as the exports: never while one writes
  dt_control_add_job(DT_JOB_QUEUE_USER_EXPORT, dt_control_job_create(_clean_work, "app clean export"));
}

void dt_app_export_describe(GString *json)
{
  int done = 0, total = 0;
  for(const GList *l = _runs; l; l = g_list_next(l))
  {
    done += g_atomic_int_get(&((_run_t *)l->data)->done);
    total += ((_run_t *)l->data)->n;
  }
  g_string_append_printf(json, "\"running\":%d,\"done\":%d,\"total\":%d,\"exported\":%d,"
                         "\"failed\":%d,\"text\":", g_list_length(_runs), done, total, _last.exported,
                         _last.failed);
  dt_app_probe_string(json, _last.text ? _last.text : "");
  g_string_append(json, ",\"problem\":");
  dt_app_probe_string(json, _last.problem ? _last.problem : "");
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
