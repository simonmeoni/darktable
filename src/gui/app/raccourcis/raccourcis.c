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

#include "gui/app/app_commands.h"
#include "gui/app/app_shell.h"

static struct
{
  GtkWidget *place, *note, *reset;
  guint fill_id;
} _s;

static void _fill_later(void);

static void _say(const char *problem)
{
  const gboolean waits = dt_app_command_changing() != NULL;
  gtk_label_set_text(GTK_LABEL(_s.note), problem ? problem
                     : waits ? "Appuie sur la nouvelle touche. Échap pour garder celle-ci."
                             : "Clique une touche pour la changer.");
  GtkStyleContext *style = gtk_widget_get_style_context(_s.note);
  if(problem) gtk_style_context_add_class(style, "app-attention");
  else gtk_style_context_remove_class(style, "app-attention");
}

static void _told(const char *problem)
{
  _say(problem);
  if(!problem) _fill_later();
}

static void _key_clicked(gpointer id)
{
  dt_app_command_change(id, _told);
  _say(NULL);
  _fill_later();
}

static void _reset_clicked(gpointer data)
{
  dt_app_command_change_end();
  dt_app_command_reset();
  _say(NULL);
  _fill_later();
}

static GtkWidget *_key_new(const char *text,
                           const char *id)
{
  if(!id)
  {
    GtkWidget *key = gtk_label_new(text);
    dt_gui_add_class(key, "app-key");
    return key;
  }
  const gboolean waits = !g_strcmp0(id, dt_app_command_changing());
  GtkWidget *key = dt_app_button_new(waits ? "…" : text, _key_clicked, (gpointer)id);
  gtk_widget_set_tooltip_text(key, "Changer cette touche");
  dt_gui_remove_class(key, "app-outlined");
  dt_gui_add_class(key, "app-key");
  if(waits) dt_gui_add_class(key, "app-key-waits");
  gchar *name = g_strdelimit(g_strconcat("app-key-", id, NULL), "/", '-');
  gtk_widget_set_name(key, name);
  g_free(name);
  return key;
}

static GtkWidget *_keys_new(const dt_app_key_row_t *row)
{
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  for(const GList *l = row->keys, *id = row->ids; l; l = g_list_next(l), id = g_list_next(id))
    dt_gui_box_add(box, _key_new(l->data, id->data));
  gtk_widget_set_valign(box, GTK_ALIGN_CENTER);
  return box;
}

// one screen after the other: the same key does another thing in each
static GtkWidget *_groups_new(void)
{
  GtkWidget *all = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_name(all, "app-keys");
  GtkWidget *grid = NULL;
  const char *group = NULL;
  GList *rows = dt_app_command_rows();
  int i = 0;
  for(const GList *l = rows; l; l = g_list_next(l), i++)
  {
    const dt_app_key_row_t *r = l->data;
    if(!grid || g_strcmp0(group, r->group))
    {
      group = r->group;
      i = 0;
      grid = gtk_grid_new();
      gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
      gtk_grid_set_column_spacing(GTK_GRID(grid), 28);
      GtkWidget *title = dt_app_text_new(group ? group : "", DT_APP_TEXT_SECTION);
      if(l != rows) gtk_widget_set_margin_top(title, 10);
      dt_gui_box_add(all, title, grid);
    }
    GtkWidget *name = gtk_label_new(r->label);
    gtk_widget_set_hexpand(name, TRUE);
    gtk_widget_set_halign(name, GTK_ALIGN_START);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    dt_gui_add_class(row, "app-key-row");
    dt_gui_box_add(row, name, _keys_new(r));
    gtk_grid_attach(GTK_GRID(grid), row, i % 2, i / 2, 1, 1);
  }
  dt_app_command_rows_free(rows);
  return all;
}

// out of the handler of a button that is about to go
static gboolean _fill(gpointer data)
{
  _s.fill_id = 0;
  GtkWidget *old = gtk_bin_get_child(GTK_BIN(_s.place));
  if(old) gtk_widget_destroy(old);
  gtk_container_add(GTK_CONTAINER(_s.place), _groups_new());
  gtk_widget_show_all(_s.place);
  gtk_widget_set_visible(_s.reset, dt_app_command_any_changed());
  return G_SOURCE_REMOVE;
}

static void _fill_later(void)
{
  if(!_s.fill_id) _s.fill_id = g_idle_add(_fill, NULL);
}

static GtkWidget *_build(void)
{
  _s.place = gtk_event_box_new();
  gtk_event_box_set_visible_window(GTK_EVENT_BOX(_s.place), FALSE);
  _s.note = dt_app_text_new("", DT_APP_TEXT_MUTED);
  gtk_widget_set_name(_s.note, "app-keys-note");
  _s.reset = dt_app_button_new("Remettre les touches d’origine", _reset_clicked, NULL);
  gtk_widget_set_name(_s.reset, "app-keys-reset");
  gtk_widget_show_all(_s.reset);
  gtk_widget_set_no_show_all(_s.reset, TRUE);
  gtk_widget_set_valign(_s.reset, GTK_ALIGN_CENTER);
  gtk_widget_set_hexpand(_s.note, TRUE);
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  // above the list, that is longer than the window
  dt_gui_box_add(box, dt_gui_hbox(_s.note, _s.reset), _s.place);
  _fill(NULL);
  return box;
}

static void _opened(gpointer data)
{
  _say(NULL);
  _fill_later();
}

static void _closed(void)
{
  dt_app_command_change_end();
}

static void _open_darktable(gpointer data)
{
  dt_app_sheet_close();
  dt_app_set_advanced(TRUE);
}

static void _close(gpointer data)
{
  dt_app_sheet_close();
}

// also here: the panel "Réglages" needs a photo
static GtkWidget *_build_footer(void)
{
  GtkWidget *button = dt_app_button_new("Ouvrir les modules darktable", _open_darktable, NULL);
  gtk_widget_set_name(button, "app-sheet-advanced");
  return dt_app_row_new(button, dt_app_button_new("Fermer", _close, NULL), NULL);
}

void dt_app_raccourcis_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "raccourcis",
    .tooltip = "Raccourcis",
    .icon = DT_APP_ICON_KEYBOARD,
    .place = DT_APP_LEFT_SHEET_END,
  };
  static const dt_app_sheet_t sheet =
  {
    .id = "raccourcis",
    .title = "Raccourcis",
    .wide = TRUE,
    .build = _build,
    .build_footer = _build_footer,
    .opened = _opened,
    .closed = _closed,
  };
  dt_app_register_tool(&tool);
  dt_app_register_sheet(&sheet);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
