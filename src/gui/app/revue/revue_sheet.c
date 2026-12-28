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

#include "gui/app/revue/revue_sheet.h"
#include "gui/app/app_shell.h"
#include "gui/app/revue/revue_mosaic.h"
#include "gui/gtk.h"

#include <stdlib.h>

#define SIZE 88
#define ACROSS (2 * SIZE + 2)
#define DOWN (SIZE + 20)
// about ten windows of them
#define KEPT 300

static struct
{
  GtkWidget *note, *keep, *cancel;
  dt_app_mosaic_t tiles;
  dt_app_pairs_t pairs;
  GHashTable *drawn; // number of the pair -> cairo_surface_t
} _p;

int dt_app_pairs_size(void)
{
  return SIZE * gtk_widget_get_scale_factor(dt_ui_main_window(darktable.gui->ui));
}

static void _count(void)
{
  gchar *label = _p.pairs.keep ? _p.pairs.keep(_p.pairs.list, _p.pairs.count) : NULL;
  gtk_widget_set_sensitive(_p.keep, label != NULL);
  if(label) gtk_button_set_label(GTK_BUTTON(_p.keep), label);
  g_free(label);
}

static cairo_surface_t *_surface(const int index)
{
  cairo_surface_t *surface = g_hash_table_lookup(_p.drawn, GINT_TO_POINTER(index));
  if(surface) return surface;
  if(g_hash_table_size(_p.drawn) >= KEPT) g_hash_table_remove_all(_p.drawn);
  const dt_app_pair_t *p = _p.pairs.list + index;
  const int size = p->picture ? SIZE * gtk_widget_get_scale_factor(_p.tiles.area) : p->size;
  uint32_t *own = p->picture ? g_new(uint32_t, 2 * (size_t)size * size) : NULL;
  if(own) dt_app_picture_draw(p->picture, p->patch, size, own, own + (size_t)size * size);
  const uint32_t *both = own ? own : p->pixels;
  surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, size, 2 * size);
  uint8_t *to = cairo_image_surface_get_data(surface);
  const int stride = cairo_image_surface_get_stride(surface);
  for(int y = 0; y < 2 * size; y++) memcpy(to + (size_t)stride * y, both + (size_t)size * y, 4 * size);
  cairo_surface_mark_dirty(surface);
  cairo_surface_set_device_scale(surface, (double)size / SIZE, (double)size / SIZE);
  g_free(own);
  g_hash_table_insert(_p.drawn, GINT_TO_POINTER(index), surface);
  return surface;
}

static void _draw(cairo_t *cr,
                  GtkWidget *area,
                  const int index)
{
  const dt_app_pair_t *p = _p.pairs.list + index;
  cairo_surface_t *surface = _surface(index);
  for(int after = 0; after < 2; after++)
  {
    cairo_save(cr);
    cairo_rectangle(cr, after * (SIZE + 2), 0, SIZE, SIZE);
    cairo_clip(cr);
    cairo_set_source_surface(cr, surface, after * (SIZE + 2), -after * SIZE);
    cairo_paint_with_alpha(cr, p->refused ? 0.3 : 1.0);
    cairo_restore(cr);
  }
  if(p->refused)
  {
    cairo_move_to(cr, 6, SIZE - 6);
    cairo_line_to(cr, ACROSS - 6, 6);
    dt_app_set_source_color(cr, area, "app_muted", 1.0);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
  }
  PangoLayout *text = gtk_widget_create_pango_layout(area, p->refused ? "Refusée"
                                                           : p->unsure ? "À vérifier" : _p.pairs.sure);
  dt_app_set_source_color(cr, area, p->unsure && !p->refused ? "app_text" : "app_muted", 1.0);
  cairo_move_to(cr, 0, SIZE + 2);
  pango_cairo_show_layout(cr, text);
  g_object_unref(text);
}

static const char *_group(const int index)
{
  const dt_app_pair_t *p = _p.pairs.list + index;
  return !index || p[-1].group != p->group ? p->name : NULL;
}

static void _clicked(const int index)
{
  _p.pairs.list[index].refused = !_p.pairs.list[index].refused;
  _count();
}

// all of the range becomes what the last one clicked is
static void _range(const int from,
                   const int to)
{
  const gboolean refused = _p.pairs.list[from].refused;
  for(int i = MIN(from, to); i <= MAX(from, to); i++) _p.pairs.list[i].refused = refused;
  _count();
}

static GtkWidget *_build(void)
{
  static const dt_app_mosaic_kind_t kind = { .name = "app-planche-area", .width = ACROSS, .height = DOWN,
                                            .group = _group, .draw = _draw, .clicked = _clicked,
                                            .range = _range };
  _p.note = dt_app_text_new("", DT_APP_TEXT_NORMAL);
  gtk_widget_set_name(_p.note, "app-planche-note");
  GtkWidget *box = dt_gui_vbox(
    dt_app_text_new("Avant à gauche, après à droite, les moins sûres en premier. Clique pour refuser, "
                    "Maj + clic pour une plage.", DT_APP_TEXT_MUTED),
    _p.note, dt_app_mosaic_new(&_p.tiles, &kind));
  dt_gui_add_class(box, "app-revue-planche");
  gtk_widget_show_all(box);
  gtk_widget_set_no_show_all(_p.note, TRUE);
  return box;
}

static void _cancel_clicked(gpointer data)
{
  void (*back)(void) = _p.pairs.back;
  dt_app_sheet_close();
  if(back) back();
}

static void _keep_clicked(gpointer data)
{
  if(_p.pairs.kept) _p.pairs.kept(_p.pairs.list, _p.pairs.count);
  dt_app_sheet_close();
}

static GtkWidget *_build_footer(void)
{
  _p.keep = dt_app_primary_button_new("Garder", _keep_clicked, NULL);
  gtk_widget_set_name(_p.keep, "app-planche-keep");
  _p.cancel = dt_app_button_new("Annuler", _cancel_clicked, NULL);
  gtk_widget_set_name(_p.cancel, "app-planche-cancel");
  return dt_app_row_new(_p.cancel, _p.keep, NULL);
}

static void _opened(gpointer data)
{
  dt_app_sheet_set_title("planche", _p.pairs.title);
  gtk_label_set_text(GTK_LABEL(_p.note), _p.pairs.note ? _p.pairs.note : "");
  gtk_widget_set_visible(_p.note, _p.pairs.note != NULL);
  gtk_button_set_label(GTK_BUTTON(_p.cancel), _p.pairs.back ? "Retour" : "Annuler");
  dt_app_mosaic_set(&_p.tiles, _p.pairs.count);
  _count();
}

static void _closed(void)
{
  dt_app_mosaic_set(&_p.tiles, 0);
  g_hash_table_remove_all(_p.drawn);
  void (*closed)(void) = _p.pairs.closed;
  g_free(_p.pairs.list);
  g_free(_p.pairs.note);
  _p.pairs = (dt_app_pairs_t){ 0 };
  if(closed) closed();
}

static int _least_sure(const void *a,
                       const void *b)
{
  const dt_app_pair_t *p = a, *q = b;
  if(p->group != q->group) return p->group - q->group;
  if(p->unsure != q->unsure) return q->unsure - p->unsure;
  if(p->score != q->score) return p->score > q->score ? 1 : -1;
  return p->index - q->index;
}

void dt_app_pairs_open(const dt_app_pairs_t *pairs)
{
  // what was open is closed first: it would take this one with it
  dt_app_sheet_close();
  _p.pairs = *pairs;
  if(_p.pairs.count) qsort(_p.pairs.list, _p.pairs.count, sizeof(dt_app_pair_t), _least_sure);
  dt_app_sheet_open("planche", NULL);
}

void dt_app_pairs_describe(GString *json)
{
  int refused = 0, unsure = 0;
  for(int i = 0; i < _p.pairs.count; i++)
  {
    refused += _p.pairs.list[i].refused;
    unsure += _p.pairs.list[i].unsure;
  }
  g_string_append_printf(json, "{\"count\":%d,\"refused\":%d,\"unsure\":%d,\"columns\":%d,\"ms\":%d}",
                         _p.pairs.count, refused, unsure, _p.tiles.columns, (int)(_p.tiles.longest / 1000));
}

void dt_app_pairs_register(void)
{
  static const dt_app_sheet_t sheet =
  {
    .id = "planche",
    .title = "Planche de contrôle",
    .wide = TRUE,
    .build = _build,
    .build_footer = _build_footer,
    .opened = _opened,
    .closed = _closed,
  };
  _p.drawn = g_hash_table_new_full(NULL, NULL, NULL, (GDestroyNotify)cairo_surface_destroy);
  dt_app_register_sheet(&sheet);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
