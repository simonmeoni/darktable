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

#include "gui/app/export/export_paper.h"
#include "gui/app/export/export_icc.h"
#include "gui/app/app_shell.h"
#include "control/conf.h"
#include "gui/gtk.h"

char *dt_app_export_paper_icc(void)
{
  char *name = dt_conf_get_string(DT_APP_EXPORT_PAPER_ICC);
  if(name && dt_app_export_icc_text(name)) return name;
  g_free(name);
  return g_strdup("");
}

gboolean dt_app_export_paper_choose_icc(GtkWidget *problem)
{
  GtkFileChooserNative *chooser = gtk_file_chooser_native_new
    ("Profil ICC du papier", GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)),
     GTK_FILE_CHOOSER_ACTION_OPEN, "Choisir", "Annuler");
  char *path = NULL;
  if(dt_gui_native_dialog_run(GTK_NATIVE_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT)
    path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));
  g_object_unref(chooser);
  if(!path) return FALSE;
  const char *why = NULL;
  char *name = dt_app_export_icc_add(path, &why);
  if(name) dt_conf_set_string(DT_APP_EXPORT_PAPER_ICC, name);
  gtk_label_set_text(GTK_LABEL(problem), name ? "" : why);
  gtk_widget_set_visible(problem, !name);
  const gboolean ok = name != NULL;
  g_free(name);
  g_free(path);
  return ok;
}

static gboolean _entry_key(GtkEventControllerKey *controller,
                           const guint keyval,
                           const guint keycode,
                           const GdkModifierType state,
                           gpointer go)
{
  if(keyval == GDK_KEY_Escape)
  {
    dt_app_sheet_close();
    return TRUE;
  }
  if(keyval != GDK_KEY_Return && keyval != GDK_KEY_KP_Enter) return FALSE;
  gtk_widget_activate(*(GtkWidget **)go);
  return TRUE;
}

void dt_app_export_entry_keys(GtkWidget *entry,
                              GtkWidget **go)
{
  dt_gui_connect_key(entry, _entry_key, (gpointer)go);
}

void dt_app_export_focus(GtkWidget *go)
{
  GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)));
  if(!focus && gtk_widget_get_sensitive(go)) gtk_widget_grab_focus(go);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
