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

#include "gui/app/prereglages/prereglages_panel.h"

#include "common/undo.h"
#include "control/control.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_probe.h"
#include "gui/app/prereglages/prereglages_photo.h"

#include <string.h>

// not for each name the pointer goes over
#define HOVER_MS 120

static struct
{
  GtkWidget *help, *card, *name, *amount, *ours_place, *theirs_place, *theirs;
  GPtrArray *list;     // the presets of the rows
  GPtrArray *rows;     // GtkWidget
  dt_app_preset_t *hovered;
  guint hover_timer;
  dt_app_preset_t *to_try;
  double start;        // where the hand began
  guint still_timer;
} _s;

/* ---- pieces ---- */

GtkWidget *dt_app_preset_row_new(const char *name,
                                 const char *note,
                                 dt_app_action_t action,
                                 gpointer data)
{
  GtkWidget *row = dt_app_button_new(name, action, data);
  dt_gui_remove_class(row, "app-outlined");
  dt_gui_add_class(row, "app-preset");
  gtk_widget_set_hexpand(row, TRUE);

  GtkWidget *label = gtk_bin_get_child(GTK_BIN(row));
  gtk_label_set_xalign(GTK_LABEL(label), 0.0);
  gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
  gtk_widget_set_hexpand(label, TRUE);
  if(note)
  {
    GtkWidget *right = gtk_label_new(note);
    dt_gui_add_class(right, "app-preset-note");
    g_object_ref(label);
    gtk_container_remove(GTK_CONTAINER(row), label);
    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    dt_gui_box_add(content, label, right);
    g_object_unref(label);
    gtk_container_add(GTK_CONTAINER(row), content);
  }
  gtk_widget_show_all(row);
  return row;
}

static void _destroy(GtkWidget *widget,
                     gpointer data)
{
  gtk_widget_destroy(widget);
}

void dt_app_box_clear(GtkWidget *box)
{
  gtk_container_foreach(GTK_CONTAINER(box), _destroy, NULL);
}

GtkWidget *dt_app_list_title_new(const char *text)
{
  GtkWidget *label = dt_app_text_new(text, DT_APP_TEXT_SECTION);
  dt_gui_add_class(label, "app-preset-title");
  return label;
}

static char *_last_place;

void dt_app_chooser_begin(GtkFileChooserNative *chooser)
{
  const char *pictures = g_get_user_special_dir(G_USER_DIRECTORY_PICTURES);
  gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(chooser),
                                      _last_place ? _last_place
                                      : pictures ? pictures : g_get_home_dir());
}

void dt_app_chooser_end(GtkFileChooserNative *chooser)
{
  char *place = gtk_file_chooser_get_current_folder(GTK_FILE_CHOOSER(chooser));
  if(!place) return;
  g_free(_last_place);
  _last_place = place;
}

/* ---- what is applied ---- */

static void _show(void)
{
  if(!_s.card) return;
  double amount = 100.0;
  const dt_app_preset_t *on = dt_app_photo_preset(&amount);
  gtk_widget_set_visible(_s.help, on == NULL);
  gtk_widget_set_visible(_s.card, on != NULL);
  if(on)
  {
    gtk_label_set_text(GTK_LABEL(_s.name), on->name);
    dt_app_slider_set(_s.amount, amount);
  }
  for(guint i = 0; i < _s.rows->len; i++)
  {
    const dt_app_preset_t *preset = g_ptr_array_index(_s.list, i);
    dt_app_button_set_active(g_ptr_array_index(_s.rows, i),
                             on && !strcmp(on->name, preset->name));
  }
}

static void _stop_hover(void)
{
  if(_s.hover_timer) g_source_remove(_s.hover_timer);
  _s.hover_timer = 0;
  _s.hovered = NULL;
}

static void _remove(gpointer data)
{
  if(!dt_app_photo_preset(NULL)) return;
  dt_app_photo_preset_remove();
  dt_app_toast("Préréglage retiré");
  _show();
}

static void _apply(dt_app_preset_t *preset)
{
  _stop_hover();
  if(!dt_app_photo_preset_apply(preset)) return;
  char *text = g_strdup_printf("Préréglage %s", preset->name);
  dt_app_toast(text);
  g_free(text);
  _show();
}

static void _clicked(gpointer data)
{
  dt_app_preset_t *preset = data;
  const dt_app_preset_t *on = dt_app_photo_preset(NULL);
  if(on && !strcmp(on->name, preset->name)) _remove(NULL);
  else _apply(preset);
}

/* ---- the intensity ---- */

static void _end_move(void)
{
  if(_s.still_timer) g_source_remove(_s.still_timer);
  _s.still_timer = 0;
  dt_app_photo_preset_end();
}

// the slider says nothing of a gesture that ends where it began
static gboolean _still(gpointer data)
{
  if(dt_app_slider_get(_s.amount) != _s.start) return G_SOURCE_CONTINUE;
  _s.still_timer = 0;
  dt_app_photo_preset_end();
  return G_SOURCE_REMOVE;
}

static void _amount_changed(GtkWidget *slider,
                            gpointer data)
{
  if(!_s.still_timer)
  {
    dt_app_photo_preset(&_s.start);
    _s.still_timer = g_timeout_add(800, _still, NULL);
  }
  dt_app_photo_preset_move(dt_app_slider_get(slider));
}

static void _amount_done(GtkWidget *slider,
                         gpointer data)
{
  _end_move();
}

/* ---- under the pointer ---- */

static gboolean _hover_now(gpointer data)
{
  _s.hover_timer = 0;
  if(_s.hovered) dt_app_photo_preset_preview(_s.hovered);
  return G_SOURCE_REMOVE;
}

static void _entered(GtkEventControllerMotion *controller,
                     const double x,
                     const double y,
                     gpointer data)
{
  _stop_hover();
  const dt_app_preset_t *on = dt_app_photo_preset(NULL);
  dt_app_preset_t *preset = data;
  if(on && !strcmp(on->name, preset->name)) return;
  _s.hovered = preset;
  _s.hover_timer = g_timeout_add(HOVER_MS, _hover_now, NULL);
}

static void _left(GtkEventControllerMotion *controller,
                  gpointer data)
{
  _stop_hover();
  dt_app_photo_preset_preview(NULL);
}

/* ---- the lists ---- */

static void _fill(void)
{
  _stop_hover();
  dt_app_photo_preset_preview(NULL);
  dt_app_box_clear(_s.ours_place);
  dt_app_box_clear(_s.theirs_place);
  g_ptr_array_set_size(_s.rows, 0);
  if(_s.list) g_ptr_array_unref(_s.list);
  _s.list = dt_app_presets_list();
  gboolean theirs = FALSE;
  for(guint i = 0; i < _s.list->len; i++)
  {
    dt_app_preset_t *preset = g_ptr_array_index(_s.list, i);
    char *note = NULL;
    if(preset->path)
    {
      const int n = preset->t->lines->len;
      note = g_strdup_printf(n > 1 ? "%d réglages" : "%d réglage", n);
    }
    GtkWidget *row = dt_app_preset_row_new(preset->name, note, _clicked, preset);
    g_free(note);
    char *name = g_strdup_printf("app-preset-%d", i);
    gtk_widget_set_name(row, name);
    g_free(name);
    dt_gui_connect_motion(row, NULL, _entered, _left, preset);
    g_ptr_array_add(_s.rows, row);
    dt_gui_box_add(preset->path ? _s.theirs_place : _s.ours_place, row);
    theirs |= preset->path != NULL;
  }
  gtk_widget_set_visible(_s.theirs, theirs);
}

void dt_app_presets_panel_refresh(void)
{
  if(!_s.card) return;
  _fill();
  _show();
}

static void _import(gpointer data)
{
  dt_app_sheet_open("lr", NULL);
}

GtkWidget *dt_app_presets_panel_build(void)
{
  GtkWidget *pad = dt_app_pad_new();
  dt_gui_add_class(pad, "app-prereglages");
  _s.help = dt_app_text_new("Passe sur un nom pour voir l’effet. Un préréglage ne touche ni au "
                            "cadre, ni à la retouche, ni aux masques.", DT_APP_TEXT_MUTED);
  _s.name = dt_app_text_new("", DT_APP_TEXT_SECTION);
  gtk_label_set_line_wrap_mode(GTK_LABEL(_s.name), PANGO_WRAP_WORD_CHAR);
  gtk_widget_set_name(_s.name, "app-preset-name");
  _s.amount = dt_app_slider_new("Intensité", 0, 200, 1, 100, 0, FALSE, " %");
  gtk_widget_set_name(_s.amount, "app-preset-amount");
  g_signal_connect(_s.amount, "value-changed", G_CALLBACK(_amount_changed), NULL);
  g_signal_connect(_s.amount, "value-committed", G_CALLBACK(_amount_done), NULL);
  GtkWidget *remove = dt_app_button_new("Retirer", _remove, NULL);
  gtk_widget_set_name(remove, "app-preset-remove");
  _s.card = dt_app_card_new();
  dt_gui_box_add(_s.card, _s.name, _s.amount, dt_app_row_new(remove, NULL));

  _s.ours_place = dt_gui_vbox();
  _s.theirs_place = dt_gui_vbox();
  _s.theirs = dt_gui_vbox(dt_app_list_title_new("Venus de Lightroom"), _s.theirs_place);
  GtkWidget *import = dt_app_primary_button_new("Importer de Lightroom…", _import, NULL);
  gtk_widget_set_name(import, "app-preset-import");
  dt_gui_box_add(pad, _s.help, _s.card, dt_app_list_title_new("Fournis"), _s.ours_place,
                 _s.theirs, dt_app_row_new(import, NULL));
  // they come and go by themselves
  gtk_widget_show_all(pad);
  gtk_widget_set_no_show_all(pad, TRUE);
  _s.rows = g_ptr_array_new();
  _fill();
  _show();
  return pad;
}

/* ---- the photo ---- */

static void _try_now(void)
{
  dt_app_preset_t *preset = _s.to_try;
  _s.to_try = NULL;
  const dt_app_preset_t *on = dt_app_photo_preset(NULL);
  if(!on || strcmp(on->name, preset->name)) _apply(preset);
  dt_app_preset_unref(preset);
}

void dt_app_presets_try(dt_app_preset_t *preset)
{
  dt_app_sheet_close();
  if(!dt_is_valid_imgid(dt_app_photo()))
  {
    dt_app_toast("Choisis d’abord une photo");
    return;
  }
  if(_s.to_try) dt_app_preset_unref(_s.to_try);
  _s.to_try = dt_app_preset_ref(preset);
  if(dt_app_in_darkroom() && dt_app_tool_is_open("prereglages")) _try_now();
  else dt_app_tool_open("prereglages");
}

void dt_app_presets_panel_opened(void)
{
  if(_s.to_try) _try_now();
  _show();
}

void dt_app_presets_panel_closed(void)
{
  _stop_hover();
  _end_move();
  dt_app_photo_preset_leave();
}

void dt_app_presets_panel_photo_changed(const dt_imgid_t imgid)
{
  dt_app_photo_preset_photo_changed();
  _show();
}

void dt_app_presets_panel_history_changed(void)
{
  // the photo under the pointer would not be the right one any more
  if(!dt_app_photo_preset_is_kept()) dt_app_photo_preset_preview(NULL);
  if(!_s.still_timer) _show();
}

gboolean dt_app_presets_panel_used(const dt_imgid_t imgid)
{
  return dt_app_photo_preset(NULL) != NULL;
}

/* ---- for the tests ---- */

void dt_app_presets_panel_describe(GString *json)
{
  double amount = 0.0, ms = 0.0;
  const dt_app_preset_t *on = dt_app_photo_preset(&amount);
  const char *drawn = dt_app_photo_preset_drawn(&ms);
  g_string_append(json, "\"applied\":");
  if(on) dt_app_probe_string(json, on->name);
  else g_string_append(json, "null");
  g_string_append(json, ",\"amount\":");
  dt_app_probe_number(json, amount);
  g_string_append(json, ",\"preview\":");
  if(drawn) dt_app_probe_string(json, drawn);
  else g_string_append(json, "null");
  g_string_append(json, ",\"preview_ms\":");
  dt_app_probe_number(json, ms);
  g_string_append(json, ",\"names\":[");
  GPtrArray *list = dt_app_presets_list();
  for(guint i = 0; i < list->len; i++)
  {
    if(i) g_string_append_c(json, ',');
    dt_app_probe_string(json, ((dt_app_preset_t *)g_ptr_array_index(list, i))->name);
  }
  g_ptr_array_unref(list);
  g_string_append(json, "]");
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
