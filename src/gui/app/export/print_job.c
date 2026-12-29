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

#include "gui/app/export/print_job.h"

#ifdef DT_APP_PRINT

#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/export/export_file.h"
#include "gui/app/export/export_icc.h"
#include "gui/app/export/export_job.h"
#include "gui/app/versions/versions_paste.h"
#include "common/colorspaces.h"
#include "common/file_location.h"
#include "common/image_cache.h"
#include "common/mipmap_cache.h"
#include "common/tags.h"
#include "control/control.h"
#include "control/jobs.h"
#include "develop/develop.h"
#include "imageio/imageio_common.h"
#include "imageio/imageio_module.h"
#include "views/view.h"

#include <cups/cups.h>
#include <glib/gstdio.h>
#include <unistd.h>

/* ---- printers ---- */

static struct
{
  GList *printers;
  gboolean known, searching;
  void (*changed)(void);
} _p;

static void _printer_free(gpointer data)
{
  dt_app_printer_t *printer = data;
  // made by darktable with malloc()
  g_list_free_full(printer->papers, free);
  g_list_free_full(printer->media, free);
  g_free(printer);
}

static gboolean _found(gpointer data)
{
  g_list_free_full(_p.printers, _printer_free);
  _p.printers = data;
  _p.known = TRUE;
  _p.searching = FALSE;
  if(_p.changed) _p.changed();
  return G_SOURCE_REMOVE;
}

static int32_t _search_work(dt_job_t *job)
{
  GList *found = NULL;
  cups_dest_t *dests = NULL;
  const int n = cupsGetDests(&dests);
  for(int i = 0; i < n && dt_control_running(); i++)
  {
    const char *state = cupsGetOption("printer-state", dests[i].num_options, dests[i].options);
    if(!state || atoi(state) >= IPP_PSTATE_STOPPED) continue;
    dt_app_printer_t *printer = g_new0(dt_app_printer_t, 1);
    dt_get_printer_info(dests[i].name, &printer->info);
    // TurboPrint asks its questions in a window of its own
    if(printer->info.name[0] && !printer->info.is_turboprint)
      printer->papers = dt_get_papers(&printer->info);
    if(!printer->papers)
    {
      _printer_free(printer);
      continue;
    }
    // not said by a printer that has no PPD
    if(printer->info.resolution <= 0) printer->info.resolution = 300;
    printer->media = dt_get_media_type(&printer->info);
    const char *text = cupsGetOption("printer-info", dests[i].num_options, dests[i].options);
    const gboolean described = text && text[0] && g_utf8_validate(text, -1, NULL)
                               && strcmp(text, dests[i].name);
    // 30 letters, of 4 bytes at most
    char *label = g_utf8_substring(described ? text : dests[i].name, 0,
                                   MIN(30, g_utf8_strlen(described ? text : dests[i].name, -1)));
    g_strlcpy(printer->label, label, sizeof(printer->label));
    g_free(label);
    // names of CUPS have no spaces
    if(!described) g_strdelimit(printer->label, "_", ' ');
    found = dests[i].is_default ? g_list_prepend(found, printer) : g_list_append(found, printer);
  }
  cupsFreeDests(n, dests);
  g_idle_add(_found, found);
  return 0;
}

void dt_app_print_search(void (*changed)(void))
{
  _p.changed = changed;
  if(_p.searching) return;
  _p.searching = TRUE;
  dt_control_add_job(DT_JOB_QUEUE_SYSTEM_BG, dt_control_job_create(_search_work, "app printers"));
}

const GList *dt_app_printers(gboolean *known)
{
  if(known) *known = _p.known;
  return _p.printers;
}

/* ---- the page ---- */

static void _page_size(const dt_print_info_t *info,
                       float *width,
                       float *height)
{
  *width = info->page.landscape ? info->paper.height : info->paper.width;
  *height = info->page.landscape ? info->paper.width : info->paper.height;
}

gboolean dt_app_print_layout(dt_app_print_t *print,
                             const int width,
                             const int height,
                             dt_images_box *page)
{
  dt_print_info_t *info = &print->info;
  dt_printing_clear_boxes(page);
  const gboolean wide = width >= height;
  info->page.landscape = wide == (info->paper.width < info->paper.height);
  float page_width = 0.0f, page_height = 0.0f;
  _page_size(info, &page_width, &page_height);
  if(page_width <= 0.0f || page_height <= 0.0f || width <= 0 || height <= 0) return FALSE;

  // the layout is made for a screen: this one has 100 pixels for a mm
  float px, py, pw, ph, ax, ay, aw, ah;
  gboolean borderless = FALSE;
  dt_get_print_layout(info, roundf(100.0f * page_width), roundf(100.0f * page_height), &px, &py, &pw,
                      &ph, &ax, &ay, &aw, &ah, &borderless);
  dt_printing_setup_display(page, px, py, pw, ph, ax, ay, aw, ah, borderless);
  float w = aw, h = ah;
  if(print->width > 0.0 && print->height > 0.0)
  {
    const double most = fmax(print->width, print->height), least = fmin(print->width, print->height);
    w = 1000.0 * (wide ? most : least);
    h = 1000.0 * (wide ? least : most);
  }
  // under 1 cm there is nothing to look at. The half mm is for papers in inches
  if(w < 1000.0f || h < 1000.0f || w > aw + 50.0f || h > ah + 50.0f) return FALSE;
  w = fminf(w, aw);
  h = fminf(h, ah);
  dt_printing_setup_box(page, 0, ax + (aw - w) / 2.0f, ay + (ah - h) / 2.0f, w, h);
  dt_printing_setup_page(page, page_width, page_height, info->printer.resolution);

  dt_image_box *box = &page->box[0];
  const float scale = fminf(box->max_width / (float)width, box->max_height / (float)height);
  box->imgid = print->imgid;
  box->img_width = width;
  box->img_height = height;
  dt_printing_setup_image(page, 0, print->imgid, roundf(width * scale), roundf(height * scale),
                          ALIGNMENT_CENTER);
  return TRUE;
}

/* ---- pixels ---- */

// what darktable's print view gives to its export, src/libs/print_settings.c
typedef struct _format_t
{
  dt_imageio_module_data_t head;
  int bpp;
  dt_app_export_sharpen_t sharpen;
  void *pixels;
} _format_t;

static int _bpp(dt_imageio_module_data_t *data)
{
  return ((_format_t *)data)->bpp;
}

static int _levels(dt_imageio_module_data_t *data)
{
  return IMAGEIO_RGB | (((_format_t *)data)->bpp == 8 ? IMAGEIO_INT8 : IMAGEIO_INT16);
}

static const char *_mime(dt_imageio_module_data_t *data)
{
  return "memory";
}

static int _keep_pixels(dt_imageio_module_data_t *data,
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
  _format_t *f = (_format_t *)data;
  if(!dt_app_export_sharpen((void *)in, data->width, data->height, f->bpp, f->sharpen)) return 1;
  const size_t count = (size_t)data->width * data->height;
  f->pixels = g_try_malloc(3 * count * f->bpp / 8);
  if(!f->pixels) return 1;
  for(size_t i = 0; i < count; i++)
    for(int c = 0; c < 3; c++)
      if(f->bpp == 8) ((uint8_t *)f->pixels)[3 * i + c] = ((const uint8_t *)in)[4 * i + c];
      // the order of a PDF
      else ((uint16_t *)f->pixels)[3 * i + c] = GUINT16_TO_BE(((const uint16_t *)in)[4 * i + c]);
  return 0;
}

static gboolean _develop(const dt_app_print_t *print,
                         const dt_images_box *page,
                         _format_t *f)
{
  dt_imageio_module_format_t format = { .mime = _mime, .levels = _levels, .bpp = _bpp,
                                        .write_image = _keep_pixels };
  f->head.max_width = page->box[0].max_width;
  f->head.max_height = page->box[0].max_height;
  f->bpp = print->icc[0] ? 16 : 8;
  f->sharpen = print->sharpen;
  // straight to the profile of the paper: darktable's print view goes through
  // the one of the export first, that may be smaller
  const gboolean failed = dt_imageio_export_with_flags
    (print->imgid, "unused", &format, (dt_imageio_module_data_t *)f, TRUE, FALSE, TRUE, TRUE, FALSE,
     1.0, FALSE, NULL, FALSE, FALSE, print->icc[0] ? DT_COLORSPACE_FILE : DT_COLORSPACE_SRGB,
     print->icc, print->icc[0] ? print->info.printer.intent : DT_INTENT_LAST, NULL, NULL, 1, 1, NULL,
     -1);
  return !failed && f->pixels;
}

/* ---- the PDF ---- */

// its last bytes are written last: a full disk leaves none
static gboolean _is_whole(const char *path,
                          const size_t least)
{
  char end[16] = { 0 };
  FILE *f = g_fopen(path, "rb");
  if(!f) return FALSE;
  const gboolean read = !fseek(f, -(long)(sizeof(end) - 1), SEEK_END)
                        && fread(end, 1, sizeof(end) - 1, f) == sizeof(end) - 1;
  const long size = ftell(f);
  fclose(f);
  return read && size > 0 && (size_t)size >= least && strstr(end, "%%EOF");
}

static gboolean _write_pdf(const dt_app_print_t *print,
                           const dt_images_box *page,
                           const _format_t *f,
                           const char *path)
{
  const int resolution = print->info.printer.resolution;
  const dt_image_box *box = &page->box[0];
  dt_pdf_t *pdf = dt_pdf_start(path, dt_pdf_mm_to_point(page->page_width_mm),
                               dt_pdf_mm_to_point(page->page_height_mm), resolution,
                               DT_PDF_STREAM_ENCODER_FLATE);
  if(!pdf) return FALSE;
  int icc = 0;
#ifdef __APPLE__
  // as darktable: a Mac needs to be told what the pixels are, and CUPS on
  // Linux would convert them a second time
  if(print->icc[0]) icc = dt_pdf_add_icc(pdf, dt_app_export_icc_path(print->icc));
#endif
  dt_pdf_image_t *image = dt_pdf_add_image(pdf, f->pixels, f->head.width, f->head.height, f->bpp, icc,
                                           0.0f);
  dt_pdf_page_t *sheet = NULL;
  size_t least = 0;
  if(image)
  {
    least = image->size;
    image->bb_x = dt_pdf_pixel_to_point(box->print.x, resolution);
    image->bb_y = dt_pdf_pixel_to_point(box->print.y, resolution);
    image->bb_width = dt_pdf_pixel_to_point(box->print.width, resolution);
    image->bb_height = dt_pdf_pixel_to_point(box->print.height, resolution);
    sheet = dt_pdf_add_page(pdf, &image, 1);
  }
  dt_pdf_finish(pdf, &sheet, sheet ? 1 : 0);
  const gboolean ok = sheet != NULL;
  free(sheet);
  free(image);
  return ok && _is_whole(path, least);
}

/* ---- the job ---- */

typedef struct _run_t
{
  dt_app_print_t print;
  guint pill;
  gint stop;           // atomic
  gboolean sent;       // the printer has it: a stop came too late
  const char *problem; // in French, NULL if there is none
  char *name, *detail;
} _run_t;

static GList *_runs = NULL; // GUI thread

static struct
{
  int sent;
  char *text;
  guint message;
} _last;

static gboolean _printer_is_there(const char *name)
{
  // darktable does not look
  cups_dest_t *dests = NULL;
  const int n = cupsGetDests(&dests);
  const gboolean there = cupsGetDest(name, NULL, n, dests) != NULL;
  cupsFreeDests(n, dests);
  return there;
}

// darktable tells in its own words what _finished() is about to say
static gboolean _hand_over(const _run_t *run,
                           const char *path)
{
  dt_control_t *dc = darktable.control;
  dt_pthread_mutex_lock(&dc->log_mutex);
  const gboolean quiet = dc->log_ack == dc->log_pos;
  dt_pthread_mutex_unlock(&dc->log_mutex);
  dt_print_file(run->print.imgid, path, run->name, &run->print.info);
  // the last thing asked to CUPS from this thread was to print
  const gboolean ok = cupsLastError() < IPP_STATUS_REDIRECTION_OTHER_SITE;
  if(quiet) dt_control_log_ack_all();
  return ok;
}

static void _print(_run_t *run,
                   _format_t *f)
{
  dt_app_print_t *print = &run->print;
  run->problem = dt_app_export_original_problem(print->imgid, &run->detail);
  if(run->problem) return;
  if(!_printer_is_there(print->info.printer.name))
  {
    run->problem = "imprimante introuvable";
    return;
  }
  int width = 0, height = 0;
  dt_app_export_photo_size(print->imgid, &width, &height);
  dt_images_box page;
  if(!dt_app_print_layout(print, width, height, &page))
  {
    run->problem = "ne tient pas sur ce papier";
    return;
  }
  if(!_develop(print, &page, f))
  {
    run->problem = "illisible";
    dt_mipmap_cache_evict_at_size(print->imgid, DT_MIPMAP_FULL);
    return;
  }
  if(g_atomic_int_get(&run->stop) || !dt_control_running()) return;
  dt_printing_setup_image(&page, 0, print->imgid, f->head.width, f->head.height, ALIGNMENT_CENTER);

  char path[PATH_MAX] = { 0 };
  dt_loc_get_tmp_dir(path, sizeof(path));
  const uint64_t weight = (uint64_t)3 * f->head.width * f->head.height * f->bpp / 8;
  const gboolean room = dt_app_export_space(path) > weight + (1 << 20);
  g_strlcat(path, "/app-print.XXXXXX.pdf", sizeof(path));
  const int fd = room ? g_mkstemp(path) : -1;
  if(fd >= 0) close(fd);
  if(fd < 0 || !_write_pdf(print, &page, f, path)) run->problem = "pas assez de place sur le disque";
  // the photo took its time
  else if(!_printer_is_there(print->info.printer.name)) run->problem = "imprimante introuvable";
  else if(!g_atomic_int_get(&run->stop) && !(run->sent = _hand_over(run, path)))
  {
    run->problem = "refusée par l’imprimante";
    run->detail = g_strdup(cupsLastErrorString());
  }
  // CUPS has made its own copy
  if(fd >= 0) g_unlink(path);
}

typedef struct _retry_t
{
  dt_app_print_t print;
  char *text, *detail;
} _retry_t;

static void _retry(gpointer data);

static gboolean _finished(gpointer data)
{
  _run_t *run = data;
  dt_app_progress_end(run->pill);
  _runs = g_list_remove(_runs, run);
  g_free(_last.text);
  dt_app_export_question_ends();
  if(run->problem)
  {
    _last.text = g_strdup_printf("%s non imprimée : %s", run->name, run->problem);
    // one order is kept for the button: some bytes if it is never clicked
    _retry_t *r = g_new0(_retry_t, 1);
    r->print = run->print;
    r->text = g_strdup(_last.text);
    r->detail = g_strdup(run->detail);
    dt_app_error(r->text, r->detail, _retry, r);
  }
  else if(!run->sent)
  {
    _last.text = g_strdup("Impression arrêtée : rien n’est parti à l’imprimante");
    dt_app_toast(_last.text);
  }
  else
  {
    _last.sent++;
    _last.text = g_strdup_printf("%s envoyée à l’imprimante %s", run->name, run->print.printer);
    dt_app_message_end(_last.message);
    _last.message = dt_app_message(_last.text, FALSE, NULL, NULL, NULL);
  }
  g_free(run->name);
  g_free(run->detail);
  g_free(run);
  return G_SOURCE_REMOVE;
}

static int32_t _work(dt_job_t *job)
{
  _run_t *run = dt_control_job_get_params(job);
  if(!g_atomic_int_get(&run->stop) && dt_control_running())
  {
    _format_t f = { 0 };
    _print(run, &f);
    g_free(f.pixels);
    if(run->sent)
    {
      // as darktable's print view
      char *tag = g_strdup_printf("darktable|printed|%s", run->print.info.printer.name);
      guint id = 0;
      dt_tag_new(tag, &id);
      if(dt_tag_attach(id, run->print.imgid, FALSE, FALSE))
        DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_TAG_CHANGED);
      dt_image_cache_set_print_timestamp(run->print.imgid);
      g_free(tag);
    }
  }
  g_idle_add(_finished, run);
  return 0;
}

static void _stop(gpointer data)
{
  if(g_list_find(_runs, data)) g_atomic_int_set(&((_run_t *)data)->stop, 1);
}

void dt_app_print_stop_all(void)
{
  for(const GList *l = _runs; l; l = g_list_next(l)) _stop(l->data);
}

void dt_app_print_start(const dt_app_print_t *print)
{
  if(dt_view_get_current() == DT_VIEW_DARKROOM) dt_dev_write_history(darktable.develop);
  _run_t *run = g_new0(_run_t, 1);
  run->print = *print;
  // CUPS is told that the colors are done, or that they are left to it
  g_strlcpy(run->print.info.printer.profile, print->icc, sizeof(run->print.info.printer.profile));
  const dt_image_t *image = dt_image_cache_get(print->imgid, 'r');
  run->name = g_strdup(image ? image->filename : "Photo");
  if(image) dt_image_cache_read_release(image);
  char *text = g_strdup_printf("Impression de %s…", run->name);
  run->pill = dt_app_progress_start(text, _stop, run);
  dt_app_progress_set(run->pill, -1.0);
  g_free(text);
  _runs = g_list_append(_runs, run);
  dt_job_t *job = dt_control_job_create(_work, "app print");
  dt_control_job_set_params(job, run, NULL);
  // after the exports: both compute whole photos
  dt_control_add_job(DT_JOB_QUEUE_USER_EXPORT, job);
}

static void _retry(gpointer data)
{
  _retry_t *r = data;
  if(dt_app_paste_unfinished())
  {
    // the click has closed it. First: it takes the place of a toast
    dt_app_error(r->text, r->detail, _retry, r);
    dt_app_paste_refuses();
    return;
  }
  dt_app_print_start(&r->print);
  g_free(r->text);
  g_free(r->detail);
  g_free(r);
}

gboolean dt_app_print_is_running(void)
{
  return _runs != NULL;
}

void dt_app_print_describe(GString *json)
{
  g_string_append_printf(json, "\"printing\":%d,\"sent\":%d,\"known\":%s,\"printed\":",
                         g_list_length(_runs), _last.sent, _p.known ? "true" : "false");
  dt_app_probe_string(json, _last.text ? _last.text : "");
  g_string_append(json, ",\"printers\":[");
  for(const GList *l = _p.printers; l; l = g_list_next(l))
  {
    dt_app_probe_string(json, ((dt_app_printer_t *)l->data)->info.name);
    if(l->next) g_string_append_c(json, ',');
  }
  g_string_append_c(json, ']');
}

#endif

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
