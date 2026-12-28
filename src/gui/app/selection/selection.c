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
#include "common/image_cache.h"
#include "common/selection.h"
#include "control/control.h"
#include "control/jobs.h"
#include "control/jobs/control_jobs.h"
#include "gui/app/app_commands.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/importer/importer_scan.h"
#include "gui/app/prereglages/prereglages.h"
#include "gui/app/selection/selection_find.h"
#include "gui/app/versions/versions_copy.h"

static struct
{
  GtkWidget *title, *export_button, *hdr, *preset, *paste;
  GtkWidget *lost, *lost_text;
  int asked;             // number of the last search for missing files
  dt_imgid_t missing;    // the one the card is about
  dt_imgid_t told;       // the last one a message was about: not twice
  guint pill;
} _s = { .missing = NO_IMGID, .told = NO_IMGID };

static void _export(gpointer data)
{
  dt_app_sheet_open("exporter", NULL);
}

/* ---- HDR ---- */

// why these photos cannot be merged, NULL if they can. darktable checks it
// too, and says it in its own words
static const char *_hdr_problem(const GList *photos)
{
  int width = 0, height = 0;
  dt_image_orientation_t orientation = ORIENTATION_NULL;
  for(const GList *l = photos; l; l = g_list_next(l))
  {
    const dt_image_t *image = dt_image_cache_get(GPOINTER_TO_INT(l->data), 'r');
    if(!image) return "Une des photos ne peut pas être lue.";
    const int flags = image->flags;
    const gboolean same = l == photos || (width == image->width && height == image->height
                                          && orientation == image->orientation);
    width = image->width;
    height = image->height;
    orientation = image->orientation;
    dt_image_cache_read_release(image);
    if(!(flags & DT_IMAGE_RAW) || (flags & (DT_IMAGE_HDR | DT_IMAGE_MONOCHROME)))
      return "La fusion HDR demande des photos RAW.";
    if(!same) return "La fusion HDR demande des photos de même taille et dans le même sens.";
  }
  return NULL;
}

static void _merge(gpointer data)
{
  GList *photos = dt_app_photos();
  const char *problem = _hdr_problem(photos);
  g_list_free(photos);
  if(problem) dt_app_toast(problem);
  // writes a new file beside the originals, under a name that is free
  else dt_control_merge_hdr();
}

/* ---- the file is not there ---- */

typedef struct _search_t
{
  int number;            // 0: the photo was opened, not only chosen
  GList *photos;
  dt_imgid_t imgid;
  char *path;            // missing file, or the one just chosen
  GList *moves;
  const char *why;
} _search_t;

static void _search_free(gpointer data)
{
  _search_t *search = data;
  g_list_free(search->photos);
  g_list_free_full(search->moves, dt_app_move_free);
  g_free(search->path);
  g_free(search);
}

static void _start_job(dt_job_execute_callback run,
                       const char *name,
                       _search_t *search)
{
  dt_job_t *job = dt_control_job_create(run, "%s", name);
  dt_control_job_set_params(job, search, _search_free);
  dt_control_add_job(DT_JOB_QUEUE_SYSTEM_BG, job);
}

static void _find(gpointer data);

static void _show_missing(const dt_imgid_t imgid,
                          const char *path)
{
  _s.missing = imgid;
  if(!_s.lost) return;
  if(path) gtk_label_set_text(GTK_LABEL(_s.lost_text), path);
  gtk_widget_set_visible(_s.lost, path != NULL);
}

static gboolean _looked(gpointer data)
{
  _search_t *search = data;
  if(!search->number)
  {
    // in the grid the panel says it, and stays
    if(!search->path || dt_app_view() == DT_APP_GRID || _s.told == search->imgid)
      return G_SOURCE_REMOVE;
    _s.told = search->imgid;
    char *name = g_path_get_basename(search->path);
    char *text = g_strconcat("Original introuvable : ", name, NULL);
    dt_app_message(text, TRUE, "Retrouver", _find, GINT_TO_POINTER(search->imgid));
    g_free(text);
    g_free(name);
  }
  else if(search->number == _s.asked)
    _show_missing(search->path ? search->imgid : NO_IMGID, search->path);
  return G_SOURCE_REMOVE;
}

static int32_t _look_run(dt_job_t *job)
{
  const _search_t *asked = dt_control_job_get_params(job);
  _search_t *found = g_new0(_search_t, 1);
  found->number = asked->number;
  for(const GList *l = asked->photos; l && !found->path && dt_control_running(); l = g_list_next(l))
  {
    if(asked->number && asked->number != g_atomic_int_get(&_s.asked)) break;
    found->imgid = GPOINTER_TO_INT(l->data);
    found->path = dt_app_missing_path(found->imgid);
  }
  g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, _looked, found, _search_free);
  return 0;
}

static void _look(GList *photos,
                  const gboolean opened)
{
  _search_t *search = g_new0(_search_t, 1);
  search->photos = photos;
  search->number = opened ? 0 : g_atomic_int_add(&_s.asked, 1) + 1;
  _start_job(_look_run, "app look for originals", search);
}

static gboolean _found(gpointer data)
{
  _search_t *search = data;
  dt_app_progress_end(_s.pill);
  _s.pill = 0;
  if(!search->moves)
  {
    dt_app_toast(search->why);
    return G_SOURCE_REMOVE;
  }
  // versions of one photo share its file
  GHashTable *files = g_hash_table_new(g_str_hash, g_str_equal);
  for(const GList *l = search->moves; l; l = g_list_next(l))
    g_hash_table_add(files, ((dt_app_move_t *)l->data)->to);
  const int n = g_hash_table_size(files);
  g_hash_table_destroy(files);
  dt_app_apply_moves(search->moves);
  _s.told = NO_IMGID;
  search->moves = NULL;
  char *text = n == 1 ? g_strdup("Original retrouvé, réglages conservés")
    : g_strdup_printf("%d originaux retrouvés, réglages conservés", n);
  dt_app_toast(text);
  g_free(text);
  dt_app_photo_changed();
  dt_app_refresh();
  return G_SOURCE_REMOVE;
}

static int32_t _find_run(dt_job_t *job)
{
  const _search_t *asked = dt_control_job_get_params(job);
  _search_t *found = g_new0(_search_t, 1);
  found->imgid = asked->imgid;
  found->moves = dt_app_find_moves(asked->imgid, asked->path, &found->why);
  if(!found->moves && !found->why) found->why = "Ce fichier n’a pas pu être lu.";
  g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, _found, found, _search_free);
  return 0;
}

static void _find_at(const dt_imgid_t imgid,
                     const char *path)
{
  if(_s.pill) return;
  _s.pill = dt_app_progress_start("Recherche des originaux…", NULL, NULL);
  dt_app_progress_set(_s.pill, -1.0);
  _search_t *search = g_new0(_search_t, 1);
  search->imgid = imgid;
  search->path = g_strdup(path);
  dt_app_import_look_at_disks();
  _start_job(_find_run, "app find originals", search);
}

static void _find(gpointer data)
{
  const dt_imgid_t imgid = GPOINTER_TO_INT(data);
  const dt_image_t *image = dt_image_cache_get(imgid, 'r');
  if(!image) return;
  char *title = g_strdup_printf("Où est maintenant %s ?", image->filename);
  dt_image_cache_read_release(image);
  GtkFileChooserNative *chooser = gtk_file_chooser_native_new
    (title, GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)), GTK_FILE_CHOOSER_ACTION_OPEN,
     "Choisir", "Annuler");
  g_free(title);
  if(dt_gui_native_dialog_run(GTK_NATIVE_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT)
  {
    char *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));
    if(path) _find_at(imgid, path);
    g_free(path);
  }
  g_object_unref(chooser);
}

static void _find_clicked(gpointer data)
{
  if(dt_is_valid_imgid(_s.missing)) _find(GINT_TO_POINTER(_s.missing));
}

static void _opened(gpointer instance,
                    const dt_imgid_t imgid,
                    gpointer data)
{
  if(dt_is_valid_imgid(imgid) && dt_app_shell_active())
    _look(g_list_prepend(NULL, GINT_TO_POINTER(imgid)), TRUE);
}

/* ---- the panel ---- */

static GtkWidget *_build(void)
{
  GtkWidget *pad = dt_app_pad_new();
  _s.title = dt_app_text_new("", DT_APP_TEXT_TITLE);
  gtk_widget_set_name(_s.title, "app-selection-title");
  _s.hdr = dt_app_button_new("Fusion HDR…", _merge, NULL);
  gtk_widget_set_name(_s.hdr, "app-selection-hdr");
  gtk_widget_set_tooltip_text(_s.hdr, "Crée une nouvelle photo à partir de plusieurs "
                                      "expositions RAW ; les originaux restent");
  _s.preset = dt_app_preset_button_new();
  gtk_widget_set_name(_s.preset, "app-selection-preset");
  _s.export_button = dt_app_primary_button_new("Exporter…", _export, NULL);
  gtk_widget_set_name(_s.export_button, "app-selection-export");

  _s.paste = dt_app_button_new("Coller les réglages", dt_app_paste_clicked, NULL);
  gtk_widget_set_name(_s.paste, "app-selection-coller");
  gtk_widget_set_tooltip_text(_s.paste, "Coller les réglages (Cmd Maj V)");
  dt_app_command_tooltip(_s.paste, "versions/coller");

  GtkWidget *find = dt_app_button_new("Retrouver…", _find_clicked, NULL);
  gtk_widget_set_name(find, "app-selection-find");
  _s.lost_text = dt_app_text_new("", DT_APP_TEXT_MUTED);
  gtk_widget_set_name(_s.lost_text, "app-selection-lost");
  gtk_label_set_line_wrap_mode(GTK_LABEL(_s.lost_text), PANGO_WRAP_WORD_CHAR);
  _s.lost = dt_app_card_new();
  dt_gui_box_add(_s.lost, dt_app_text_new("Original introuvable", DT_APP_TEXT_ATTENTION),
                 _s.lost_text,
                 dt_app_text_new("Le fichier a été déplacé, ou son disque n’est pas branché. "
                                 "Les réglages de la photo sont conservés.", DT_APP_TEXT_MUTED),
                 dt_app_row_new(find, NULL));
  gtk_widget_show_all(_s.lost);
  gtk_widget_set_no_show_all(_s.lost, TRUE);
  gtk_widget_hide(_s.lost);

  dt_gui_box_add(pad, _s.title,
                 dt_app_text_new("Cmd + clic pour en ajouter, Maj + clic pour une plage, "
                                 "Cmd A pour toutes.", DT_APP_TEXT_MUTED),
                 _s.lost, dt_app_row_new(_s.preset, _s.paste, NULL),
                 dt_app_row_new(_s.hdr, _s.export_button, NULL));
  return pad;
}

static void _photo_changed(const dt_imgid_t imgid)
{
  GList *photos = dt_app_photos();
  const int n = g_list_length(photos);
  gchar *text = n == 0 ? g_strdup("Aucune photo choisie")
    : n == 1 ? g_strdup("1 photo choisie") : g_strdup_printf("%d photos choisies", n);
  gtk_label_set_text(GTK_LABEL(_s.title), text);
  g_free(text);
  gtk_widget_set_sensitive(_s.export_button, n > 0);
  gtk_widget_set_sensitive(_s.hdr, n > 1);
  gtk_widget_set_sensitive(_s.preset, n > 0);
  gtk_widget_set_sensitive(_s.paste, n > 0 && dt_app_can_paste());
  _look(photos, FALSE);
}

static gboolean _choose_all(void)
{
  if(dt_app_view() != DT_APP_GRID) return FALSE;
  dt_selection_select_all(darktable.selection);
  return TRUE;
}

static void _describe(GString *json)
{
  g_string_append_printf(json, "\"can_export\":%s,\"can_merge\":%s,\"missing\":%d,\"searching\":%s",
                         _s.export_button && gtk_widget_is_sensitive(_s.export_button)
                         ? "true" : "false",
                         _s.hdr && gtk_widget_is_sensitive(_s.hdr) ? "true" : "false",
                         dt_is_valid_imgid(_s.missing) ? _s.missing : 0,
                         _s.pill ? "true" : "false");
}

void dt_app_selection_register(void)
{
  static const dt_app_key_t keys[] =
  {
    { "selection/toutes", "<Primary>a", "Choisir toutes les photos", "Grille", _choose_all,
      .everywhere = TRUE },
    { NULL }
  };
  static const dt_app_tool_t tool =
  {
    .id = "selection",
    .place = DT_APP_GRID_PANEL,
    .build = _build,
    .photo_changed = _photo_changed,
    .describe = _describe,
    .keys = keys,
  };
  dt_app_register_tool(&tool);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_VIEWMANAGER_THUMBTABLE_ACTIVATE, _opened, NULL);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
