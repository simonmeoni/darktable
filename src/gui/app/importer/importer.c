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

#include "common/film.h"
#include "control/jobs/control_jobs.h"
#include "gui/app/app_shell.h"

/* adds photos where they are, nothing is copied nor moved */

static GtkFileChooserNative *_chooser_new(const char *title,
                                          const GtkFileChooserAction action)
{
  GtkFileChooserNative *chooser = gtk_file_chooser_native_new
    (title, GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)), action, "Ajouter", "Annuler");
  const char *pictures = g_get_user_special_dir(G_USER_DIRECTORY_PICTURES);
  gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(chooser),
                                      pictures ? pictures : g_get_home_dir());
  return chooser;
}

static void _done(void)
{
  dt_app_sheet_close();
  dt_app_show_all_photos();
}

static void _folder(gpointer data)
{
  GtkFileChooserNative *chooser =
    _chooser_new("Choisir un dossier", GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER);
  if(dt_gui_native_dialog_run(GTK_NATIVE_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT)
  {
    gchar *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));
    if(path && dt_is_valid_filmid(dt_film_import(path)))
      _done();
    else
      dt_app_error("Ce dossier n’a pas pu être ouvert", path, NULL, NULL);
    g_free(path);
  }
  g_object_unref(chooser);
}

static void _photos(gpointer data)
{
  GtkFileChooserNative *chooser =
    _chooser_new("Choisir des photos", GTK_FILE_CHOOSER_ACTION_OPEN);
  gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(chooser), TRUE);
  if(dt_gui_native_dialog_run(GTK_NATIVE_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT)
  {
    GSList *chosen = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(chooser));
    GList *paths = NULL;
    for(const GSList *l = chosen; l; l = g_slist_next(l)) paths = g_list_append(paths, l->data);
    g_slist_free(chosen);
    // the job frees the list
    if(paths)
    {
      dt_control_import(paths, NULL, TRUE);
      _done();
    }
  }
  g_object_unref(chooser);
}

static GtkWidget *_build(void)
{
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
  GtkWidget *folder = dt_app_primary_button_new("Choisir un dossier…", _folder, NULL);
  gtk_widget_set_name(folder, "app-import-folder");
  GtkWidget *photos = dt_app_button_new("Choisir des photos…", _photos, NULL);
  gtk_widget_set_name(photos, "app-import-photos");
  dt_gui_box_add(box,
                 dt_app_text_new("Les photos sont ajoutées là où elles sont : rien n’est copié "
                                 "ni déplacé.", DT_APP_TEXT_MUTED),
                 dt_app_row_new(folder, photos, NULL));
  return box;
}

void dt_app_importer_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "importer",
    .tooltip = "Importer",
    .icon = DT_APP_ICON_IMPORT,
    .place = DT_APP_LEFT_SHEET,
  };
  static const dt_app_sheet_t sheet =
  {
    .id = "importer",
    .title = "Importer",
    .wide = TRUE,
    .build = _build,
  };
  dt_app_register_tool(&tool);
  dt_app_register_sheet(&sheet);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
