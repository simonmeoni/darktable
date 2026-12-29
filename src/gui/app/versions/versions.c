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

#include "common/dtdata.h"
#include "common/history_snapshot.h"
#include "control/control.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "gui/app/app_commands.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_probe.h"
#include "gui/app/reglages/reglages_panel.h"
#include "gui/app/versions/versions_compare.h"
#include "gui/app/versions/versions_copy.h"
#include "gui/app/versions/versions_hand.h"
#include "gui/app/versions/versions_paste.h"
#include "gui/app/versions/versions_session.h"
#include "gui/app/versions/versions_store.h"
#include "views/view.h"

#define SHOWN_STEPS 14
#define NAME_LENGTH 200
#define THUMB_WIDTH 48
#define THUMB_HEIGHT 32

static struct
{
  GtkWidget *versions, *steps, *nothing;
  GList *list;           // of dt_app_version_t, in the order of the rows
  dt_imgid_t photo;      // the one the rows are for
  GtkWidget *paste;      // in the panel "Réglages"
  dt_imgid_t counted;    // the photo of count
  int count;
  guint update_id;
  gboolean told;         // a paste cut by the end of the last run
} _s = { .photo = NO_IMGID, .counted = NO_IMGID };

static void _update_later(void);

static dt_imgid_t _photo(void)
{
  return dt_app_in_darkroom() ? darktable.develop->image_storage.id : NO_IMGID;
}

/* ---- versions ---- */

static const dt_app_version_t *_version(gpointer data)
{
  return g_list_nth_data(_s.list, GPOINTER_TO_INT(data));
}

static void _save(gpointer data)
{
  const dt_imgid_t photo = _photo();
  if(!dt_is_valid_imgid(photo)) return;
  dt_app_session_flush();
  const gboolean saved = dt_is_valid_imgid(dt_app_version_save(photo));
  dt_app_toast(saved ? "Version enregistrée" : "Cette version n’a pas pu être enregistrée");
  _update_later();
}

static void _go_back(gpointer data)
{
  const dt_app_version_t *version = _version(data);
  const dt_imgid_t photo = _photo();
  if(!version || !dt_is_valid_imgid(photo) || dt_app_paste_refuses()) return;
  dt_app_versions_compare_end();
  int snapshot = 0, history_end = 0;
  char *label = g_strdup_printf("Retour à %s", version->name);
  // the masks kept as pictures
  dt_dtdata_merge(version->imgid, photo);
  dt_history_snapshot_undo_create(version->imgid, &snapshot, &history_end);
  dt_app_session_restore(version->imgid, snapshot, history_end, label);
  dt_history_snapshot_clear(version->imgid, snapshot);
  dt_app_toast(label);
  g_free(label);
}

static void _original(gpointer data)
{
  if(!dt_is_valid_imgid(_photo()) || dt_app_paste_refuses()) return;
  dt_app_versions_compare_end();
  dt_app_session_restore(NO_IMGID, 0, 0, "Retour à l’original");
  dt_app_toast("Retour à l’original");
}

static void _delete(gpointer data)
{
  const dt_app_version_t *version = _version(data);
  if(!version) return;
  if(dt_app_versions_compared() == version->imgid) dt_app_versions_compare_end();
  dt_app_version_delete(version->imgid);
  dt_app_toast("Version supprimée");
  _update_later();
}

static void _compare(gpointer data)
{
  const dt_app_version_t *version = _version(data);
  if(version) dt_app_versions_compare(version->imgid, version->name);
  _update_later();
}

/* ---- the name ---- */

static void _keep_name(GtkWidget *entry)
{
  // the row may be gone while its entry loses the keyboard
  if(g_object_get_data(G_OBJECT(entry), "app-gone")) return;
  const dt_app_version_t *version = _version(g_object_get_data(G_OBJECT(entry), "app-index"));
  if(!version) return;
  char *name = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(entry))));
  if(!name[0])
    gtk_entry_set_text(GTK_ENTRY(entry), version->name);
  else if(g_strcmp0(name, version->name))
  {
    dt_app_version_rename(version->imgid, name);
    dt_app_toast("Version renommée");
    _update_later();
  }
  g_free(name);
}

static void _name_done(GtkEntry *entry,
                       gpointer data)
{
  // losing the keyboard keeps the name
  dt_app_release_focus();
}

static void _name_left(GtkEventController *controller,
                       GtkWidget *entry)
{
  _keep_name(entry);
}

static gboolean _name_key(GtkEventControllerKey *controller,
                          const guint keyval,
                          const guint keycode,
                          const GdkModifierType state,
                          GtkWidget *entry)
{
  if(keyval != GDK_KEY_Escape) return FALSE;
  const dt_app_version_t *version = _version(g_object_get_data(G_OBJECT(entry), "app-index"));
  if(version) gtk_entry_set_text(GTK_ENTRY(entry), version->name);
  dt_app_release_focus();
  return TRUE;
}

/* ---- the panel ---- */

static gboolean _draw_thumb(GtkWidget *widget,
                            cairo_t *cr,
                            gpointer data)
{
  const int scale = gtk_widget_get_scale_factor(widget);
  const int width = gtk_widget_get_allocated_width(widget);
  const int height = gtk_widget_get_allocated_height(widget);
  cairo_surface_t *surface = NULL;
  dt_view_image_get_surface(GPOINTER_TO_INT(data), width * scale, height * scale, &surface, FALSE);
  if(!surface)
  {
    // it is drawn again when darktable has computed it
    dt_app_set_source_color(cr, widget, "app_card", 1.0);
    cairo_paint(cr);
    return TRUE;
  }
  const double w = cairo_image_surface_get_width(surface) / (double)scale;
  const double h = cairo_image_surface_get_height(surface) / (double)scale;
  cairo_translate(cr, (width - w) / 2.0, (height - h) / 2.0);
  cairo_scale(cr, 1.0 / scale, 1.0 / scale);
  cairo_set_source_surface(cr, surface, 0, 0);
  cairo_paint(cr);
  cairo_surface_destroy(surface);
  return TRUE;
}

static void _name_widget(GtkWidget *widget,
                         const char *what,
                         const int i)
{
  char *name = g_strdup_printf("app-version-%s-%d", what, i);
  gtk_widget_set_name(widget, name);
  g_free(name);
}

static GtkWidget *_row(const dt_app_version_t *version,
                       const int i)
{
  GtkWidget *thumb = gtk_drawing_area_new();
  gtk_widget_set_size_request(thumb, THUMB_WIDTH, THUMB_HEIGHT);
  g_signal_connect(thumb, "draw", G_CALLBACK(_draw_thumb), GINT_TO_POINTER(version->imgid));
  GtkWidget *back = dt_app_button_new("", _go_back, GINT_TO_POINTER(i));
  gtk_container_remove(GTK_CONTAINER(back), gtk_bin_get_child(GTK_BIN(back)));
  gtk_container_add(GTK_CONTAINER(back), thumb);
  dt_gui_add_class(back, "app-version-back");
  gtk_widget_set_tooltip_text(back, "Revenir à cette version");
  atk_object_set_name(gtk_widget_get_accessible(back), "Revenir à cette version");
  _name_widget(back, "revenir", i);

  GtkWidget *entry = gtk_entry_new();
  gtk_entry_set_max_length(GTK_ENTRY(entry), NAME_LENGTH);
  gtk_entry_set_width_chars(GTK_ENTRY(entry), 8);
  gtk_entry_set_text(GTK_ENTRY(entry), version->name);
  gtk_widget_set_tooltip_text(entry, version->name);
  gtk_widget_set_hexpand(entry, TRUE);
  gtk_widget_set_valign(entry, GTK_ALIGN_CENTER);
  atk_object_set_name(gtk_widget_get_accessible(entry), "Nom de la version");
  g_object_set_data(G_OBJECT(entry), "app-index", GINT_TO_POINTER(i));
  g_signal_connect(entry, "activate", G_CALLBACK(_name_done), NULL);
  dt_gui_connect_focus(entry, NULL, _name_left, entry);
  dt_gui_connect_key(entry, _name_key, entry);
  _name_widget(entry, "nom", i);

  GtkWidget *compare = dt_app_icon_button_new(DT_APP_ICON_BEFORE_AFTER,
                                              "Comparer avec cette version",
                                              _compare, GINT_TO_POINTER(i));
  _name_widget(compare, "comparer", i);
  dt_app_button_set_active(compare, dt_app_versions_compared() == version->imgid);
  GtkWidget *trash = dt_app_icon_button_new(DT_APP_ICON_TRASH, "Supprimer cette version",
                                            _delete, GINT_TO_POINTER(i));
  _name_widget(trash, "supprimer", i);

  GtkWidget *row = dt_gui_hbox(back, entry, compare, trash);
  dt_gui_add_class(row, "app-version");
  gtk_widget_show_all(row);
  return row;
}

static void _forget_entry(GtkWidget *widget,
                          gpointer data)
{
  if(GTK_IS_ENTRY(widget))
    g_object_set_data(G_OBJECT(widget), "app-gone", GINT_TO_POINTER(1));
  else if(GTK_IS_CONTAINER(widget))
    gtk_container_foreach(GTK_CONTAINER(widget), _forget_entry, NULL);
}

static gboolean _same_versions(const GList *a,
                               const GList *b)
{
  for(; a && b; a = g_list_next(a), b = g_list_next(b))
  {
    const dt_app_version_t *va = a->data, *vb = b->data;
    if(va->imgid != vb->imgid || g_strcmp0(va->name, vb->name)) return FALSE;
  }
  return !a && !b;
}

static void _show_versions(void)
{
  const dt_imgid_t photo = _photo();
  GList *list = dt_is_valid_imgid(photo) ? dt_app_versions_of(photo) : NULL;
  if(photo == _s.photo && _same_versions(list, _s.list))
  {
    g_list_free_full(list, dt_app_version_free);
    // which one is compared
    GList *rows = gtk_container_get_children(GTK_CONTAINER(_s.versions));
    const GList *v = _s.list;
    for(const GList *l = rows; l && v; l = g_list_next(l), v = g_list_next(v))
    {
      GList *in = gtk_container_get_children(GTK_CONTAINER(l->data));
      dt_app_button_set_active(g_list_nth_data(in, 2), dt_app_versions_compared()
                               == ((dt_app_version_t *)v->data)->imgid);
      g_list_free(in);
    }
    g_list_free(rows);
    return;
  }
  gtk_container_foreach(GTK_CONTAINER(_s.versions), _forget_entry, NULL);
  dt_gui_container_destroy_children(GTK_CONTAINER(_s.versions));
  g_list_free_full(_s.list, dt_app_version_free);
  _s.list = list;
  _s.photo = photo;
  int i = 0;
  for(const GList *l = list; l; l = g_list_next(l)) dt_gui_box_add(_s.versions, _row(l->data, i++));
}

static void _step(gpointer data)
{
  if(dt_app_paste_refuses()) return;
  dt_app_versions_compare_end();
  dt_app_session_go(GPOINTER_TO_INT(data));
}

static void _show_steps(void)
{
  dt_gui_container_destroy_children(GTK_CONTAINER(_s.steps));
  const char *label = NULL;
  dt_app_session_step_t step;
  // the state at the opening alone is no history
  const gboolean any = dt_app_session_step(1, &label) != DT_APP_SESSION_NONE;
  gtk_widget_set_visible(_s.nothing, !any);
  for(int i = 0; any && i < SHOWN_STEPS; i++)
  {
    if((step = dt_app_session_step(i, &label)) == DT_APP_SESSION_NONE) break;
    const gboolean here = step == DT_APP_SESSION_CURRENT;
    GtkWidget *button = dt_app_button_new("", _step, GINT_TO_POINTER(i));
    gtk_container_remove(GTK_CONTAINER(button), gtk_bin_get_child(GTK_BIN(button)));
    GtkWidget *text = dt_app_text_new(label, DT_APP_TEXT_NORMAL);
    gtk_widget_set_hexpand(text, TRUE);
    GtkWidget *note = dt_app_text_new(here && i ? "affichée" : i ? "" : "dernière",
                                      DT_APP_TEXT_MUTED);
    gtk_widget_set_hexpand(note, FALSE);
    gtk_widget_set_halign(note, GTK_ALIGN_END);
    gtk_label_set_line_wrap(GTK_LABEL(note), FALSE);
    GtkWidget *content = dt_gui_hbox(text, note);
    gtk_widget_set_hexpand(content, TRUE);
    gtk_container_add(GTK_CONTAINER(button), content);
    dt_gui_add_class(button, "app-step");
    if(here) dt_gui_add_class(button, "app-here");
    atk_object_set_name(gtk_widget_get_accessible(button), label);
    char *name = g_strdup_printf("app-etape-%d", i);
    gtk_widget_set_name(button, name);
    g_free(name);
    gtk_widget_show_all(button);
    dt_gui_box_add(_s.steps, button);
  }
}

static gboolean _update(gpointer data)
{
  _s.update_id = 0;
  _s.counted = NO_IMGID;
  dt_app_refresh();
  if(!_s.versions) return G_SOURCE_REMOVE;
  _show_versions();
  _show_steps();
  return G_SOURCE_REMOVE;
}

// not now: the caller may be a button of a row that goes
static void _update_later(void)
{
  if(!_s.update_id) _s.update_id = g_idle_add(_update, NULL);
}

static void _thumb_updated(gpointer instance,
                           const dt_imgid_t imgid,
                           gpointer data)
{
  if(!_s.versions) return;
  for(const GList *l = _s.list; l; l = g_list_next(l))
    if(((dt_app_version_t *)l->data)->imgid == imgid)
      gtk_widget_queue_draw(_s.versions);
}

static GtkWidget *_build(void)
{
  GtkWidget *pad = dt_app_pad_new();
  GtkWidget *save = dt_app_primary_button_new("Enregistrer une version", _save, NULL);
  gtk_widget_set_name(save, "app-version-enregistrer");
  gtk_widget_set_halign(save, GTK_ALIGN_START);
  _s.versions = dt_gui_vbox();

  GtkWidget *original = dt_app_button_new("", _original, NULL);
  gtk_container_remove(GTK_CONTAINER(original), gtk_bin_get_child(GTK_BIN(original)));
  GtkWidget *content = dt_gui_hbox(dt_app_icon_new(DT_APP_ICON_PHOTO, 18),
                                   dt_app_text_new("Originale", DT_APP_TEXT_NORMAL));
  gtk_box_set_spacing(GTK_BOX(content), 9);
  gtk_container_add(GTK_CONTAINER(original), content);
  dt_gui_add_class(original, "app-version-back");
  gtk_widget_set_name(original, "app-version-originale");
  gtk_widget_set_tooltip_text(original, "Revenir à la photo telle qu’elle est arrivée");
  atk_object_set_name(gtk_widget_get_accessible(original), "Originale");

  dt_gui_box_add(pad, save, _s.versions, original,
                 dt_app_text_new("Revenir à une version crée une étape, que tu peux annuler.",
                                 DT_APP_TEXT_MUTED));

  GtkWidget *history = dt_app_section_new("versions/historique", "Historique de la session", TRUE);
  gtk_widget_set_name(history, "app-versions-historique");
  _s.steps = dt_gui_vbox();
  _s.nothing = dt_app_text_new("Rien encore.", DT_APP_TEXT_MUTED);
  gtk_widget_set_no_show_all(_s.nothing, TRUE);
  dt_gui_box_add(dt_app_section_body(history), _s.nothing, _s.steps);

  GtkWidget *box = dt_gui_vbox(pad, history);
  dt_gui_add_class(box, "app-versions");
  return box;
}

static void _photo_changed(const dt_imgid_t imgid)
{
  dt_app_versions_compare_end();
  _update_later();
}

static void _closed(void)
{
  dt_app_versions_compare_end();
}

static gboolean _escape(void)
{
  const gboolean ended = dt_app_versions_compare_end();
  if(ended) _update_later();
  return ended;
}

// the panel "Réglages" is only made when it is opened, and then the frame asks
// for the dots
static void _follow_reglages(void)
{
  if(!_s.paste && dt_app_tool_widget("reglages"))
  {
    GtkWidget *copy = dt_app_icon_button_new(DT_APP_ICON_COPY, "Copier les réglages (Cmd Maj C)",
                                             dt_app_copy_clicked, NULL);
    gtk_widget_set_name(copy, "app-reglages-copier");
    gtk_widget_set_hexpand(copy, TRUE);
    gtk_widget_set_halign(copy, GTK_ALIGN_END);
    _s.paste = dt_app_icon_button_new(DT_APP_ICON_PASTE, "Coller les réglages (Cmd Maj V)",
                                      dt_app_paste_clicked, NULL);
    gtk_widget_set_name(_s.paste, "app-reglages-coller");
    dt_app_command_tooltip(copy, "versions/copier");
    dt_app_command_tooltip(_s.paste, "versions/coller");
    dt_app_reglages_add_action(copy);
    dt_app_reglages_add_action(_s.paste);
  }
  if(_s.paste) gtk_widget_set_sensitive(_s.paste, dt_app_can_paste());
}

static gboolean _used(const dt_imgid_t imgid)
{
  _follow_reglages();
  if(!_s.told)
  {
    _s.told = TRUE;
    dt_app_paste_tell_interrupted();
  }
  if(_s.counted != imgid)
  {
    _s.counted = imgid;
    _s.count = dt_is_valid_imgid(imgid) ? dt_app_versions_count(imgid) : 0;
  }
  return _s.count > 0;
}

/* ---- for the tests ---- */

static void _state(const char *argument,
                   GString *json)
{
  g_string_append(json, "{");
  dt_app_copy_describe(json);
  g_string_append_printf(json, ",\"compared\":%d,\"compare_ready\":%s,\"versions\":[",
                         dt_is_valid_imgid(dt_app_versions_compared())
                         ? dt_app_versions_compared() : 0,
                         dt_app_versions_compare_ready() ? "true" : "false");
  GList *list = dt_app_versions_of(dt_app_photo());
  for(const GList *l = list; l; l = g_list_next(l))
  {
    const dt_app_version_t *version = l->data;
    g_string_append_printf(json, "%s{\"imgid\":%d,\"name\":", l == list ? "" : ",",
                           version->imgid);
    dt_app_probe_string(json, version->name);
    g_string_append_c(json, '}');
  }
  g_list_free_full(list, dt_app_version_free);
  g_string_append(json, "],\"steps\":[");
  const char *label = NULL;
  int current = -1;
  dt_app_session_step_t step;
  for(int i = 0; (step = dt_app_session_step(i, &label)) != DT_APP_SESSION_NONE; i++)
  {
    if(step == DT_APP_SESSION_CURRENT) current = i;
    if(i) g_string_append_c(json, ',');
    dt_app_probe_string(json, label);
  }
  g_string_append_printf(json, "],\"step\":%d}", current);
}

static gboolean _copy_key(void)
{
  dt_app_copy();
  return TRUE;
}

static gboolean _paste_key(void)
{
  dt_app_paste();
  return TRUE;
}

static void _slowly(const char *argument,
                    GString *answer)
{
  dt_app_hand_slowly(atoi(argument));
}

void dt_app_versions_register(void)
{
  static const dt_app_key_t keys[] =
  {
    { "versions/copier", "<Primary><Shift>c", "Copier / coller les réglages", "Partout", _copy_key,
      .everywhere = TRUE },
    { "versions/coller", "<Primary><Shift>v", "Copier / coller les réglages", "Partout", _paste_key,
      .everywhere = TRUE },
    { NULL }
  };
  static const dt_app_tool_t tool =
  {
    .id = "versions",
    .title = "Versions",
    .tooltip = "Versions",
    .icon = DT_APP_ICON_VERSIONS,
    .place = DT_APP_RIGHT,
    .build = _build,
    .closed = _closed,
    .photo_changed = _photo_changed,
    .escape = _escape,
    .used = _used,
    .keys = keys,
  };
  dt_app_register_tool(&tool);
  dt_app_copy_register();
  dt_app_versions_store_register(_update_later);
  dt_app_session_register(_update_later);
  dt_app_probe_connect("versions-state", _state);
  dt_app_probe_connect("paste-slowly", _slowly);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_MIPMAP_UPDATED, _thumb_updated, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
