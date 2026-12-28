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

#include "gui/app/app_internal.h"
#include "gui/app/app_commands.h"
#include "common/collection.h"
#include "control/conf.h"
#include "control/control.h"
#include "gui/app/versions/versions_compare.h"
#include "gui/gtk.h"
#include "libs/lib.h"

#include <math.h>

#define SEARCH_WAIT_MS 300
#define STAR_WIDTH 19

static struct
{
  GtkWidget *search, *undo, *redo, *export;
  GtkWidget *grid, *photo, *stars, *keep, *reject, *advance;
  GtkWidget *in_photo, *fit, *detail, *film, *before_after, *against;
  int plain;
  GtkWidget *in_grid, *sort, *size;
  guint search_id;
  int rating;
} _b;

static void _run(gpointer id)
{
  dt_app_command_run(id);
  dt_app_refresh();
}

// a button that does what a key does; the tooltip names the key
static GtkWidget *_command_button(const char *icon,
                                  const char *tooltip,
                                  const char *command,
                                  const char *name)
{
  GtkWidget *button = dt_app_icon_button_new(icon, tooltip, _run, (gpointer)command);
  dt_app_command_tooltip(button, command);
  gtk_widget_set_name(button, name);
  return button;
}

/* ---- top ---- */

static gboolean _search_now(gpointer data)
{
  _b.search_id = 0;
  // "/" and "," have a meaning of their own in darktable's rules, "_" is any
  // one character
  gchar *text = g_strdup(gtk_entry_get_text(GTK_ENTRY(_b.search)));
  g_strstrip(g_strdelimit(text, "/,", '_'));
  dt_app_filter_set("nom", DT_COLLECTION_PROP_FILENAME, text);
  if(text[0]) dt_app_show(DT_APP_GRID);
  g_free(text);
  return G_SOURCE_REMOVE;
}

static void _search_changed(GtkEditable *entry,
                            gpointer data)
{
  if(_b.search_id) g_source_remove(_b.search_id);
  _b.search_id = g_timeout_add(SEARCH_WAIT_MS, _search_now, NULL);
}

static void _search_done(GtkEntry *entry,
                         gpointer data)
{
  dt_app_release_focus();
}

static void _export_clicked(gpointer data)
{
  dt_app_sheet_open("exporter", NULL);
}

GtkWidget *dt_app_top_bar_new(void)
{
  _b.search = gtk_entry_new();
  gtk_widget_set_name(_b.search, "app-search");
  gtk_entry_set_placeholder_text(GTK_ENTRY(_b.search), "Rechercher un nom");
  gtk_widget_set_size_request(_b.search, 300, -1);
  gtk_widget_set_valign(_b.search, GTK_ALIGN_CENTER);
  gtk_widget_set_halign(_b.search, GTK_ALIGN_START);
  atk_object_set_name(gtk_widget_get_accessible(_b.search), "Rechercher un nom");
  g_signal_connect(_b.search, "changed", G_CALLBACK(_search_changed), NULL);
  g_signal_connect(_b.search, "activate", G_CALLBACK(_search_done), NULL);

  _b.undo = _command_button(DT_APP_ICON_UNDO, "Annuler (Cmd Z)", "annuler", "app-undo");
  _b.redo = _command_button(DT_APP_ICON_REDO, "Rétablir (Cmd Maj Z)", "retablir", "app-redo");
  _b.export = dt_app_primary_button_new("Exporter", _export_clicked, NULL);
  gtk_widget_set_name(_b.export, "app-export");

  GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  dt_gui_add_class(bar, "app-top");
  gtk_widget_set_size_request(bar, -1, 46);
  dt_gui_box_add(bar, dt_gui_expand(_b.search), _b.undo, _b.redo, _b.export);
  return bar;
}

/* ---- stars ---- */

static void _star_path(cairo_t *cr,
                       const double cx,
                       const double cy,
                       const double r)
{
  for(int i = 0; i < 10; i++)
  {
    const double a = -M_PI / 2.0 + i * M_PI / 5.0;
    const double d = i % 2 ? r * 0.4 : r;
    cairo_line_to(cr, cx + d * cos(a), cy + d * sin(a));
  }
  cairo_close_path(cr);
}

static gboolean _stars_draw(GtkWidget *widget,
                            cairo_t *cr,
                            gpointer data)
{
  const double y = gtk_widget_get_allocated_height(widget) / 2.0;
  for(int i = 0; i < 5; i++)
  {
    _star_path(cr, (i + 0.5) * STAR_WIDTH, y, 6.5);
    dt_app_set_source_color(cr, widget, i < _b.rating ? "app_white" : "app_star_off", 1.0);
    cairo_fill(cr);
  }
  return FALSE;
}

static void _star_pressed(GtkGestureSingle *gesture,
                          const int n_press,
                          const double x,
                          const double y,
                          gpointer data)
{
  dt_gui_claim(gesture);
  const int stars = CLAMP((int)(x / STAR_WIDTH) + 1, 1, 5);
  // the same star again takes the note away
  dt_app_rate(stars == _b.rating ? 0 : stars);
}

static GtkWidget *_stars_new(void)
{
  GtkWidget *stars = gtk_drawing_area_new();
  gtk_widget_set_name(stars, "app-stars");
  gtk_widget_set_size_request(stars, 5 * STAR_WIDTH, 32);
  gtk_widget_set_valign(stars, GTK_ALIGN_CENTER);
  gtk_widget_set_margin_start(stars, 6);
  gtk_widget_set_margin_end(stars, 6);
  gtk_widget_set_tooltip_text(stars, "Note (0 à 5)");
  gtk_widget_add_events(stars, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
  g_signal_connect(stars, "draw", G_CALLBACK(_stars_draw), NULL);
  dt_gui_connect_click(stars, _star_pressed, NULL, NULL);
  return stars;
}

/* ---- bottom ---- */

static void _keep_clicked(gpointer data)
{
  dt_app_flag(dt_app_flag_of(dt_app_photo()) == DT_APP_FLAG_KEPT
              ? DT_APP_FLAG_NONE : DT_APP_FLAG_KEPT);
}

static void _reject_clicked(gpointer data)
{
  dt_app_flag(dt_app_flag_of(dt_app_photo()) == DT_APP_FLAG_REJECTED
              ? DT_APP_FLAG_NONE : DT_APP_FLAG_REJECTED);
}

static void _advance_clicked(gpointer data)
{
  dt_conf_set_bool("app/advance_after_rating", !dt_conf_get_bool("app/advance_after_rating"));
  dt_app_refresh();
}

static void _zoom_clicked(gpointer detail)
{
  dt_app_set_detail(GPOINTER_TO_INT(detail));
}

static void _film_clicked(gpointer data)
{
  dt_app_shell_set_film(!dt_app_shell_get_film());
}

static void _sort_chosen(const int index,
                         gpointer data)
{
  dt_app_sort_set(index);
}

static void _size_changed(GtkWidget *slider,
                          gpointer data)
{
  dt_app_thumb_size_set(dt_app_slider_get(slider));
}

static GtkWidget *_word_button(const char *label,
                               const gboolean detail,
                               const char *tooltip,
                               const char *name)
{
  GtkWidget *button = dt_app_button_new(label, _zoom_clicked, GINT_TO_POINTER(detail));
  dt_gui_remove_class(button, "app-outlined");
  dt_gui_add_class(button, "app-word");
  gtk_widget_set_tooltip_text(button, tooltip);
  dt_app_command_tooltip(button, "detail");
  gtk_widget_set_name(button, name);
  return button;
}

static void _against_chosen(const int index,
                            gpointer data)
{
  if(index == _b.plain) return;
  // the first one ends it, the second one begins the other
  dt_app_command_run("avant-apres");
  _b.plain = index;
  dt_app_command_run("avant-apres");
}

gboolean dt_app_bars_compare_plain(void)
{
  return _b.plain;
}

GtkWidget *dt_app_bottom_bar_new(void)
{
  _b.grid = _command_button(DT_APP_ICON_GRID, "Grille (G)", "grille", "app-grid");
  _b.photo = _command_button(DT_APP_ICON_PHOTO, "Photo (D)", "photo", "app-photo");
  _b.stars = _stars_new();
  _b.keep = dt_app_icon_button_new(DT_APP_ICON_FLAG_KEEP, "Retenir (P)", _keep_clicked, NULL);
  gtk_widget_set_name(_b.keep, "app-keep");
  dt_app_command_tooltip(_b.keep, "retenir");
  _b.reject = dt_app_icon_button_new(DT_APP_ICON_FLAG_REJECT, "Rejeter (X)", _reject_clicked, NULL);
  gtk_widget_set_name(_b.reject, "app-reject");
  dt_app_command_tooltip(_b.reject, "rejeter");
  _b.advance = dt_app_icon_button_new(DT_APP_ICON_NEXT, "Avancer après une note",
                                      _advance_clicked, NULL);
  gtk_widget_set_name(_b.advance, "app-advance");

  _b.fit = _word_button("Ajuster", FALSE, "Photo entière (Z)", "app-fit");
  _b.detail = _word_button("Détail", TRUE, "Zoom sur le détail (Z)", "app-detail");
  _b.film = dt_app_icon_button_new(DT_APP_ICON_FILMSTRIP, "Bande de photos", _film_clicked, NULL);
  gtk_widget_set_name(_b.film, "app-film");
  _b.before_after = _command_button(DT_APP_ICON_BEFORE_AFTER, "Avant / après (Y)",
                                    "avant-apres", "app-before-after");
  static const char *const sides[] = { "Original", "Sans la retouche" };
  _b.against = dt_app_list_new(sides, G_N_ELEMENTS(sides), 0, _against_chosen, NULL);
  gtk_widget_set_name(_b.against, "app-compare-with");
  gtk_widget_set_tooltip_text(_b.against, "Comparer avec");
  _b.in_photo = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3);
  dt_gui_box_add(_b.in_photo, _b.fit, _b.detail, _b.film, _b.before_after, _b.against);

  static const char *const orders[] = { "Ordre de l’album", "Nom", "Note" };
  _b.sort = dt_app_list_new(orders, G_N_ELEMENTS(orders), dt_app_sort_get(), _sort_chosen, NULL);
  gtk_widget_set_name(_b.sort, "app-sort");
  gtk_widget_set_tooltip_text(_b.sort, "Trier");
  _b.size = dt_app_slider_new(NULL, 110, 300, 10, 170, 0, FALSE, NULL);
  dt_app_slider_set(_b.size, dt_app_thumb_size_get());
  gtk_widget_set_name(_b.size, "app-thumb-size");
  gtk_widget_set_size_request(_b.size, 90, -1);
  gtk_widget_set_valign(_b.size, GTK_ALIGN_CENTER);
  gtk_widget_set_tooltip_text(_b.size, "Taille des vignettes");
  g_signal_connect(_b.size, "value-changed", G_CALLBACK(_size_changed), NULL);
  _b.in_grid = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3);
  dt_gui_box_add(_b.in_grid, _b.sort, _b.size);

  GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3);
  dt_gui_add_class(bar, "app-bottom");
  gtk_widget_set_size_request(bar, -1, 46);
  dt_gui_box_add(bar, _b.grid, _b.photo, _b.stars, _b.keep, _b.reject, _b.advance);
  gtk_box_pack_end(GTK_BOX(bar), _b.in_photo, FALSE, FALSE, 0);
  gtk_box_pack_end(GTK_BOX(bar), _b.in_grid, FALSE, FALSE, 0);
  gtk_widget_show_all(bar);
  gtk_widget_set_no_show_all(_b.in_photo, TRUE);
  gtk_widget_set_no_show_all(_b.against, TRUE);
  gtk_widget_set_no_show_all(_b.in_grid, TRUE);
  return bar;
}

gboolean dt_app_comparing(void)
{
  dt_lib_module_t *snapshots = darktable.lib->proxy.snapshots.module;
  return dt_app_in_darkroom() && snapshots
         && darktable.lib->proxy.snapshots.compared_history_end(snapshots) >= 0;
}

void dt_app_bars_update(void)
{
  const gboolean photo = dt_app_view() == DT_APP_PHOTO;
  const dt_imgid_t imgid = dt_app_photo();
  const gboolean any = dt_is_valid_imgid(imgid);

  gtk_widget_set_sensitive(_b.undo, dt_app_can_undo());
  gtk_widget_set_sensitive(_b.redo, dt_app_can_redo());
  gtk_widget_set_sensitive(_b.export, any);

  dt_app_button_set_active(_b.grid, !photo);
  dt_app_button_set_active(_b.photo, photo);
  gtk_widget_set_visible(_b.in_photo, photo);
  gtk_widget_set_visible(_b.in_grid, !photo);

  _b.rating = dt_app_rating(imgid);
  gtk_widget_queue_draw(_b.stars);
  gtk_widget_set_sensitive(_b.stars, any);
  const dt_app_flag_t flag = dt_app_flag_of(imgid);
  dt_app_button_set_active(_b.keep, flag == DT_APP_FLAG_KEPT);
  dt_app_button_set_active(_b.reject, flag == DT_APP_FLAG_REJECTED);
  gtk_widget_set_sensitive(_b.keep, any);
  gtk_widget_set_sensitive(_b.reject, any);
  dt_app_button_set_active(_b.advance, dt_conf_get_bool("app/advance_after_rating"));

  const gboolean detail = dt_app_get_detail();
  dt_app_button_set_active(_b.fit, !detail);
  dt_app_button_set_active(_b.detail, detail);
  dt_app_button_set_active(_b.film, dt_app_shell_get_film());
  if(!photo && dt_app_compares_without_retouch()) dt_app_versions_compare_end();
  const gboolean compares = dt_app_comparing() || dt_app_compares_without_retouch();
  dt_app_button_set_active(_b.before_after, compares);
  gtk_widget_set_visible(_b.against, compares);
  dt_app_list_set(_b.sort, dt_app_sort_get());
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
