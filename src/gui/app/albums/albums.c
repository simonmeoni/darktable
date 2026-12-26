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
#include "common/database.h"
#include "common/debug.h"
#include "control/conf.h"
#include "control/control.h"
#include "gui/app/app_shell.h"

static GtkWidget *_count = NULL;

static void _show_all(gpointer data)
{
  dt_conf_set_int("plugins/lighttable/collect/num_rules", 1);
  dt_conf_set_int("plugins/lighttable/collect/item0", DT_COLLECTION_PROP_FILMROLL);
  dt_conf_set_int("plugins/lighttable/collect/mode0", 0);
  dt_conf_set_string("plugins/lighttable/collect/string0", "%");
  dt_collection_update_query(darktable.collection, DT_COLLECTION_CHANGE_NEW_QUERY,
                             DT_COLLECTION_PROP_UNDEF, NULL);
  dt_app_show(DT_APP_GRID);
}

static void _export(gpointer data)
{
  dt_app_sheet_open("exporter", NULL);
}

static void _menu(GtkWidget *widget,
                  const int x,
                  const int y,
                  gpointer data)
{
  dt_app_menu_t *menu = dt_app_menu_new("Toutes les photos");
  dt_app_menu_add(menu, "Exporter…", NULL, _export, NULL);
  dt_app_menu_popup(menu, widget, x, y);
}

static void _update_count(void)
{
  int n = 0;
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT COUNT(*) FROM main.images", -1, &stmt, NULL);
  if(sqlite3_step(stmt) == SQLITE_ROW) n = sqlite3_column_int(stmt, 0);
  sqlite3_finalize(stmt);
  gchar *text = g_strdup_printf("%d", n);
  gtk_label_set_text(GTK_LABEL(_count), text);
  g_free(text);
}

static void _collection_changed(gpointer instance,
                                const dt_collection_change_t change,
                                const dt_collection_properties_t property,
                                gpointer imgs,
                                const int next,
                                gpointer data)
{
  _update_count();
}

static GtkWidget *_build(void)
{
  GtkWidget *pad = dt_app_pad_new();
  dt_gui_add_class(pad, "app-albums");
  GtkWidget *row = dt_app_button_new("Toutes les photos", _show_all, NULL);
  gtk_widget_set_name(row, "app-all-photos");
  dt_gui_remove_class(row, "app-outlined");
  dt_gui_add_class(row, "app-album");
  dt_app_button_set_active(row, TRUE);
  _count = dt_app_text_new("", DT_APP_TEXT_NORMAL);
  gtk_label_set_xalign(GTK_LABEL(_count), 1.0);

  // the count sits in the row, at its right end
  GtkWidget *name = gtk_bin_get_child(GTK_BIN(row));
  g_object_ref(name);
  gtk_container_remove(GTK_CONTAINER(row), name);
  gtk_widget_set_halign(name, GTK_ALIGN_START);
  gtk_container_add(GTK_CONTAINER(row), dt_gui_hbox(dt_gui_expand(name), _count));
  g_object_unref(name);
  gtk_widget_set_hexpand(_count, FALSE);
  dt_app_connect_menu(row, _menu, NULL);

  dt_gui_box_add(pad, row, dt_app_text_new("Tes albums : à venir.", DT_APP_TEXT_MUTED));
  _update_count();
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_COLLECTION_CHANGED, _collection_changed, NULL);
  return pad;
}

void dt_app_albums_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "albums",
    .tooltip = "Albums",
    .icon = DT_APP_ICON_ALBUMS,
    .place = DT_APP_LEFT,
    .separator = TRUE,
    .build = _build,
  };
  dt_app_register_tool(&tool);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
