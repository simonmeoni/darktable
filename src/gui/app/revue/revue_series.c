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

#include "gui/app/revue/revue_series.h"
#include "common/database.h"
#include "common/debug.h"
#include "gui/app/app_shell.h"
#include "gui/app/revue/revue_batch.h"
#include "gui/app/revue/revue_sheet.h"
#include "gui/app/revue/revue_mosaic.h"
#include "gui/gtk.h"
#include "views/view.h"

#define WIDTH 118
#define HEIGHT 80

typedef struct _photo_t
{
  dt_imgid_t imgid;
  char *name;
  gboolean chosen;
} _photo_t;

static struct
{
  GtkWidget *text, *none, *next;
  dt_app_mosaic_t tiles;
  GArray *photos; // _photo_t
  dt_app_correction_t *places;
  int count;
  dt_app_batch_t *batch;
  gboolean applied, waiting;
} _s;

/* ---- the photos ---- */

static void _name_free(gpointer photo)
{
  g_free(((_photo_t *)photo)->name);
}

// those of the grid, of the same camera and size. 256: see versions_store.h
static void _list_photos(const dt_imgid_t imgid)
{
  g_array_set_size(_s.photos, 0);
  sqlite3_stmt *stmt;
  // clang-format off
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT i.id, i.filename FROM memory.collected_images AS c"
                              " JOIN main.images AS i ON i.id = c.imgid"
                              " JOIN main.images AS o ON o.id = ?1"
                              " WHERE i.id != o.id AND i.width = o.width AND i.height = o.height"
                              "   AND i.maker_id IS o.maker_id AND i.model_id IS o.model_id"
                              "   AND (i.flags & 256) = 0"
                              " ORDER BY c.rowid",
                              -1, &stmt, NULL);
  // clang-format on
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, imgid);
  while(sqlite3_step(stmt) == SQLITE_ROW)
  {
    const _photo_t photo = { sqlite3_column_int(stmt, 0), g_strdup((const char *)sqlite3_column_text(stmt, 1)),
                             TRUE };
    g_array_append_val(_s.photos, photo);
  }
  sqlite3_finalize(stmt);
}

static int _chosen(void)
{
  int n = 0;
  for(guint i = 0; i < _s.photos->len; i++) n += g_array_index(_s.photos, _photo_t, i).chosen;
  return n;
}

/* ---- the corrections ---- */

static void _open_sheet(void)
{
  dt_app_sheet_open("serie", NULL);
}

static gchar *_apply_label(const dt_app_pair_t *list,
                           const int count)
{
  // those of a photo are together
  int photos = 0, last = -1;
  for(int i = 0; i < count; i++)
    if(!list[i].refused && list[i].group != last)
    {
      photos++;
      last = list[i].group;
    }
  return photos ? g_strdup_printf("Appliquer à %d photo%s", photos, photos > 1 ? "s" : "") : NULL;
}

static void _apply(const dt_app_pair_t *list,
                   const int count)
{
  for(int i = 0; i < count; i++)
  {
    const dt_app_batch_photo_t *photo = g_ptr_array_index(_s.batch->photos, list[i].group);
    photo->refused[list[i].index] = list[i].refused;
  }
  _s.applied = TRUE;
}

static void _show_pairs(gpointer data);

static void _offer(dt_app_batch_t *batch)
{
  _s.batch = batch;
  _s.waiting = TRUE;
  dt_app_message("Les corrections de la série sont prêtes à contrôler", FALSE, "Contrôler", _show_pairs, NULL);
}

static void _checked(void)
{
  dt_app_batch_t *batch = _s.batch;
  _s.batch = NULL;
  if(_s.applied && dt_app_batch_must_wait())
  {
    // what was checked is kept for later. First: it takes the place of a toast
    _offer(batch);
    dt_app_batch_refuses();
  }
  else if(_s.applied)
    dt_app_batch_apply(batch);
  else
    dt_app_batch_free(batch);
  _s.applied = FALSE;
}

static gchar *_note(const dt_app_batch_t *batch)
{
  GString *text = g_string_new(NULL), *names = g_string_new(NULL);
  int unreadable = 0, lost = 0, already = 0;
  for(guint i = 0; i < batch->photos->len; i++)
  {
    const dt_app_batch_photo_t *photo = g_ptr_array_index(batch->photos, i);
    already += photo->already;
    if(photo->unreadable)
    {
      if(unreadable++ < 5) g_string_append_printf(names, "%s%s", unreadable > 1 ? ", " : "", photo->name);
      continue;
    }
    for(int k = 0; k < photo->count; k++) lost += !photo->list[k].found;
  }
  if(unreadable)
  {
    g_string_append_printf(text, unreadable > 1 ? "%d photos illisibles, laissées comme elles sont : %s"
                                                : "%d photo illisible, laissée comme elle est : %s",
                           unreadable, names->str);
    g_string_append(text, unreadable > 5 ? "… " : ". ");
  }
  if(lost)
    g_string_append_printf(text, "%d position%s sans rien de propre autour à copier : à faire à la main. ", lost,
                           lost > 1 ? "s" : "");
  if(already) g_string_append_printf(text, "%d position%s déjà corrigée%s. ", already, already > 1 ? "s" : "",
                                     already > 1 ? "s" : "");
  g_string_free(names, TRUE);
  if(text->len) g_string_truncate(text, text->len - 1);
  return g_string_free(text, !text->len);
}

static void _show_pairs(gpointer data)
{
  if(!_s.waiting) return;
  _s.waiting = FALSE;
  const dt_app_batch_t *batch = _s.batch;
  dt_app_pairs_t pairs = { .title = "Contrôler avant d’appliquer", .sure = "Bonne source", .note = _note(batch),
                           .keep = _apply_label, .kept = _apply, .back = _open_sheet, .closed = _checked };
  int all = 0;
  for(guint i = 0; i < batch->photos->len; i++)
    all += ((dt_app_batch_photo_t *)g_ptr_array_index(batch->photos, i))->count;
  pairs.list = g_new0(dt_app_pair_t, all + 1);
  for(guint i = 0; i < batch->photos->len; i++)
  {
    const dt_app_batch_photo_t *photo = g_ptr_array_index(batch->photos, i);
    for(int k = 0; k < photo->count && !photo->unreadable; k++)
      if(photo->list[k].found)
        pairs.list[pairs.count++] = (dt_app_pair_t){ .pixels = dt_app_batch_pixels(batch, i, k),
                                                     .size = batch->size, .index = k, .group = i,
                                                     .name = photo->name, .unsure = photo->list[k].doubt,
                                                     .refused = photo->refused[k] };
  }
  dt_app_pairs_open(&pairs);
}

static void _ready(dt_app_batch_t *batch)
{
  if(batch->stopped)
  {
    dt_app_toast("Recherche arrêtée : aucune photo n’a changé");
    dt_app_batch_free(batch);
    return;
  }
  // an older one that nobody looked at
  if(_s.waiting) dt_app_batch_free(_s.batch);
  // something else was begun meanwhile
  if(dt_app_sheet_current())
  {
    _offer(batch);
    return;
  }
  _s.batch = batch;
  _s.waiting = TRUE;
  _show_pairs(NULL);
}

/* ---- the sheet ---- */

static void _count(void)
{
  gtk_widget_set_sensitive(_s.next, _chosen() > 0);
  gtk_widget_queue_draw(_s.tiles.area);
}

static void _draw(cairo_t *cr,
                  GtkWidget *area,
                  const int index)
{
  const _photo_t *photo = &g_array_index(_s.photos, _photo_t, index);
  const int fine = gtk_widget_get_scale_factor(area);
  cairo_surface_t *surface = NULL;
  dt_view_image_get_surface(photo->imgid, WIDTH * fine, HEIGHT * fine, &surface, FALSE);
  cairo_rectangle(cr, 0, 0, WIDTH, HEIGHT);
  dt_app_set_source_color(cr, area, "app_card", 1.0);
  cairo_fill(cr);
  if(surface)
  {
    const double w = cairo_image_surface_get_width(surface) / (double)fine;
    const double h = cairo_image_surface_get_height(surface) / (double)fine;
    cairo_save(cr);
    cairo_translate(cr, (WIDTH - w) / 2.0, (HEIGHT - h) / 2.0);
    cairo_scale(cr, 1.0 / fine, 1.0 / fine);
    cairo_set_source_surface(cr, surface, 0, 0);
    cairo_paint_with_alpha(cr, photo->chosen ? 1.0 : 0.3);
    cairo_restore(cr);
    cairo_surface_destroy(surface);
  }
  if(photo->chosen)
  {
    cairo_rectangle(cr, 1, 1, WIDTH - 2, HEIGHT - 2);
    dt_app_set_source_color(cr, area, "app_text", 1.0);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
  }
  PangoLayout *text = gtk_widget_create_pango_layout(area, photo->name);
  pango_layout_set_width(text, WIDTH * PANGO_SCALE);
  pango_layout_set_ellipsize(text, PANGO_ELLIPSIZE_MIDDLE);
  dt_app_set_source_color(cr, area, photo->chosen ? "app_text" : "app_muted", 1.0);
  cairo_move_to(cr, 0, HEIGHT + 2);
  pango_cairo_show_layout(cr, text);
  g_object_unref(text);
}

static void _clicked(const int index)
{
  _photo_t *photo = &g_array_index(_s.photos, _photo_t, index);
  photo->chosen = !photo->chosen;
  _count();
}

static void _range(const int from,
                   const int to)
{
  const gboolean chosen = g_array_index(_s.photos, _photo_t, from).chosen;
  for(int i = MIN(from, to); i <= MAX(from, to); i++) g_array_index(_s.photos, _photo_t, i).chosen = chosen;
  _count();
}

static void _all_clicked(gpointer data)
{
  for(guint i = 0; i < _s.photos->len; i++)
    g_array_index(_s.photos, _photo_t, i).chosen = GPOINTER_TO_INT(data);
  _count();
}

// a thumbnail was computed
static void _drawn_again(gpointer instance,
                         const dt_imgid_t imgid,
                         gpointer data)
{
  if(_s.tiles.area) gtk_widget_queue_draw(_s.tiles.area);
}

static GtkWidget *_build(void)
{
  static const dt_app_mosaic_kind_t kind = { .name = "app-serie-area", .width = WIDTH, .height = HEIGHT + 20,
                                            .draw = _draw, .clicked = _clicked, .range = _range };
  _s.text = dt_app_text_new("", DT_APP_TEXT_NORMAL);
  gtk_widget_set_name(_s.text, "app-serie-text");
  _s.none = dt_app_text_new("Aucune autre photo de la grille ne vient de ce boîtier, à cette taille.",
                            DT_APP_TEXT_MUTED);
  gtk_widget_set_name(_s.none, "app-serie-none");
  GtkWidget *all = dt_app_button_new("Toutes", _all_clicked, GINT_TO_POINTER(TRUE));
  GtkWidget *nothing = dt_app_button_new("Aucune", _all_clicked, GINT_TO_POINTER(FALSE));
  gtk_widget_set_name(all, "app-serie-all");
  gtk_widget_set_name(nothing, "app-serie-nothing");
  GtkWidget *box = dt_gui_vbox(_s.text, _s.none, dt_app_row_new(all, nothing, NULL),
                               dt_app_mosaic_new(&_s.tiles, &kind));
  dt_gui_add_class(box, "app-revue-planche");
  gtk_widget_show_all(box);
  gtk_widget_set_no_show_all(_s.none, TRUE);
  return box;
}

static void _cancel_clicked(gpointer data)
{
  dt_app_sheet_close();
}

static void _next_clicked(gpointer data)
{
  if(dt_app_batch_running() || dt_app_batch_refuses()) return;
  GList *imgids = NULL;
  for(guint i = 0; i < _s.photos->len; i++)
  {
    const _photo_t *photo = &g_array_index(_s.photos, _photo_t, i);
    if(photo->chosen) imgids = g_list_prepend(imgids, GINT_TO_POINTER(photo->imgid));
  }
  const int size = dt_app_pairs_size();
  dt_app_sheet_close();
  dt_app_batch_prepare(g_list_reverse(imgids), _s.places, _s.count, size, _ready);
}

static GtkWidget *_build_footer(void)
{
  _s.next = dt_app_primary_button_new("Voir les corrections", _next_clicked, NULL);
  gtk_widget_set_name(_s.next, "app-serie-next");
  GtkWidget *cancel = dt_app_button_new("Annuler", _cancel_clicked, NULL);
  gtk_widget_set_name(cancel, "app-serie-cancel");
  return dt_app_row_new(cancel, _s.next, NULL);
}

static void _opened(gpointer data)
{
  gchar *what = _s.count > 1 ? g_strdup_printf("les %d positions", _s.count) : g_strdup("la position");
  gchar *text = g_strdup_printf("La poussière reste au même endroit du capteur. L’app reprend %s et cherche "
                                "une nouvelle source sur chaque photo.", what);
  gtk_label_set_text(GTK_LABEL(_s.text), text);
  g_free(text);
  g_free(what);
  gtk_widget_set_visible(_s.none, !_s.photos->len);
  dt_app_mosaic_set(&_s.tiles, _s.photos->len);
  _count();
}

void dt_app_series_open(const dt_imgid_t imgid,
                        dt_app_correction_t *places,
                        const int count)
{
  for(int i = 0; i < _s.count; i++) g_free(_s.places[i].points);
  g_free(_s.places);
  _s.places = places;
  _s.count = count;
  // an older one that was never looked at
  if(_s.waiting)
  {
    _s.waiting = FALSE;
    dt_app_batch_free(_s.batch);
    _s.batch = NULL;
  }
  _list_photos(imgid);
  _open_sheet();
}

void dt_app_series_describe(GString *json)
{
  g_string_append_printf(json, "{\"photos\":%d,\"chosen\":%d,\"places\":%d,\"running\":%d,\"waiting\":%d}",
                         (int)_s.photos->len, _chosen(), _s.count, dt_app_batch_running(), _s.waiting);
}

void dt_app_series_register(void)
{
  static const dt_app_sheet_t sheet =
  {
    .id = "serie",
    .title = "Appliquer à la série",
    .wide = TRUE,
    .build = _build,
    .build_footer = _build_footer,
    .opened = _opened,
  };
  _s.photos = g_array_new(FALSE, FALSE, sizeof(_photo_t));
  g_array_set_clear_func(_s.photos, _name_free);
  dt_app_register_sheet(&sheet);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_MIPMAP_UPDATED, _drawn_again, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
