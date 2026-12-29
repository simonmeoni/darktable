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

#include "gui/app/albums/albums_model.h"
#include "gui/app/albums/albums_names.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/export/export.h"
#include "common/collection.h"
#include "common/database.h"
#include "common/debug.h"
#include "control/conf.h"
#include "control/control.h"
#include "dtgtk/thumbtable.h"
#include "gui/drag_and_drop.h"
#include "views/view.h"

#define COVER_WIDTH 33
#define COVER_HEIGHT 21
#define LETTERS_MAX 120 // letters

static struct
{
  GtkWidget *all, *count, *list, *add, *entry;
  GHashTable *rows;        // album -> its button
  GString *shown;          // what the list was built from: rebuilt only if it changes
  guint editing;           // the album whose name is typed; NEW for a new one
  guint refresh_id;
  // in the panel at the right of the grid
  GtkWidget *help, *remove, *into, *into_row;
  GString *into_shown;
} _a;

#define NEW G_MAXUINT

static void _refresh_later(void);
static gboolean _refresh(gpointer data);

/* ---- what is done, and said ---- */

static char *_title(const guint id)
{
  dt_app_album_t *album = dt_app_album_get(id);
  char *title = album ? g_strdup(dt_app_album_title(album->tag)) : NULL;
  dt_app_album_free(album);
  return title;
}

static void _say(char *text)
{
  dt_app_toast(text);
  g_free(text);
}

static void _add_photos(const guint id,
                        const GList *photos)
{
  char *title = _title(id);
  if(!title) return;
  const int n = dt_app_album_add(id, photos);
  const int asked = g_list_length((GList *)photos);
  if(n)
    _say(g_strdup_printf("%d photo%s à %s", n, n > 1 ? "s ajoutées" : " ajoutée", title));
  else
    _say(g_strdup_printf(asked > 1 ? "Ces photos sont déjà dans %s"
                                   : "Cette photo est déjà dans %s", title));
  g_free(title);
}

static void _remove_photos(gpointer data)
{
  const guint id = dt_app_album_shown();
  char *title = _title(id);
  if(!title) return;
  GList *photos = dt_app_photos();
  const int n = dt_app_album_remove(id, photos);
  g_list_free(photos);
  if(n)
    _say(g_strdup_printf("%d photo%s de %s, sans être supprimée%s", n,
                         n > 1 ? "s retirées" : " retirée", title, n > 1 ? "s" : ""));
  g_free(title);
}

static void _delete(gpointer data)
{
  const guint id = GPOINTER_TO_UINT(data);
  char *title = _title(id);
  if(!title) return;
  dt_app_album_delete(id);
  _say(g_strdup_printf("Album %s supprimé. Les photos restent, Cmd Z pour annuler", title));
  g_free(title);
}

/* ---- names, typed in place ---- */

static void _stop_editing(void)
{
  if(!_a.editing) return;
  _a.editing = 0;
  if(_a.entry && gtk_widget_has_focus(_a.entry)) dt_app_release_focus();
  _refresh_later();
}

// left: the field was left for something else, it is not the time to complain
static void _use_name(const gboolean left)
{
  if(!_a.editing) return;
  const guint id = _a.editing;
  char *text = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(_a.entry))));
  const char *why = NULL;
  gboolean done = !text[0];
  if(text[0] && id == NEW)
  {
    // the chosen photos of the grid go in it, as in Lightroom
    GList *photos = dt_app_view() == DT_APP_GRID
                      ? dt_app_without_versions(dt_app_photos()) : NULL;
    const int n = g_list_length(photos);
    done = dt_app_album_create(text, photos, &why) != 0;
    g_list_free(photos);
    if(done && n)
      _say(g_strdup_printf("Album %s créé avec %d photo%s", text, n, n > 1 ? "s" : ""));
    else if(done)
      _say(g_strdup_printf("Album %s créé", text));
  }
  else if(text[0])
    done = dt_app_album_rename(id, text, &why);
  g_free(text);
  if(!done) dt_app_toast(why);
  if(done || left) _stop_editing();
}

static void _entry_activated(GtkEntry *entry,
                             gpointer data)
{
  _use_name(FALSE);
}

static void _entry_left(GtkEventController *controller,
                        gpointer data)
{
  // the whole window losing the keyboard is not the end of the typing
  if(gtk_window_is_active(GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)))) _use_name(TRUE);
}

static gboolean _entry_key(GtkEventControllerKey *controller,
                           const guint keyval,
                           const guint keycode,
                           const GdkModifierType state,
                           gpointer data)
{
  if(keyval != GDK_KEY_Escape) return FALSE;
  _stop_editing();
  return TRUE;
}

static gboolean _focus_entry(gpointer data)
{
  if(_a.entry && _a.editing)
  {
    gtk_widget_grab_focus(_a.entry);
    gtk_editable_select_region(GTK_EDITABLE(_a.entry), 0, -1);
  }
  return G_SOURCE_REMOVE;
}

static void _edit(gpointer data)
{
  _a.editing = GPOINTER_TO_UINT(data);
  _refresh_later();
}

static GtkWidget *_entry_new(const char *text)
{
  GtkWidget *entry = gtk_entry_new();
  gtk_widget_set_name(entry, "app-album-entry");
  gtk_entry_set_text(GTK_ENTRY(entry), text);
  gtk_entry_set_max_length(GTK_ENTRY(entry), LETTERS_MAX);
  gtk_entry_set_width_chars(GTK_ENTRY(entry), 1);
  gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Nom, puis Entrée");
  gtk_widget_set_tooltip_text(entry, "« Dossier / Nom » range l’album dans un dossier");
  atk_object_set_name(gtk_widget_get_accessible(entry), "Nom de l’album");
  g_signal_connect(entry, "activate", G_CALLBACK(_entry_activated), NULL);
  dt_gui_connect_key(entry, _entry_key, NULL);
  dt_gui_connect_focus(entry, NULL, _entry_left, NULL);
  gtk_widget_show(entry);
  return entry;
}

/* ---- menu ---- */

// the album and the preset in one pointer: the menu frees nothing
static void _export(gpointer data)
{
  const guint both = GPOINTER_TO_UINT(data);
  dt_app_export_album(both / DT_APP_EXPORT_PRESETS, both % DT_APP_EXPORT_PRESETS);
}

static void _export_sheet(gpointer data)
{
  dt_app_export_open_album(GPOINTER_TO_UINT(data));
}

static gboolean _open_menu(gpointer data);

static void _menu(GtkWidget *widget,
                  const int x,
                  const int y,
                  gpointer data)
{
  const guint id = GPOINTER_TO_UINT(data);
  if(_a.editing)
  {
    // the menu takes the keyboard, that is the end of the typing: the rows are
    // built again, and the menu would go with this one
    _use_name(TRUE);
    if(_a.refresh_id) g_source_remove(_a.refresh_id);
    _refresh(NULL);
    // once the new rows have their place
    g_idle_add(_open_menu, data);
    return;
  }
  dt_app_album_t *album = dt_app_album_get(id);
  if(!album) return;
  dt_app_menu_t *menu = dt_app_menu_new(dt_app_album_title(album->tag));
  for(guint preset = 0; preset < DT_APP_EXPORT_PRESETS; preset++)
  {
    char *label = g_strdup_printf("Exporter en %s", dt_app_export_preset_name(preset));
    char *note = dt_app_export_preset_note(preset);
    dt_app_menu_add(menu, label, note, album->count ? _export : NULL,
                    GUINT_TO_POINTER(id * DT_APP_EXPORT_PRESETS + preset));
    g_free(note);
    g_free(label);
  }
  dt_app_menu_add(menu, "Choisir les réglages…", NULL, album->count ? _export_sheet : NULL, data);
  dt_app_menu_add_separator(menu);
  dt_app_menu_add(menu, "Renommer", NULL, _edit, data);
  dt_app_menu_add(menu, "Supprimer l’album", NULL, _delete, data);
  dt_app_album_free(album);
  dt_app_menu_popup(menu, widget, x, y);
}

static gboolean _open_menu(gpointer data)
{
  GtkWidget *button = g_hash_table_lookup(_a.rows, data);
  if(button) _menu(button, gtk_widget_get_allocated_width(button), 0, data);
  return G_SOURCE_REMOVE;
}

static void _dots(gpointer data)
{
  _open_menu(data);
}

// not while a menu is open: it would cover its title
static gboolean _tooltip(GtkWidget *widget,
                         const int x,
                         const int y,
                         const gboolean keyboard,
                         GtkTooltip *tooltip,
                         gpointer text)
{
  if(gtk_grab_get_current()) return FALSE;
  gtk_tooltip_set_text(tooltip, text);
  return TRUE;
}

static void _set_tooltip(GtkWidget *widget,
                         const char *text)
{
  gtk_widget_set_tooltip_text(widget, NULL);
  gtk_widget_set_has_tooltip(widget, TRUE);
  g_signal_connect_data(widget, "query-tooltip", G_CALLBACK(_tooltip), g_strdup(text),
                        (GClosureNotify)g_free, 0);
}

// only for a name that is cut
static gboolean _name_tooltip(GtkWidget *widget,
                              const int x,
                              const int y,
                              const gboolean keyboard,
                              GtkTooltip *tooltip,
                              gpointer label)
{
  if(gtk_grab_get_current() || !pango_layout_is_ellipsized(gtk_label_get_layout(label)))
    return FALSE;
  gtk_tooltip_set_text(tooltip, gtk_label_get_text(label));
  return TRUE;
}

/* ---- rows ---- */

static void _show(gpointer data)
{
  dt_app_album_show(GPOINTER_TO_UINT(data));
}

static gboolean _cover_draw(GtkWidget *widget,
                            cairo_t *cr,
                            gpointer data)
{
  const int width = gtk_widget_get_allocated_width(widget);
  const int height = gtk_widget_get_allocated_height(widget);
  cairo_surface_t *surface = NULL;
  // the whole of the little frame is filled, whatever the shape of the photo
  dt_view_image_get_surface(GPOINTER_TO_INT(data), 2 * width, 2 * width, &surface, FALSE);
  if(!surface) return FALSE;
  double sx = 1.0, sy = 1.0;
  cairo_surface_get_device_scale(surface, &sx, &sy);
  const double w = cairo_image_surface_get_width(surface) / sx;
  const double h = cairo_image_surface_get_height(surface) / sy;
  const double scale = MAX(width / w, height / h);
  cairo_translate(cr, width / 2.0, height / 2.0);
  cairo_scale(cr, scale, scale);
  cairo_set_source_surface(cr, surface, -w / 2.0, -h / 2.0);
  cairo_paint(cr);
  cairo_surface_destroy(surface);
  return FALSE;
}

static void _dropped(GtkWidget *widget,
                     GdkDragContext *context,
                     const gint x,
                     const gint y,
                     GtkSelectionData *selection,
                     const guint target,
                     const guint time,
                     gpointer data)
{
  const int bytes = gtk_selection_data_get_length(selection);
  if(target != DND_TARGET_IMGID || bytes <= 0) return;
  const dt_imgid_t *ids = (const dt_imgid_t *)gtk_selection_data_get_data(selection);
  GList *photos = NULL;
  for(int i = bytes / (int)sizeof(dt_imgid_t) - 1; i >= 0; i--)
    photos = g_list_prepend(photos, GINT_TO_POINTER(ids[i]));
  photos = dt_app_without_versions(photos);
  _add_photos(GPOINTER_TO_UINT(data), photos);
  g_list_free(photos);
}

static GtkWidget *_count_new(const int count)
{
  char *text = g_strdup_printf("%d", count);
  GtkWidget *label = gtk_label_new(text);
  g_free(text);
  dt_gui_add_class(label, "app-muted");
  return label;
}

static GtkWidget *_row_new(const dt_app_album_t *album)
{
  const gpointer id = GUINT_TO_POINTER(album->id);
  const char *title = dt_app_album_title(album->tag);
  GtkWidget *button = dt_app_button_new("", _show, id);
  dt_gui_remove_class(button, "app-outlined");
  dt_gui_add_class(button, "app-album");
  char *name = g_strdup_printf("app-album-%u", album->id);
  gtk_widget_set_name(button, name);
  g_free(name);
  atk_object_set_name(gtk_widget_get_accessible(button), title);

  GtkWidget *label = gtk_label_new(title);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0);
  gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
  gtk_widget_set_has_tooltip(button, TRUE);
  g_signal_connect(button, "query-tooltip", G_CALLBACK(_name_tooltip), label);
  GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  GtkWidget *cover = gtk_drawing_area_new();
  gtk_widget_set_size_request(cover, COVER_WIDTH, COVER_HEIGHT);
  gtk_widget_set_valign(cover, GTK_ALIGN_CENTER);
  if(dt_is_valid_imgid(album->cover))
    g_signal_connect_data(cover, "draw", G_CALLBACK(_cover_draw), GINT_TO_POINTER(album->cover),
                          NULL, 0);
  dt_gui_box_add(content, cover, dt_gui_expand(label), _count_new(album->count));
  gtk_container_remove(GTK_CONTAINER(button), gtk_bin_get_child(GTK_BIN(button)));
  gtk_container_add(GTK_CONTAINER(button), content);
  gtk_widget_set_hexpand(button, TRUE);
  g_hash_table_insert(_a.rows, id, button);

  dt_app_connect_menu(button, _menu, id);
  gtk_drag_dest_set(button, GTK_DEST_DEFAULT_ALL, target_list_internal, n_targets_internal,
                    GDK_ACTION_COPY | GDK_ACTION_MOVE);
  g_signal_connect(button, "drag-data-received", G_CALLBACK(_dropped), id);

  GtkWidget *dots = dt_app_icon_button_new(DT_APP_ICON_DOTS, "Exporter, renommer…", _dots, id);
  _set_tooltip(dots, "Exporter, renommer…");
  char *actions = g_strdup_printf("Actions pour l’album %s", title);
  atk_object_set_name(gtk_widget_get_accessible(dots), actions);
  g_free(actions);
  name = g_strdup_printf("app-album-menu-%u", album->id);
  gtk_widget_set_name(dots, name);
  g_free(name);
  dt_gui_add_class(dots, "app-album-dots");

  GtkWidget *row = dt_gui_hbox(button, dots);
  gtk_widget_show_all(row);
  return row;
}

static void _describe_albums(const GList *albums,
                             GString *text)
{
  g_string_assign(text, "");
  for(const GList *l = albums; l; l = g_list_next(l))
  {
    const dt_app_album_t *album = l->data;
    g_string_append_printf(text, "%u %d %d %s\n", album->id, album->count, album->cover, album->tag);
  }
}

static void _build_list(const GList *albums)
{
  _a.entry = NULL;
  g_hash_table_remove_all(_a.rows);
  dt_gui_container_destroy_children(GTK_CONTAINER(_a.list));
  char *last = NULL;
  for(const GList *l = albums; l; l = g_list_next(l))
  {
    const dt_app_album_t *album = l->data;
    char *folder = dt_app_album_folder(album->tag);
    if(!folder) folder = g_strdup(DT_APP_ALBUMS_ROOT);
    if(g_strcmp0(folder, last))
    {
      GtkWidget *header = dt_app_text_new(folder, DT_APP_TEXT_MUTED);
      dt_gui_add_class(header, "app-album-folder");
      dt_gui_box_add(_a.list, header);
    }
    g_free(last);
    last = folder;
    if(_a.editing == album->id)
    {
      _a.entry = _entry_new(dt_app_album_title(album->tag));
      dt_gui_box_add(_a.list, _a.entry);
    }
    else
      dt_gui_box_add(_a.list, _row_new(album));
  }
  g_free(last);
  if(_a.editing == NEW)
  {
    _a.entry = _entry_new("");
    dt_gui_box_add(_a.list, _a.entry);
  }
  gtk_widget_set_visible(_a.add, _a.editing != NEW);
  if(_a.entry) g_idle_add(_focus_entry, NULL);
  else _a.editing = 0;
}

static void _update_count(void)
{
  int n = 0;
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db),
                              "SELECT COUNT(*) FROM main.images WHERE (flags & ?1) = 0",
                              -1, &stmt, NULL);
  // the saved versions of a photo are hidden rows
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, DT_IMAGE_REMOVE);
  if(sqlite3_step(stmt) == SQLITE_ROW) n = sqlite3_column_int(stmt, 0);
  sqlite3_finalize(stmt);
  gchar *text = g_strdup_printf("%d", n);
  gtk_label_set_text(GTK_LABEL(_a.count), text);
  g_free(text);
}

/* ---- the panel at the right of the grid ---- */

static void _into_chosen(const int index,
                         gpointer data)
{
  const guint *ids = g_object_get_data(G_OBJECT(_a.into), "app-albums");
  const guint id = index > 0 ? ids[index - 1] : 0;
  dt_app_list_set(_a.into, 0);
  if(!id) return;
  GList *photos = dt_app_without_versions(dt_app_photos());
  if(photos) _add_photos(id, photos);
  g_list_free(photos);
}

static void _build_into(const GList *albums)
{
  const int n = g_list_length((GList *)albums);
  char **labels = g_new0(char *, n + 2);
  guint *ids = g_new0(guint, n + 1);
  labels[0] = g_strdup("Choisir…");
  int i = 0;
  for(const GList *l = albums; l; l = g_list_next(l), i++)
  {
    const dt_app_album_t *album = l->data;
    ids[i] = album->id;
    char **parts = g_strsplit(album->tag + strlen(DT_APP_ALBUMS), "|", -1);
    labels[i + 1] = g_strjoinv(" / ", parts);
    g_strfreev(parts);
  }
  if(_a.into) gtk_widget_destroy(_a.into);
  _a.into = dt_app_list_new((const char *const *)labels, n + 1, 0, _into_chosen, NULL);
  g_object_set_data_full(G_OBJECT(_a.into), "app-albums", ids, g_free);
  gtk_widget_set_name(_a.into, "app-selection-into");
  atk_object_set_name(gtk_widget_get_accessible(_a.into), "Ajouter à l’album");
  gtk_widget_set_hexpand(_a.into, TRUE);
  // a long name must not make the panel wider
  GList *cells = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(_a.into));
  if(cells) g_object_set(cells->data, "ellipsize", PANGO_ELLIPSIZE_END, "width-chars", 10, NULL);
  g_list_free(cells);
  dt_gui_box_add(_a.into_row, _a.into);
  g_strfreev(labels);
}

static gboolean _by_hand(void)
{
  return dt_conf_get_int("plugins/lighttable/filtering/sort0") == DT_COLLECTION_SORT_CUSTOM_ORDER;
}

static void _update_selection(void)
{
  if(!_a.help) return;
  GList *photos = dt_app_photos();
  const gboolean any = photos != NULL;
  g_list_free(photos);
  const gboolean album = dt_app_album_shown() != 0;
  gtk_label_set_text(GTK_LABEL(_a.help), _by_hand()
                     ? "Glisse une photo pour changer l’ordre de l’album."
                     : "Pour ranger à la main, trie par « Ordre de l’album ».");
  gtk_widget_set_visible(_a.help, album);
  gtk_widget_set_visible(_a.remove, album);
  gtk_widget_set_sensitive(_a.remove, any);
  gtk_widget_set_sensitive(_a.into, any);
}

static void _attach_to_selection(void)
{
  GtkWidget *pad = dt_app_tool_widget("selection");
  if(_a.help || !pad) return;
  _a.help = dt_app_text_new("", DT_APP_TEXT_MUTED);
  gtk_widget_set_name(_a.help, "app-selection-help");
  _a.remove = dt_app_button_new("Retirer de l’album", _remove_photos, NULL);
  gtk_widget_set_name(_a.remove, "app-selection-remove");
  gtk_widget_set_halign(_a.remove, GTK_ALIGN_START);
  _a.into_row = dt_gui_vbox(dt_app_text_new("Ajouter à l’album", DT_APP_TEXT_NORMAL));
  gtk_widget_show_all(_a.into_row);
  _a.into_shown = g_string_new("?");
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  dt_gui_add_class(box, "app-albums-selection");
  dt_gui_box_add(box, _a.help, _a.remove, _a.into_row);
  gtk_widget_show(box);
  gtk_widget_set_no_show_all(_a.help, TRUE);
  gtk_widget_set_no_show_all(_a.remove, TRUE);
  dt_gui_box_add(pad, box);
}

/* ---- keeping them up to date ---- */

static gboolean _all_shown(void)
{
  if(dt_conf_get_int("plugins/lighttable/collect/num_rules") != 1
     || dt_conf_get_int("plugins/lighttable/collect/item0") != DT_COLLECTION_PROP_FILMROLL)
    return FALSE;
  char *text = dt_conf_get_string("plugins/lighttable/collect/string0");
  const gboolean all = !text[0] || !g_strcmp0(text, "%");
  g_free(text);
  return all;
}

static gboolean _menu_is_open(void)
{
  GtkWidget *grab = gtk_grab_get_current();
  GtkWidget *popover = grab ? gtk_widget_get_ancestor(grab, GTK_TYPE_POPOVER) : NULL;
  GtkWidget *row = popover ? gtk_popover_get_relative_to(GTK_POPOVER(popover)) : NULL;
  return row && _a.list && gtk_widget_is_ancestor(row, _a.list);
}

// a row that goes between the press and the release takes the click with it
static gboolean _mouse_is_down(void)
{
  GdkWindow *window = _a.list ? gtk_widget_get_window(_a.list) : NULL;
  if(!window) return FALSE;
  GdkSeat *seat = gdk_display_get_default_seat(gdk_window_get_display(window));
  GdkModifierType state = 0;
  gdk_window_get_device_position(window, gdk_seat_get_pointer(seat), NULL, NULL, &state);
  return (state & (GDK_BUTTON1_MASK | GDK_BUTTON3_MASK)) != 0;
}

static gboolean _refresh(gpointer data)
{
  _a.refresh_id = 0;
  // a menu goes with its row when the rows are built again
  if(_menu_is_open() || _mouse_is_down())
  {
    // after the idle that destroys a closed menu: its row must outlive it
    _a.refresh_id = g_timeout_add_full(G_PRIORITY_LOW, 100, _refresh, NULL, NULL);
    return G_SOURCE_REMOVE;
  }
  if(!dt_app_shell_active()) return G_SOURCE_REMOVE;
  dt_app_album_follow();
  _attach_to_selection();
  GList *albums = dt_app_albums();
  GString *text = g_string_new(NULL);
  _describe_albums(albums, text);
  if(_a.help && !g_string_equal(text, _a.into_shown))
  {
    g_string_assign(_a.into_shown, text->str);
    _build_into(albums);
  }
  _update_selection();
  if(_a.list)
  {
    const guint shown = dt_app_album_shown();
    g_string_append_printf(text, "%u", _a.editing);
    if(!g_string_equal(text, _a.shown))
    {
      // what is being typed stays there when a job changes the albums
      char *typed = _a.entry && _a.editing && gtk_widget_has_focus(_a.entry)
                      ? g_strdup(gtk_entry_get_text(GTK_ENTRY(_a.entry))) : NULL;
      const guint editing = _a.editing;
      _a.editing = 0;
      if(typed) dt_app_release_focus();
      _a.editing = editing;
      g_string_assign(_a.shown, text->str);
      _build_list(albums);
      if(typed && _a.entry) gtk_entry_set_text(GTK_ENTRY(_a.entry), typed);
      g_free(typed);
    }
    GHashTableIter iter;
    gpointer id, button;
    g_hash_table_iter_init(&iter, _a.rows);
    while(g_hash_table_iter_next(&iter, &id, &button))
      dt_app_button_set_active(button, GPOINTER_TO_UINT(id) == shown);
    dt_app_button_set_active(_a.all, _all_shown());
    _update_count();
  }
  g_string_free(text, TRUE);
  g_list_free_full(albums, dt_app_album_free);
  return G_SOURCE_REMOVE;
}

static void _refresh_later(void)
{
  if(!_a.refresh_id) _a.refresh_id = g_idle_add(_refresh, NULL);
}

static void _tags_changed(gpointer instance,
                          gpointer data)
{
  _refresh_later();
}

static void _collection_changed(gpointer instance,
                                const dt_collection_change_t change,
                                const dt_collection_properties_t property,
                                gpointer imgs,
                                const int next,
                                gpointer data)
{
  _refresh_later();
}

static void _thumb_changed(gpointer instance,
                           const dt_imgid_t imgid,
                           gpointer data)
{
  if(_a.list) gtk_widget_queue_draw(_a.list);
}

/* views/map.c listens to the same drops from the start, whatever the view
   (_view_map_dnd_remove_callback), and takes the place off the photos: right
   when they come from the map, a loss when they are only put in order. */
static void _let_map_hear(GtkWidget *table,
                          const gboolean hear)
{
  static gboolean hears = TRUE;
  if(hear == hears) return;
  hears = hear;
  const guint id = g_signal_lookup("drag-data-received", GTK_TYPE_WIDGET);
  dt_thumbtable_t *own = dt_ui_thumbtable(darktable.gui->ui);
  // all but the handler of the grid itself
  if(hear)
  {
    g_signal_handlers_block_matched(table, G_SIGNAL_MATCH_ID | G_SIGNAL_MATCH_DATA,
                                    id, 0, NULL, NULL, own);
    g_signal_handlers_unblock_matched(table, G_SIGNAL_MATCH_ID, id, 0, NULL, NULL, NULL);
  }
  else
  {
    g_signal_handlers_block_matched(table, G_SIGNAL_MATCH_ID, id, 0, NULL, NULL, NULL);
    g_signal_handlers_unblock_matched(table, G_SIGNAL_MATCH_ID | G_SIGNAL_MATCH_DATA,
                                      id, 0, NULL, NULL, own);
  }
}

static void _drag_begun(GtkWidget *widget,
                        GdkDragContext *context,
                        gpointer data)
{
  if(!dt_app_shell_active()) return;
  _let_map_hear(widget, FALSE);
  if(_by_hand()) dt_app_album_order_begin();
}

static void _drag_ended(GtkWidget *widget,
                        GdkDragContext *context,
                        gpointer data)
{
  _let_map_hear(widget, TRUE);
  dt_app_album_order_end();
}

/* ---- the panel ---- */

static void _show_all(gpointer data)
{
  dt_app_show_all_photos();
}

static void _export_all(gpointer data)
{
  dt_app_sheet_open("exporter", NULL);
}

static void _all_menu(GtkWidget *widget,
                      const int x,
                      const int y,
                      gpointer data)
{
  dt_app_menu_t *menu = dt_app_menu_new("Toutes les photos");
  dt_app_menu_add(menu, "Exporter…", NULL, _export_all, NULL);
  dt_app_menu_popup(menu, widget, x, y);
}

static GtkWidget *_build(void)
{
  GtkWidget *pad = dt_app_pad_new();
  dt_gui_add_class(pad, "app-albums");
  _a.all = dt_app_button_new("Toutes les photos", _show_all, NULL);
  gtk_widget_set_name(_a.all, "app-all-photos");
  dt_gui_remove_class(_a.all, "app-outlined");
  dt_gui_add_class(_a.all, "app-album");
  _a.count = _count_new(0);

  // the count sits in the row, at its right end
  GtkWidget *name = gtk_bin_get_child(GTK_BIN(_a.all));
  g_object_ref(name);
  gtk_container_remove(GTK_CONTAINER(_a.all), name);
  gtk_widget_set_halign(name, GTK_ALIGN_START);
  gtk_container_add(GTK_CONTAINER(_a.all), dt_gui_hbox(dt_gui_expand(name), _a.count));
  g_object_unref(name);
  gtk_widget_show_all(_a.all);
  dt_app_connect_menu(_a.all, _all_menu, NULL);

  _a.rows = g_hash_table_new(g_direct_hash, g_direct_equal);
  _a.shown = g_string_new("?");
  _a.list = dt_gui_vbox();
  gtk_widget_show(_a.list);
  _a.add = dt_app_button_new("", _edit, GUINT_TO_POINTER(NEW));
  gtk_widget_set_name(_a.add, "app-album-new");
  dt_gui_remove_class(_a.add, "app-outlined");
  dt_gui_add_class(_a.add, "app-album");
  dt_gui_add_class(_a.add, "app-album-new");
  gtk_container_remove(GTK_CONTAINER(_a.add), gtk_bin_get_child(GTK_BIN(_a.add)));
  GtkWidget *words = gtk_label_new("Nouvel album");
  GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  dt_gui_box_add(content, dt_app_icon_new(DT_APP_ICON_PLUS, 19), words);
  gtk_container_add(GTK_CONTAINER(_a.add), content);
  gtk_widget_show_all(_a.add);
  gtk_widget_set_no_show_all(_a.add, TRUE);

  dt_gui_box_add(pad, _a.all, _a.list, _a.add);
  _refresh_later();
  return pad;
}

static void _photo_changed(const dt_imgid_t imgid)
{
  _refresh_later();
}

/* ---- for the tests ---- */

static void _probe(const char *argument,
                   GString *answer)
{
  g_string_append_printf(answer, "{\"shown\":%u,\"editing\":%s,\"albums\":[", dt_app_album_shown(),
                         _a.editing ? "true" : "false");
  GList *albums = dt_app_albums();
  for(const GList *l = albums; l; l = g_list_next(l))
  {
    const dt_app_album_t *album = l->data;
    g_string_append_printf(answer, "%s{\"id\":%u,\"tag\":", l == albums ? "" : ",", album->id);
    dt_app_probe_string(answer, album->tag);
    char *folder = dt_app_album_export_folder(album->id);
    g_string_append(answer, ",\"folder\":");
    dt_app_probe_string(answer, folder);
    g_free(folder);
    g_string_append(answer, ",\"photos\":[");
    GList *photos = dt_app_album_photos(album->id);
    for(const GList *p = photos; p; p = g_list_next(p))
      g_string_append_printf(answer, "%s%d", p == photos ? "" : ",", GPOINTER_TO_INT(p->data));
    g_list_free(photos);
    g_string_append(answer, "]}");
  }
  g_list_free_full(albums, dt_app_album_free);
  g_string_append(answer, "],\"grid\":[");
  GList *grid = dt_collection_get_all(darktable.collection, -1);
  for(const GList *l = grid; l; l = g_list_next(l))
    g_string_append_printf(answer, "%s%d", l == grid ? "" : ",", GPOINTER_TO_INT(l->data));
  g_list_free(grid);
  g_string_append(answer, "]}");
}

static gboolean _started(gpointer data)
{
  // the grid is one widget for the whole life of the window
  GtkWidget *table = dt_ui_thumbtable(darktable.gui->ui)->widget;
  g_signal_connect(table, "drag-begin", G_CALLBACK(_drag_begun), NULL);
  g_signal_connect_after(table, "drag-end", G_CALLBACK(_drag_ended), NULL);
  _refresh_later();
  return G_SOURCE_REMOVE;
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
    .photo_changed = _photo_changed,
  };
  dt_app_register_tool(&tool);
  dt_app_probe_connect("albums", _probe);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_COLLECTION_CHANGED, _collection_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_TAG_CHANGED, _tags_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_MIPMAP_UPDATED, _thumb_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_SELECTION_CHANGED, _tags_changed, NULL);
  g_idle_add(_started, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
