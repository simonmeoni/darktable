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

#include "gui/app/export/print.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/export/export_icc.h"
#include "gui/app/export/export_job.h"
#include "gui/app/export/export_names.h"
#include "gui/app/export/export_paper.h"
#include "gui/app/export/print_job.h"
#include "gui/app/export/print_names.h"
#include "gui/app/versions/versions_paste.h"
#include "common/image_cache.h"
#include "control/conf.h"
#include "control/control.h"
#include "control/jobs.h"
#include "develop/develop.h"
#include "views/view.h"

#ifndef DT_APP_PRINT

void dt_app_print_look(void (*changed)(void))
{
}

dt_app_print_state_t dt_app_print_state(void)
{
  return DT_APP_PRINT_IMPOSSIBLE;
}

void dt_app_print_open(const dt_imgid_t imgid)
{
}

void dt_app_print_register(void)
{
}

#else

#define CONF "app/print/"

enum { SIZE_PAGE, SIZE_10, SIZE_13, SIZE_20, SIZE_OTHER, SIZES };
static const char *const _sizes[] = { "La plus grande possible", "15 × 10 cm", "18 × 13 cm",
                                      "30 × 20 cm", "Autre taille…" };
static const double _margins_mm[] = { 0.0, 5.0, 10.0, 20.0, 30.0 };
static const char *const _margins[] = { "Sans marge", "5 mm", "1 cm", "2 cm", "3 cm" };
static const char *const _colors[] = { "Gérée par l’imprimante (sRGB)", "Profil du papier (ICC)" };
static const char *const _intents[] = { "Perceptif", "Colorimétrie relative", "Saturation",
                                        "Colorimétrie absolue" };
static const char *const _sharpenings[] = { "Aucune", "Papier mat", "Papier brillant" };
static const dt_app_export_sharpen_t _sharpen_kinds[] =
  { DT_APP_EXPORT_SHARPEN_NONE, DT_APP_EXPORT_SHARPEN_MATTE, DT_APP_EXPORT_SHARPEN_GLOSSY };

static struct
{
  dt_app_print_t print;
  int photo_width, photo_height; // 0 until they are known
  int number;                    // of the photo whose size is asked
  int size, intent_kind;
  gboolean setting;
  void (*changed)(void);
  GtkWidget *page, *printer_place, *paper_place, *medium_field, *medium_place, *size_list,
    *size_entry, *margin, *color, *icc_text, *icc_problem, *icc, *intent_field, *intent, *sharpen,
    *note, *problem, *go;
} _s;

/* ---- printers ---- */

static const dt_app_printer_t *_printer(void)
{
  const GList *all = dt_app_printers(NULL);
  for(const GList *l = all; l; l = g_list_next(l))
    if(!strcmp(((dt_app_printer_t *)l->data)->info.name, _s.print.info.printer.name)) return l->data;
  return NULL;
}

dt_app_print_state_t dt_app_print_state(void)
{
  gboolean known = FALSE;
  const GList *all = dt_app_printers(&known);
  return all ? DT_APP_PRINT_READY : known ? DT_APP_PRINT_NO_PRINTER : DT_APP_PRINT_SEARCHING;
}

/* ---- what is shown ---- */

static void _show_text(GtkWidget *label,
                       const char *text)
{
  gtk_label_set_text(GTK_LABEL(label), text ? text : "");
  gtk_widget_set_visible(label, text != NULL);
}

static void _update(void)
{
  if(_s.setting) return;
  dt_app_print_t *p = &_s.print;
  dt_app_export_size_t size = { .unit = DT_APP_EXPORT_CM };
  const gboolean size_ok = _s.size != SIZE_OTHER
    || (dt_app_export_size_parse(gtk_entry_get_text(GTK_ENTRY(_s.size_entry)), &size)
        && size.unit == DT_APP_EXPORT_CM);
  if(_s.size == SIZE_OTHER)
  {
    p->width = size.width;
    p->height = size.height;
  }
  const dt_app_printer_t *printer = _printer();
  dt_images_box page;
  const gboolean measured = _s.photo_width > 0 && _s.photo_height > 0;
  const gboolean fits = printer && size_ok && measured
                        && dt_app_print_layout(p, _s.photo_width, _s.photo_height, &page);
  _show_text(_s.problem, !printer ? "L’imprimante n’est plus là."
             : !size_ok ? "Écris une taille comme « 24 × 16 cm »."
             : measured && !fits ? "La photo ne tient pas sur ce papier avec ces marges." : NULL);
  gtk_widget_set_sensitive(_s.go, fits);
  if(fits) dt_app_export_focus(_s.go);
  gtk_widget_set_visible(_s.size_entry, _s.size == SIZE_OTHER);
  const char *profile = dt_app_export_icc_text(p->icc);
  _show_text(_s.icc_text, profile);
  gtk_widget_set_visible(_s.icc, profile != NULL);
  gtk_widget_set_visible(_s.intent_field, profile != NULL);

  char *note = NULL;
  if(fits)
  {
    const dt_image_box *box = &page.box[0];
    const double mm = 25.4 / p->info.printer.resolution;
    char *w = dt_app_print_cm_text(mm * box->print.width), *h = dt_app_print_cm_text(mm * box->print.height);
    const dt_printer_info_t *info = &p->info.printer;
    // of the paper that the printer takes by default
    const gboolean borderless = dt_app_print_is_borderless(p->info.paper.name)
                                || dt_app_print_is_borderless(p->info.paper.common_name);
    const double least = borderless ? 0.0 : MAX(MAX(info->hw_margin_left, info->hw_margin_right),
                                                MAX(info->hw_margin_top, info->hw_margin_bottom));
    note = g_strdup_printf("Photo de %s × %s cm, à %d dpi.%s", w, h, info->resolution,
                           p->info.page.margin_top + 0.05 < least
                             ? " Cette imprimante laisse un bord blanc : elle peut couper la photo." : "");
    g_free(w);
    g_free(h);
  }
  _show_text(_s.note, note);
  g_free(note);
  gtk_widget_queue_draw(_s.page);
}

static gboolean _page_draw(GtkWidget *widget,
                           cairo_t *cr,
                           gpointer data)
{
  const int width = gtk_widget_get_allocated_width(widget);
  const int height = gtk_widget_get_allocated_height(widget);
  dt_images_box page;
  // the page alone when the photo does not fit
  const gboolean fits = _s.photo_width > 0 && _printer()
                        && dt_app_print_layout(&_s.print, _s.photo_width, _s.photo_height, &page);
  const dt_print_info_t *info = &_s.print.info;
  const double page_width = info->page.landscape ? info->paper.height : info->paper.width;
  const double page_height = info->page.landscape ? info->paper.width : info->paper.height;
  if(page_width <= 0.0 || page_height <= 0.0) return FALSE;
  const double scale = MIN((width - 2) / page_width, (height - 2) / page_height); // pixels for a mm
  cairo_translate(cr, (width - scale * page_width) / 2.0, (height - scale * page_height) / 2.0);
  cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
  cairo_rectangle(cr, 0.0, 0.0, scale * page_width, scale * page_height);
  cairo_fill(cr);
  if(!fits) return FALSE;

  // the place in the PDF, counted from the bottom of the page
  const dt_image_pos *at = &page.box[0].print;
  const double dot = scale * 25.4 / info->printer.resolution;
  const double w = dot * at->width, h = dot * at->height;
  cairo_translate(cr, dot * at->x, scale * page_height - dot * at->y - h);
  cairo_rectangle(cr, 0.0, 0.0, w, h);
  cairo_surface_t *surface = NULL;
  dt_view_image_get_surface(_s.print.imgid, MAX(w, 1.0), MAX(h, 1.0), &surface, FALSE);
  if(!surface)
  {
    dt_app_set_source_color(cr, widget, "app_muted", 1.0);
    cairo_fill(cr);
    return FALSE;
  }
  double sx = 1.0, sy = 1.0;
  cairo_surface_get_device_scale(surface, &sx, &sy);
  cairo_clip(cr);
  cairo_scale(cr, w * sx / cairo_image_surface_get_width(surface),
              h * sy / cairo_image_surface_get_height(surface));
  cairo_set_source_surface(cr, surface, 0.0, 0.0);
  cairo_paint(cr);
  cairo_surface_destroy(surface);
  return FALSE;
}

/* ---- lists that depend on the printer ---- */

static void _put_list(GtkWidget *place,
                      GPtrArray *labels,
                      const int active,
                      dt_app_choice_t chosen,
                      const char *name)
{
  GtkWidget *old = gtk_bin_get_child(GTK_BIN(place));
  if(old) gtk_widget_destroy(old);
  GtkWidget *list = dt_app_list_new((const char *const *)labels->pdata, labels->len, active, chosen,
                                    NULL);
  gtk_widget_set_name(list, name);
  gtk_widget_set_hexpand(list, TRUE);
  gtk_container_add(GTK_CONTAINER(place), list);
  gtk_widget_show_all(place);
}

static void _paper_chosen(const int index,
                          gpointer data)
{
  const dt_app_printer_t *printer = _printer();
  const dt_paper_info_t *paper = printer ? g_list_nth_data(printer->papers, index) : NULL;
  if(!paper) return;
  _s.print.info.paper = *paper;
  dt_conf_set_string(CONF "paper", paper->name);
  _update();
}

static void _medium_chosen(const int index,
                           gpointer data)
{
  const dt_app_printer_t *printer = _printer();
  const dt_medium_info_t *medium = printer ? g_list_nth_data(printer->media, index) : NULL;
  if(!medium) return;
  _s.print.info.medium = *medium;
  dt_conf_set_string(CONF "medium", medium->name);
}

static int _wanted_paper(const dt_app_printer_t *printer)
{
  // the one of last time, else A4, else the first one
  char *name = dt_conf_get_string(CONF "paper");
  int a4 = -1, i = 0;
  for(const GList *l = printer->papers; l; l = g_list_next(l), i++)
  {
    const dt_paper_info_t *paper = l->data;
    if(!g_strcmp0(paper->name, name)) break;
    if(a4 < 0 && (!strcmp(paper->common_name, "A4") || !strcmp(paper->name, "A4"))) a4 = i;
  }
  g_free(name);
  return i < g_list_length(printer->papers) ? i : MAX(a4, 0);
}

static void _set_printer(const dt_app_printer_t *printer)
{
  _s.print.info.printer = printer->info;
  g_strlcpy(_s.print.printer, printer->label, sizeof(_s.print.printer));
  _s.print.info.printer.intent = _s.intent_kind;
  GPtrArray *labels = g_ptr_array_new_with_free_func(g_free);
  for(const GList *l = printer->papers; l; l = g_list_next(l))
  {
    const dt_paper_info_t *paper = l->data;
    char *text = dt_app_print_paper_text(paper->common_name, paper->width, paper->height);
    // two papers of the same size: only their name tells them apart
    for(int i = 0; i < labels->len; i++)
      if(!strcmp(g_ptr_array_index(labels, i), text))
      {
        char *longer = g_strdup_printf("%s, %s", text, paper->common_name);
        g_free(text);
        text = longer;
        break;
      }
    g_ptr_array_add(labels, text);
  }
  const int paper = _wanted_paper(printer);
  _s.print.info.paper = *(dt_paper_info_t *)g_list_nth_data(printer->papers, paper);
  _put_list(_s.paper_place, labels, paper, _paper_chosen, "app-imprimer-paper");
  g_ptr_array_set_size(labels, 0);

  char *name = dt_conf_get_string(CONF "medium");
  int medium = 0, i = 0;
  memset(&_s.print.info.medium, 0, sizeof(dt_medium_info_t));
  for(const GList *l = printer->media; l; l = g_list_next(l), i++)
  {
    const dt_medium_info_t *m = l->data;
    if(!g_strcmp0(m->name, name)) medium = i;
    g_ptr_array_add(labels, g_strdup(m->common_name));
  }
  g_free(name);
  gtk_widget_set_visible(_s.medium_field, printer->media != NULL);
  if(printer->media)
  {
    _s.print.info.medium = *(dt_medium_info_t *)g_list_nth_data(printer->media, medium);
    _put_list(_s.medium_place, labels, medium, _medium_chosen, "app-imprimer-medium");
  }
  g_ptr_array_free(labels, TRUE);
}

static void _printer_chosen(const int index,
                            gpointer data)
{
  const dt_app_printer_t *printer = g_list_nth_data((GList *)dt_app_printers(NULL), index);
  if(!printer) return;
  dt_conf_set_string(CONF "printer", printer->info.name);
  _set_printer(printer);
  _update();
}

static void _fill_printers(void)
{
  const GList *all = dt_app_printers(NULL);
  if(!all) return;
  char *name = dt_conf_get_string(CONF "printer");
  GPtrArray *labels = g_ptr_array_new_with_free_func(g_free);
  int active = 0, i = 0;
  for(const GList *l = all; l; l = g_list_next(l), i++)
  {
    const dt_app_printer_t *printer = l->data;
    if(!g_strcmp0(printer->info.name, name)) active = i;
    g_ptr_array_add(labels, g_strdup(printer->label));
  }
  g_free(name);
  _put_list(_s.printer_place, labels, active, _printer_chosen, "app-imprimer-printer");
  g_ptr_array_free(labels, TRUE);
  _set_printer(g_list_nth_data((GList *)all, active));
}

static void _printers_changed(void)
{
  // the lists of an open sheet point to the printers of before
  if(!g_strcmp0(dt_app_sheet_current(), "imprimer"))
  {
    _fill_printers();
    _update();
  }
  if(_s.changed) _s.changed();
}

void dt_app_print_look(void (*changed)(void))
{
  _s.changed = changed;
  dt_app_print_search(_printers_changed);
}

/* ---- what is chosen ---- */

static void _size_chosen(const int index,
                         gpointer data)
{
  static const double sizes[][2] = { { 0.0, 0.0 }, { 15.0, 10.0 }, { 18.0, 13.0 }, { 30.0, 20.0 } };
  _s.size = index;
  if(index != SIZE_OTHER)
  {
    _s.print.width = sizes[index][0];
    _s.print.height = sizes[index][1];
  }
  _update();
  if(index == SIZE_OTHER) gtk_widget_grab_focus(_s.size_entry);
}

static void _size_edited(GtkEditable *entry,
                         gpointer data)
{
  _update();
}

static void _set_margin(const int index)
{
  dt_page_setup_t *page = &_s.print.info.page;
  page->margin_top = page->margin_bottom = page->margin_left = page->margin_right = _margins_mm[index];
}

static void _margin_chosen(const int index,
                           gpointer data)
{
  _set_margin(index);
  _update();
}

static void _use_icc(void)
{
  char *name = dt_app_export_paper_icc();
  g_strlcpy(_s.print.icc, name, sizeof(_s.print.icc));
  g_free(name);
}

static void _color_chosen(const int index,
                          gpointer data)
{
  _show_text(_s.icc_problem, NULL);
  _s.print.icc[0] = '\0';
  if(index) _use_icc();
  if(index && !_s.print.icc[0])
  {
    if(dt_app_export_paper_choose_icc(_s.icc_problem)) _use_icc();
    else dt_app_list_set(_s.color, 0);
  }
  _update();
}

static void _icc_change(gpointer data)
{
  if(dt_app_export_paper_choose_icc(_s.icc_problem)) _use_icc();
  _update();
}

static void _intent_chosen(const int index,
                           gpointer data)
{
  _s.intent_kind = index;
  _s.print.info.printer.intent = index;
}

static void _sharpen_chosen(const int index,
                            gpointer data)
{
  _s.print.sharpen = _sharpen_kinds[index];
  if(index) dt_conf_set_bool(DT_APP_EXPORT_PAPER_GLOSSY, index == 2);
}

static void _cancel(gpointer data)
{
  dt_app_sheet_close();
}

static void _go(gpointer data)
{
  if(dt_app_paste_refuses()) return;
  dt_app_print_start(&_s.print);
  dt_app_sheet_close();
}

/* ---- the size of the photo ---- */

typedef struct _measure_t
{
  int number, width, height;
  dt_imgid_t imgid;
} _measure_t;

static gboolean _measured(gpointer data)
{
  const _measure_t *m = data;
  if(m->number == _s.number)
  {
    _s.photo_width = m->width;
    _s.photo_height = m->height;
    _update();
  }
  return G_SOURCE_REMOVE;
}

static int32_t _measure_work(dt_job_t *job)
{
  _measure_t *m = g_new(_measure_t, 1);
  *m = *(_measure_t *)dt_control_job_get_params(job);
  // it may have to read the photo and all its settings
  dt_app_export_photo_size(m->imgid, &m->width, &m->height);
  g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, _measured, m, g_free);
  return 0;
}

/* ---- the sheet ---- */

static GtkWidget *_named(GtkWidget *widget,
                         const char *name)
{
  gtk_widget_set_name(widget, name);
  gtk_widget_set_hexpand(widget, TRUE);
  return widget;
}

static GtkWidget *_field_new(const char *label,
                             GtkWidget *widget)
{
  GtkWidget *field = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  dt_gui_box_add(field, dt_app_text_new(label, DT_APP_TEXT_MUTED), widget);
  return field;
}

static GtkWidget *_place_new(void)
{
  // a GtkBin without a look nor a window
  GtkWidget *place = gtk_event_box_new();
  gtk_event_box_set_visible_window(GTK_EVENT_BOX(place), FALSE);
  return place;
}

static GtkWidget *_wrapped_new(const char *name,
                               const dt_app_text_t kind)
{
  GtkWidget *label = _named(dt_app_text_new("", kind), name);
  gtk_label_set_line_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
  gtk_label_set_width_chars(GTK_LABEL(label), 44);
  gtk_label_set_max_width_chars(GTK_LABEL(label), 44);
  return label;
}

static GtkWidget *_list_new(const char *const *labels,
                            const int n,
                            dt_app_choice_t chosen,
                            const char *name)
{
  return _named(dt_app_list_new(labels, n, 0, chosen, NULL), name);
}

static GtkWidget *_build(void)
{
  _s.setting = TRUE; // until _opened()
  _s.page = _named(gtk_drawing_area_new(), "app-imprimer-page");
  gtk_widget_set_size_request(_s.page, 320, 340);
  gtk_widget_set_valign(_s.page, GTK_ALIGN_START);
  g_signal_connect(_s.page, "draw", G_CALLBACK(_page_draw), NULL);
  atk_object_set_name(gtk_widget_get_accessible(_s.page), "Aperçu de la page");
  _s.note = _wrapped_new("app-imprimer-note", DT_APP_TEXT_MUTED);
  _s.problem = _wrapped_new("app-imprimer-problem", DT_APP_TEXT_ATTENTION);
  GtkWidget *left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  dt_gui_box_add(left, _s.page, _s.note, _s.problem);

  _s.printer_place = _place_new();
  _s.paper_place = _place_new();
  _s.medium_place = _place_new();
  _s.medium_field = _field_new("Type de papier", _s.medium_place);
  _s.size_list = _list_new(_sizes, SIZES, _size_chosen, "app-imprimer-size");
  _s.size_entry = _named(gtk_entry_new(), "app-imprimer-size-text");
  gtk_entry_set_width_chars(GTK_ENTRY(_s.size_entry), 8);
  gtk_entry_set_text(GTK_ENTRY(_s.size_entry), "24 × 16 cm");
  g_signal_connect(_s.size_entry, "changed", G_CALLBACK(_size_edited), NULL);
  dt_app_export_entry_keys(_s.size_entry, &_s.go);
  _s.margin = _list_new(_margins, G_N_ELEMENTS(_margins), _margin_chosen, "app-imprimer-margin");
  _s.color = _list_new(_colors, G_N_ELEMENTS(_colors), _color_chosen, "app-imprimer-color");
  _s.icc_text = _wrapped_new("app-imprimer-icc-text", DT_APP_TEXT_MUTED);
  _s.icc_problem = _wrapped_new("app-imprimer-icc-problem", DT_APP_TEXT_ATTENTION);
  _s.icc = _named(dt_app_button_new("Changer de profil…", _icc_change, NULL), "app-imprimer-icc");
  gtk_widget_set_hexpand(_s.icc, FALSE);
  gtk_widget_set_halign(_s.icc, GTK_ALIGN_START);
  _s.intent = _list_new(_intents, G_N_ELEMENTS(_intents), _intent_chosen, "app-imprimer-intent");
  _s.intent_field = _field_new("Mode de rendu", _s.intent);
  _s.sharpen = _list_new(_sharpenings, G_N_ELEMENTS(_sharpenings), _sharpen_chosen,
                         "app-imprimer-sharpen");
  GtkWidget *right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  dt_gui_box_add(right, _field_new("Imprimante", _s.printer_place),
                 _field_new("Papier", _s.paper_place), _s.medium_field,
                 _field_new("Marges", _s.margin), _field_new("Taille de la photo", _s.size_list),
                 _s.size_entry, _field_new("Couleur", _s.color), _s.icc_problem, _s.icc_text, _s.icc,
                 _s.intent_field, _field_new("Netteté de sortie", _s.sharpen));

  GtkWidget *columns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 22);
  gtk_box_set_homogeneous(GTK_BOX(columns), TRUE);
  dt_gui_box_add(columns, left, right);
  dt_gui_add_class(columns, "app-exporter");
  gtk_widget_show_all(columns);
  GtkWidget *const parts[] = { _s.note, _s.problem, _s.medium_field, _s.size_entry, _s.icc_problem,
                               _s.icc_text, _s.icc, _s.intent_field };
  for(int i = 0; i < G_N_ELEMENTS(parts); i++) gtk_widget_set_no_show_all(parts[i], TRUE);
  return columns;
}

static GtkWidget *_build_footer(void)
{
  _s.go = dt_app_primary_button_new("Imprimer", _go, NULL);
  gtk_widget_set_name(_s.go, "app-imprimer-go");
  GtkWidget *cancel = dt_app_button_new("Annuler", _cancel, NULL);
  gtk_widget_set_name(cancel, "app-imprimer-cancel");
  return dt_app_row_new(cancel, _s.go, NULL);
}

static void _opened(gpointer data)
{
  _s.setting = TRUE;
  memset(&_s.print, 0, sizeof(_s.print));
  dt_init_print_info(&_s.print.info);
  _s.print.imgid = GPOINTER_TO_INT(data);
  _s.photo_width = _s.photo_height = 0;
  _s.size = SIZE_PAGE;
  dt_app_list_set(_s.size_list, SIZE_PAGE);
  dt_app_list_set(_s.margin, 2);
  _set_margin(2);
  _use_icc();
  dt_app_list_set(_s.color, _s.print.icc[0] ? 1 : 0);
  _s.intent_kind = DT_INTENT_PERCEPTUAL;
  dt_app_list_set(_s.intent, DT_INTENT_PERCEPTUAL);
  const int sharpen = dt_conf_get_bool(DT_APP_EXPORT_PAPER_GLOSSY) ? 2 : 1;
  dt_app_list_set(_s.sharpen, sharpen);
  _s.print.sharpen = _sharpen_kinds[sharpen];
  _show_text(_s.icc_problem, NULL);
  _fill_printers();

  const dt_image_t *image = dt_image_cache_get(_s.print.imgid, 'r');
  char *title = g_strdup_printf("Imprimer %s", image ? image->filename : "");
  if(image) dt_image_cache_read_release(image);
  dt_app_sheet_set_title("imprimer", title);
  g_free(title);

  // measured from the settings of the library
  if(dt_view_get_current() == DT_VIEW_DARKROOM) dt_dev_write_history(darktable.develop);
  _measure_t *m = g_new0(_measure_t, 1);
  m->number = ++_s.number;
  m->imgid = _s.print.imgid;
  dt_job_t *job = dt_control_job_create(_measure_work, "app print size");
  dt_control_job_set_params(job, m, g_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_BG, job);
  _s.setting = FALSE;
  _update();
}

void dt_app_print_open(const dt_imgid_t imgid)
{
  if(dt_app_print_state() == DT_APP_PRINT_READY && dt_is_valid_imgid(imgid))
    dt_app_sheet_open("imprimer", GINT_TO_POINTER(imgid));
}

static void _probe(const char *argument,
                   GString *answer)
{
  g_string_append(answer, "{\"lists\":[");
  GtkWidget *const places[] = { _s.printer_place, _s.paper_place, _s.medium_place };
  for(int i = 0; i < G_N_ELEMENTS(places); i++)
  {
    GtkWidget *list = places[i] ? gtk_bin_get_child(GTK_BIN(places[i])) : NULL;
    char *text = list ? gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(list)) : NULL;
    if(i) g_string_append_c(answer, ',');
    dt_app_probe_string(answer, text ? text : "");
    g_free(text);
  }
  g_string_append(answer, "],");
  dt_app_print_describe(answer);
  g_string_append_c(answer, '}');
}

void dt_app_print_register(void)
{
  static const dt_app_sheet_t sheet =
  {
    .id = "imprimer",
    .title = "Imprimer",
    .wide = TRUE,
    .build = _build,
    .build_footer = _build_footer,
    .opened = _opened,
  };
  dt_app_register_sheet(&sheet);
  dt_app_probe_connect("print", _probe);
}

#endif

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
