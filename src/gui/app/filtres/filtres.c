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

#include "common/collection.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/filtres/filtres_rules.h"

#include <math.h>

#define STAR_WIDTH 19

/* the bar above the photos. The rules stay when it is closed: its icon is then
   still lit. */

static dt_app_filters_t _filters;
static GtkWidget *_stars = NULL, *_buttons[DT_APP_FILTER_BUTTONS], *_clear = NULL;

static void _update(void)
{
  if(!_stars) return;
  gtk_widget_queue_draw(_stars);
  for(int i = 0; i < DT_APP_FILTER_BUTTONS; i++)
    dt_app_button_set_active(_buttons[i], _filters.on[i]);
  gtk_widget_set_sensitive(_clear, dt_app_filters_any(&_filters));
}

static void _apply(void)
{
  dt_app_filter_rule_t rules[DT_APP_FILTER_RULES];
  dt_app_filters_rules(&_filters, rules);
  for(int i = 0; i < DT_APP_FILTER_RULES; i++)
    dt_app_filter_set(rules[i].name, rules[i].property, rules[i].text);
  _update();
  dt_app_refresh();
}

static void _toggled(gpointer data)
{
  dt_app_filters_toggle(&_filters, GPOINTER_TO_INT(data));
  _apply();
}

static void _cleared(gpointer data)
{
  _filters = (dt_app_filters_t){ 0 };
  _apply();
}

static void _star_path(cairo_t *cr,
                       const double x,
                       const double y,
                       const double radius)
{
  for(int i = 0; i < 10; i++)
  {
    const double r = i % 2 ? radius * 0.42 : radius;
    const double angle = -G_PI_2 + i * G_PI / 5.0;
    cairo_line_to(cr, x + r * cos(angle), y + r * sin(angle));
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
    dt_app_set_source_color(cr, widget, i < _filters.stars ? "app_white" : "app_star_off", 1.0);
    cairo_fill(cr);
  }
  if(gtk_widget_has_visible_focus(widget))
  {
    cairo_rectangle(cr, 1, 1, gtk_widget_get_allocated_width(widget) - 2, 2 * y - 2);
    dt_app_set_source_color(cr, widget, "app_white", 1.0);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);
  }
  return FALSE;
}

static void _star_pressed(GtkGestureSingle *gesture,
                          const int n_press,
                          const double x,
                          const double y,
                          gpointer data)
{
  dt_app_filters_star(&_filters, CLAMP((int)(x / STAR_WIDTH) + 1, 1, 5));
  _apply();
}

static gboolean _star_key(GtkEventControllerKey *controller,
                          const guint keyval,
                          const guint keycode,
                          const GdkModifierType state,
                          gpointer data)
{
  const int stars = keyval == GDK_KEY_Right ? _filters.stars + 1
    : keyval == GDK_KEY_Left ? _filters.stars - 1 : -1;
  if(stars < 0 || stars > 5) return keyval == GDK_KEY_Right || keyval == GDK_KEY_Left;
  dt_app_filters_star(&_filters, stars ? stars : _filters.stars);
  _apply();
  return TRUE;
}

static GtkWidget *_build(void)
{
  static const char *labels[] = { "Retenues", "Rejetées", "Modifiées", "RAW", "Scans" };
  static const char *names[] = { "app-filter-kept", "app-filter-rejected", "app-filter-changed",
                                 "app-filter-raw", "app-filter-scan" };
  _stars = gtk_drawing_area_new();
  gtk_widget_set_name(_stars, "app-filter-stars");
  gtk_widget_set_size_request(_stars, 5 * STAR_WIDTH, 30);
  gtk_widget_set_valign(_stars, GTK_ALIGN_CENTER);
  gtk_widget_set_can_focus(_stars, TRUE);
  gtk_widget_set_tooltip_text(_stars, "Cette note ou plus");
  atk_object_set_name(gtk_widget_get_accessible(_stars), "Note au moins");
  gtk_widget_add_events(_stars, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK
                                | GDK_KEY_PRESS_MASK);
  g_signal_connect(_stars, "draw", G_CALLBACK(_stars_draw), NULL);
  dt_gui_connect_click(_stars, _star_pressed, NULL, NULL);
  dt_gui_connect_key(_stars, _star_key, NULL);

  GtkWidget *note = gtk_label_new("Note");
  GtkWidget *row = dt_app_row_new(note, _stars, NULL);
  for(int i = 0; i < DT_APP_FILTER_BUTTONS; i++)
  {
    _buttons[i] = dt_app_button_new(labels[i], _toggled, GINT_TO_POINTER(i));
    gtk_widget_set_name(_buttons[i], names[i]);
    dt_gui_box_add(row, _buttons[i]);
  }
  gtk_widget_set_tooltip_text(_buttons[DT_APP_FILTER_SCAN],
                              "Fichiers sans données d’appareil photo : TIFF, JPEG ou PNG");
  _clear = dt_app_button_new("Effacer", _cleared, NULL);
  gtk_widget_set_name(_clear, "app-filter-clear");
  dt_gui_box_add(row, _clear);
  dt_gui_add_class(row, "app-filtres");
  gtk_widget_show_all(row);
  _update();
  return row;
}

static gboolean _used(const dt_imgid_t imgid)
{
  return dt_app_filters_any(&_filters);
}

static void _describe(GString *json)
{
  g_string_append_printf(json, "\"stars\":%d,\"on\":[", _filters.stars);
  for(int i = 0; i < DT_APP_FILTER_BUTTONS; i++)
    g_string_append_printf(json, "%s%s", i ? "," : "", _filters.on[i] ? "true" : "false");
  g_string_append_c(json, ']');
}

// the numbers of the photos that the grid shows, in its order
static void _probe(const char *argument,
                   GString *answer)
{
  GList *photos = dt_collection_get_all(darktable.collection, -1);
  g_string_append_c(answer, '[');
  for(const GList *l = photos; l; l = g_list_next(l))
    g_string_append_printf(answer, "%s%d", l == photos ? "" : ",", GPOINTER_TO_INT(l->data));
  g_string_append_c(answer, ']');
  g_list_free(photos);
}

void dt_app_filtres_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "filtres",
    .title = NULL,
    .tooltip = "Filtrer",
    .icon = DT_APP_ICON_FILTER,
    .place = DT_APP_LEFT_BAR,
    .build = _build,
    .used = _used,
    .describe = _describe,
  };
  dt_app_register_tool(&tool);
  dt_app_probe_connect("filtres", _probe);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
