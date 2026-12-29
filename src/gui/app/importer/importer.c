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

#include "common/styles.h"
#include "control/conf.h"
#include "control/control.h"
#include "control/jobs.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/importer/importer_copy.h"
#include "gui/app/importer/importer_grid.h"
#include "gui/app/importer/importer_job.h"
#include "gui/app/importer/importer_names.h"
#include "gui/app/importer/importer_scan.h"
#include "gui/app/importer/importer_tether.h"
#include "gui/app/prereglages/prereglages.h"

#include <glib/gstdio.h>

#define SECOND_DISK "app/import_second_disk"
#define LOOK_SECONDS 2

/* the sheet: where the photos come from and which ones, at the left; what is
   done with them, at the right; how far it is, under both */

static struct
{
  GtkWidget *source_place, *count, *all, *stack, *empty_text; // left
  GtkWidget *form, *files_place, *stay_text, *folder, *album, *preset_place; // right
  GtkWidget *second, *second_text, *second_change, *problem;
  GtkWidget *status, *bar, *state, *detail; // under them
  GtkWidget *cancel, *go;

  char *source;        // the folder shown, NULL: none
  char *album_given;   // the name of the album that the sheet proposes
  char *camera;        // or the model of the camera plugged in
  GPtrArray *sources;  // what each line of the list is: "/folder", "camera:model", ""
  gboolean scanning;
  int scan_number;     // the last one asked for
  GList *cards;        // dt_app_card_t
  GList *cameras;      // char *
  gboolean looking;    // for cards
  guint timer;

  gboolean copy;
  gboolean copy_chosen; // by the person, for this source
  char *second_disk;
  gboolean with_second;
  char **presets;      // names of the styles and of our presets, in the order of the list
  int preset;          // 0: none
  guint pill;          // message at the bottom, once the sheet is closed
  guint capture_pill;
  guint said;          // the last message there, that is about the last import
  gboolean may_go;     // it says that the card may go
  GList *warnings;     // _warning_t, those that the user did not close
  char *name, *begun;  // of the card of the last import, or its folder; "14:32"
  char *disks;         // what was plugged in when the import ended, NULL: not known yet
  gboolean old;        // that changed since
} _s;

static void _update(void);
static void _keep_looking(void);
static void _set_source(const char *path);

/* ---- small things ---- */

static const char *_pictures(void)
{
  static char *path = NULL;
  if(!path)
  {
    const char *known = g_get_user_special_dir(G_USER_DIRECTORY_PICTURES);
    path = known ? g_strdup(known) : g_build_filename(g_get_home_dir(), "Pictures", NULL);
  }
  return path;
}

static void _set_label(GtkWidget *button,
                       const char *text)
{
  gtk_label_set_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(button))), text);
}

static void _set_text(GtkWidget *label,
                      const char *text)
{
  gtk_label_set_text(GTK_LABEL(label), text ? text : "");
  gtk_widget_set_visible(label, text && text[0]);
}

// the lists have fixed lines: another one takes the place
static void _put_list(GtkWidget *place,
                      GtkWidget *list,
                      const char *name)
{
  GtkWidget *old = gtk_bin_get_child(GTK_BIN(place));
  if(old) gtk_widget_destroy(old);
  gtk_widget_set_name(list, name);
  gtk_widget_set_hexpand(list, TRUE);
  gtk_container_add(GTK_CONTAINER(place), list);
}

static char *_choose_folder(const char *title,
                            const char *from)
{
  GtkFileChooserNative *chooser = gtk_file_chooser_native_new
    (title, GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)),
     GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "Choisir", "Annuler");
  gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(chooser), from);
  char *path = NULL;
  if(dt_gui_native_dialog_run(GTK_NATIVE_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT)
    path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));
  g_object_unref(chooser);
  return path;
}

/* ---- the photos of the source ---- */

typedef struct _scan_job_t
{
  int number;
  char *folder;
  dt_app_scan_t *scan;
} _scan_job_t;

static void _scan_job_free(gpointer data)
{
  _scan_job_t *job = data;
  dt_app_scan_free(job->scan);
  g_free(job->folder);
  g_free(job);
}

static gboolean _scan_stop(gpointer data)
{
  return !dt_control_running() || g_atomic_int_get(&_s.scan_number) != GPOINTER_TO_INT(data);
}

static gboolean _scanned(gpointer data)
{
  _scan_job_t *job = data;
  if(job->number != _s.scan_number) return G_SOURCE_REMOVE;
  _s.scanning = FALSE;
  // what is on a card or on a disk nobody knows is copied, a folder stays where it is
  if(job->scan->cards->len || job->scan->unknown) _s.copy = TRUE;
  else if(!_s.copy_chosen) _s.copy = FALSE;
  dt_app_import_grid_set(job->scan);
  job->scan = NULL;
  _update();
  return G_SOURCE_REMOVE;
}

static int32_t _scan_run(dt_job_t *control)
{
  _scan_job_t *job = dt_control_job_get_params(control);
  _scan_job_t *answer = g_new0(_scan_job_t, 1);
  answer->number = job->number;
  answer->scan = dt_app_import_scan(job->folder, _scan_stop, GINT_TO_POINTER(job->number));
  g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, _scanned, answer, _scan_job_free);
  return 0;
}

static void _scan_source(void)
{
  dt_app_import_look_at_disks();
  dt_app_import_grid_set(NULL);
  const int number = g_atomic_int_add(&_s.scan_number, 1) + 1;
  _s.scanning = _s.source != NULL;
  if(_s.source)
  {
    _scan_job_t *job = g_new0(_scan_job_t, 1);
    job->number = number;
    job->folder = g_strdup(_s.source);
    dt_job_t *control = dt_control_job_create(&_scan_run, "app import scan");
    dt_control_job_set_params(control, job, _scan_job_free);
    dt_control_add_job(DT_JOB_QUEUE_SYSTEM_BG, control);
  }
  _update();
}

/* ---- the list of sources ---- */

static gboolean _is_card(const char *path)
{
  for(const GList *l = _s.cards; l; l = g_list_next(l))
    if(!g_strcmp0(((dt_app_card_t *)l->data)->path, path)) return TRUE;
  return FALSE;
}

static void _source_chosen(const int index,
                           gpointer data);

static void _add_source(GPtrArray *labels,
                        char *label,
                        char *source)
{
  g_ptr_array_add(labels, label);
  g_ptr_array_add(_s.sources, source);
}

static void _fill_sources(void)
{
  if(_s.sources) g_ptr_array_free(_s.sources, TRUE);
  _s.sources = g_ptr_array_new_with_free_func(g_free);
  GPtrArray *labels = g_ptr_array_new_with_free_func(g_free);
  int active = -1;
  for(const GList *l = _s.cards; l; l = g_list_next(l))
  {
    const dt_app_card_t *card = l->data;
    if(!g_strcmp0(card->path, _s.source)) active = labels->len;
    _add_source(labels, g_strconcat("Carte ", card->name, NULL), g_strdup(card->path));
  }
  for(const GList *l = _s.cameras; l; l = g_list_next(l))
  {
    if(!g_strcmp0(l->data, _s.camera)) active = labels->len;
    _add_source(labels, g_strconcat("Capture connectée : ", l->data, NULL),
                g_strconcat("camera:", l->data, NULL));
  }
  if(active < 0)
  {
    active = labels->len;
    _add_source(labels, _s.source ? g_path_get_basename(_s.source) : g_strdup("Choisir une source"),
                g_strdup(_s.source ? _s.source : ""));
  }
  _add_source(labels, g_strdup("Dossier…"), g_strdup("?"));
  _put_list(_s.source_place,
            dt_app_list_new((const char *const *)labels->pdata, labels->len, active,
                            _source_chosen, NULL),
            "app-import-source");
  gtk_widget_set_tooltip_text(_s.source_place, _s.source);
  g_ptr_array_free(labels, TRUE);
}

static void _ask_folder(gpointer data)
{
  char *path = _choose_folder("Choisir un dossier", _s.source ? _s.source : _pictures());
  if(path) _set_source(path);
  else _fill_sources();
  g_free(path);
}

// out of the handler of a list that is about to be replaced
static gboolean _source_later(gpointer data)
{
  char *source = data;
  if(!strcmp(source, "?"))
    _ask_folder(NULL);
  else if(source[0])
    _set_source(source);
  return G_SOURCE_REMOVE;
}

static void _source_chosen(const int index,
                           gpointer data)
{
  g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, _source_later,
                  g_strdup(g_ptr_array_index(_s.sources, index)), g_free);
}

// that of the folder, or the day for a card, whose folders say nothing. What
// was typed stays
static void _name_album(void)
{
  const char *now = gtk_entry_get_text(GTK_ENTRY(_s.album));
  if(_s.album_given && strcmp(now, _s.album_given)) return;
  g_free(_s.album_given);
  if(_s.source && !_is_card(_s.source))
    _s.album_given = g_filename_display_basename(_s.source);
  else
  {
    GDateTime *today = g_date_time_new_now_local();
    _s.album_given = dt_app_import_album_of_day(g_date_time_get_month(today),
                                                g_date_time_get_day_of_month(today));
    g_date_time_unref(today);
  }
  gtk_entry_set_text(GTK_ENTRY(_s.album), _s.album_given);
}

// "/a/folder", "camera:model" or NULL
static void _set_source(const char *path)
{
  const gboolean camera = path && g_str_has_prefix(path, "camera:");
  char *source = camera ? NULL : g_strdup(path);
  char *model = camera ? g_strdup(path + 7) : NULL;
  g_free(_s.source);
  g_free(_s.camera);
  _s.source = source;
  _s.camera = model;
  _s.copy = TRUE;
  _s.copy_chosen = FALSE;
  _name_album();
  _fill_sources();
  _scan_source();
}

typedef struct _looked_t
{
  GList *cards;
  char *disks; // one text for all that is there
} _looked_t;

// a card came or went since the last import ended
static void _note_disks(char *disks)
{
  const dt_app_import_phase_t phase = dt_app_import_state().phase;
  if(phase == DT_APP_IMPORT_FINISHED && _s.disks && strcmp(_s.disks, disks))
  {
    _s.old = TRUE;
    // a warning stays: it is as true as before
    if(_s.may_go) dt_app_message_end(_s.said);
    _update();
  }
  g_free(_s.disks);
  _s.disks = phase == DT_APP_IMPORT_FINISHED ? disks : NULL;
  if(!_s.disks) g_free(disks);
}

static gboolean _cards_found(gpointer data)
{
  _looked_t *looked = data;
  GList *cards = looked->cards;
  _s.looking = FALSE;
  _note_disks(looked->disks);
  g_free(looked);
  gboolean same = g_list_length(cards) == g_list_length(_s.cards);
  for(const GList *l = cards; l && same; l = g_list_next(l))
    same = _is_card(((dt_app_card_t *)l->data)->path);
  if(same)
  {
    g_list_free_full(cards, dt_app_card_free);
    return G_SOURCE_REMOVE;
  }
  const gboolean lost = _s.source && _is_card(_s.source);
  g_list_free_full(_s.cards, dt_app_card_free);
  _s.cards = cards;
  // while an import runs, or can be resumed, its photos stay on screen
  if(dt_app_import_state().phase != DT_APP_IMPORT_NONE)
    _fill_sources();
  else if(!_s.source && !_s.camera && cards)
    _set_source(((dt_app_card_t *)cards->data)->path);
  else if(lost && !_is_card(_s.source))
    _set_source(NULL);
  else
    _fill_sources();
  return G_SOURCE_REMOVE;
}

static int32_t _look_run(dt_job_t *job)
{
  _looked_t *looked = g_new0(_looked_t, 1);
  looked->cards = dt_app_import_cards();
  looked->disks = dt_app_import_card_names();
  g_idle_add(_cards_found, looked);
  return 0;
}

static void _look_for_cameras(void)
{
  if(dt_app_tether_running()) return;
  GList *cameras = dt_app_tether_cameras();
  gboolean same = g_list_length(cameras) == g_list_length(_s.cameras);
  for(const GList *l = cameras; l && same; l = g_list_next(l))
    same = g_list_find_custom(_s.cameras, l->data, (GCompareFunc)g_strcmp0) != NULL;
  if(same)
  {
    g_list_free_full(cameras, g_free);
    return;
  }
  g_list_free_full(_s.cameras, g_free);
  _s.cameras = cameras;
  if(_s.camera && !g_list_find_custom(cameras, _s.camera, (GCompareFunc)g_strcmp0))
    _set_source(NULL);
  else
    _fill_sources();
}

static void _look_for_cards(void)
{
  if(_s.looking) return;
  _s.looking = TRUE;
  dt_control_add_job(DT_JOB_QUEUE_SYSTEM_BG, dt_control_job_create(&_look_run, "app import cards"));
}

static gboolean _look(gpointer data)
{
  const gboolean open = !g_strcmp0(dt_app_sheet_current(), "importer");
  if(!open && !(_s.may_go && dt_app_message_is_open(_s.said)))
  {
    _s.timer = 0;
    return G_SOURCE_REMOVE;
  }
  if(open) _look_for_cameras();
  _look_for_cards();
  return G_SOURCE_CONTINUE;
}

// while the sheet is open, or a message says something of a card
static void _keep_looking(void)
{
  _look_for_cards();
  if(!_s.timer) _s.timer = g_timeout_add_seconds(LOOK_SECONDS, _look, NULL);
}

/* ---- what to do with them ---- */

static void _copy_chosen(const int index,
                         gpointer data)
{
  _s.copy = index == 0;
  _s.copy_chosen = TRUE;
  _update();
}

static void _preset_chosen(const int index,
                           gpointer data)
{
  _s.preset = index;
}

static void _fill_presets(void)
{
  char *was = _s.presets && _s.preset ? g_strdup(_s.presets[_s.preset - 1]) : NULL;
  GPtrArray *labels = g_ptr_array_new_with_free_func(g_free);
  GPtrArray *names = g_ptr_array_new();
  g_ptr_array_add(labels, g_strdup("Aucun"));
  _s.preset = 0;
  GList *styles = dt_styles_get_list("");
  for(const GList *l = styles; l; l = g_list_next(l))
  {
    const dt_style_t *style = l->data;
    char *label = dt_app_import_preset_text(style->name);
    if(!label) continue;
    if(!g_strcmp0(was, style->name)) _s.preset = labels->len;
    g_ptr_array_add(labels, label);
    g_ptr_array_add(names, g_strdup(style->name));
  }
  g_list_free_full(styles, dt_style_free);
  char **own = dt_app_preset_names();
  for(char **name = own; *name; name++)
  {
    char *key = g_strconcat(DT_APP_PRESET_OWN, *name, NULL);
    if(!g_strcmp0(was, key)) _s.preset = labels->len;
    g_ptr_array_add(labels, g_strdup(*name));
    g_ptr_array_add(names, key);
  }
  g_strfreev(own);
  g_ptr_array_add(names, NULL);
  g_strfreev(_s.presets);
  _s.presets = (char **)g_ptr_array_free(names, FALSE);
  _put_list(_s.preset_place,
            dt_app_list_new((const char *const *)labels->pdata, labels->len, _s.preset,
                            _preset_chosen, NULL),
            "app-import-preset");
  g_ptr_array_free(labels, TRUE);
  g_free(was);
}

static void _set_second_disk(const char *path)
{
  char *disk = path && path[0] ? g_strdup(path) : NULL;
  g_free(_s.second_disk);
  _s.second_disk = disk;
}

static void _change_second(gpointer data)
{
  char *path = _choose_folder("Où garder la deuxième copie ?",
                              _s.second_disk ? _s.second_disk : g_get_home_dir());
  if(path)
  {
    _set_second_disk(path);
    dt_conf_set_string(SECOND_DISK, path);
  }
  _s.with_second = _s.second_disk && (_s.with_second || path);
  g_free(path);
  _update();
}

static gboolean _change_second_later(gpointer data)
{
  _change_second(NULL);
  return G_SOURCE_REMOVE;
}

static void _second_toggled(const int checked,
                            gpointer data)
{
  _s.with_second = checked;
  if(checked && !_s.second_disk)
    g_idle_add(_change_second_later, NULL);
  else
    _update();
}

static void _folder_browse(gpointer data)
{
  char *path = _choose_folder("Ranger les photos dans", _pictures());
  if(!path) return;
  char *text = dt_app_import_folder_text(path, _pictures());
  gtk_entry_set_text(GTK_ENTRY(_s.folder), text);
  g_free(text);
  g_free(path);
}

static void _edited(GtkEditable *entry,
                    gpointer data)
{
  _update();
}

// where the second copies of this import go: the same folder, on the other disk
static char *_second_folder(const char *folder)
{
  const char *pictures = _pictures();
  const size_t n = strlen(pictures);
  if(!strncmp(folder, pictures, n) && folder[n] == '/')
    return g_build_filename(_s.second_disk, folder + n + 1, NULL);
  char *name = g_path_get_basename(folder);
  char *path = g_build_filename(_s.second_disk, name, NULL);
  g_free(name);
  return path;
}

static gboolean _same_disk(const char *a,
                           const char *b)
{
  GStatBuf sa, sb;
  char *at = g_strdup(a);
  while(g_stat(at, &sa) && strcmp(at, "/"))
  {
    char *parent = g_path_get_dirname(at);
    g_free(at);
    at = parent;
  }
  g_free(at);
  return !g_stat(b, &sb) && sa.st_dev == sb.st_dev;
}

// is it on one of these disks that are being read?
static gboolean _is_with(const GPtrArray *disks,
                         const char *folder)
{
  for(guint i = 0; i < disks->len; i++)
    if(dt_app_import_same_disk(folder, g_ptr_array_index(disks, i))) return TRUE;
  return FALSE;
}

static gboolean _is_on_source_card(const char *folder)
{
  const dt_app_scan_t *scan = dt_app_import_grid_scan();
  return scan && _is_with(scan->cards, folder);
}

// why it cannot start as it is asked, NULL if it can
static const char *_problem(const char *folder,
                            const char *second)
{
  const dt_app_scan_t *scan = dt_app_import_grid_scan();
  if(!_s.copy || !(scan || _s.camera)) return NULL;
  if(!folder) return "Ce dossier n’est pas un nom possible.";
  if(dt_app_import_disk(folder) == DT_APP_DISK_CARD || _is_on_source_card(folder))
    return "Ce dossier est sur une carte, une clé USB ou un disque en lecture seule : "
           "rien n’y est jamais écrit.";
  if(!second) return NULL;
  if(!g_file_test(_s.second_disk, G_FILE_TEST_IS_DIR))
    return "Le disque de la deuxième copie n’est pas branché.";
  if(!dt_app_import_takes_backup(second) || _is_on_source_card(second))
    return "La deuxième copie ne peut pas être sur la source, sur la carte d’un appareil photo "
           "ni sur un disque en lecture seule.";
  if(dt_app_copy_is_inside(second, folder) || dt_app_copy_is_inside(folder, second))
    return "La deuxième copie irait au même endroit que la première.";
  return NULL;
}

/* ---- the messages below, about the last imports ---- */

// photos that are only on a card, or may be. It is said until each of them is
// safe, or the user closes the message; until then the sheet tells which
typedef struct _warning_t
{
  guint number;
  guint message;
  gboolean reading; // its button was clicked: until the sheet is closed
  gboolean again;   // the last import, finished, says the same
  gboolean card;
  char *name;       // of the card, or the folder
  char **missing;   // dt_app_import_key() of what is not safe yet
  char *text, *detail;
} _warning_t;

static char *_message_text(const gboolean card,
                           const char *name,
                           const char *text)
{
  return card ? g_strconcat(name, " : ", text, NULL) : g_strdup(text);
}

static void _warning_free(gpointer data)
{
  _warning_t *warning = data;
  g_free(warning->name);
  g_strfreev(warning->missing);
  g_free(warning->text);
  g_free(warning->detail);
  g_free(warning);
}

static void _drop_warning(GList *link)
{
  _warning_t *warning = link->data;
  dt_app_message_end(warning->message);
  _s.warnings = g_list_delete_link(_s.warnings, link);
  _warning_free(warning);
}

// without those that the user closed
static void _sort_warnings(void)
{
  GList *next;
  for(GList *l = _s.warnings; l; l = next)
  {
    next = g_list_next(l);
    const _warning_t *warning = l->data;
    if(!warning->reading && !dt_app_message_is_open(warning->message)) _drop_warning(l);
  }
}

// an import ended, or was stopped: what is safe now is not missing any more
static void _settle_warnings(void)
{
  const dt_app_import_phase_t phase = dt_app_import_state().phase;
  if(phase == DT_APP_IMPORT_NONE || phase == DT_APP_IMPORT_RUNNING) return;
  char **missing = phase == DT_APP_IMPORT_FINISHED ? dt_app_import_missing() : g_new0(char *, 1);
  _sort_warnings();
  GList *next;
  for(GList *l = _s.warnings; l; l = next)
  {
    next = g_list_next(l);
    _warning_t *warning = l->data;
    int left = 0;
    warning->again = TRUE;
    for(int i = 0; warning->missing[i]; i++)
    {
      char *key = warning->missing[i];
      if(dt_app_import_is_safe(key))
      {
        g_free(key);
        continue;
      }
      warning->missing[left++] = key;
      // one without a date may be of another card
      warning->again &= key[0] != '?' && g_strv_contains((const char *const *)missing, key);
    }
    warning->missing[left] = NULL;
    if(!left) _drop_warning(l);
  }
  g_strfreev(missing);
}

// all are named in the list of the sheet
static void _add_part(GString *text,
                      const char *part,
                      const char *card)
{
  char **lines = g_strsplit(part, "\n", -1);
  for(int i = 0; lines[i]; i++)
  {
    if(!lines[i][0]) continue;
    if(text->len) g_string_append_c(text, '\n');
    if(card) g_string_append_printf(text, "%s / ", card);
    g_string_append(text, lines[i]);
  }
  g_strfreev(lines);
}

// the warnings that the state, if there is one, does not say already
static void _add_warnings(const gboolean finished,
                          char **text,
                          char **detail)
{
  _sort_warnings();
  int others = 0;
  for(const GList *l = _s.warnings; l; l = g_list_next(l))
    others += !finished || !((_warning_t *)l->data)->again;
  if(!others) return;
  GString *all = g_string_new(NULL), *list = g_string_new(NULL);
  if(finished)
  {
    char *said = _message_text(TRUE, _s.name, *text);
    _add_part(all, said, NULL);
    _add_part(list, *detail, _s.name);
    g_free(said);
  }
  for(const GList *l = _s.warnings; l; l = g_list_next(l))
  {
    const _warning_t *warning = l->data;
    if(finished && warning->again) continue;
    char *said = _message_text(warning->card || finished || others > 1, warning->name, warning->text);
    _add_part(all, said, NULL);
    _add_part(list, warning->detail, finished || others > 1 ? warning->name : NULL);
    g_free(said);
  }
  g_free(*text);
  g_free(*detail);
  *text = g_string_free(all, FALSE);
  *detail = g_string_free(list, FALSE);
}

// cameras give all their cards the same name: tell this one from those that
// are spoken of already
static void _name_apart(void)
{
  for(const GList *l = _s.warnings; l; l = g_list_next(l))
    if(!strcmp(((_warning_t *)l->data)->name, _s.name))
    {
      char *name = g_strdup_printf("%s (import de %s)", _s.name, _s.begun);
      g_free(_s.name);
      _s.name = name;
      return;
    }
}

// an import begins: what was said of the last one is over
static void _begin(void)
{
  dt_app_message_end(_s.said);
  _s.said = 0;
  g_clear_pointer(&_s.disks, g_free);
  _s.old = FALSE;
}

/* ---- the import ---- */

static void _changed(void);

static char *_field(GtkWidget *entry,
                    char *(*read)(const char *text))
{
  return read(gtk_entry_get_text(GTK_ENTRY(entry)));
}

static char *_folder_path(const char *text)
{
  return dt_app_import_folder_path(text, _pictures());
}

// what the right column asks for
static dt_app_import_order_t *_order_new(void)
{
  dt_app_import_order_t *order = g_new0(dt_app_import_order_t, 1);
  order->copy = _s.copy;
  if(_s.copy)
  {
    order->folder = _field(_s.folder, _folder_path);
    if(_s.with_second && _s.second_disk)
    {
      order->second_disk = g_strdup(_s.second_disk);
      order->second_folder = _second_folder(order->folder);
    }
  }
  order->album = _field(_s.album, dt_app_import_album_name);
  if(_s.preset) order->style = g_strdup(_s.presets[_s.preset - 1]);
  return order;
}

static void _start(void)
{
  _begin();
  const dt_app_scan_t *scan = dt_app_import_grid_scan();
  dt_app_import_order_t *order = _order_new();
  order->top = dt_app_import_top(_s.source);
  char *place = g_strdup(scan->cards->len ? order->top : _s.source);
  GDateTime *now = g_date_time_new_now_local();
  g_free(_s.name);
  g_free(_s.begun);
  _s.name = g_path_get_basename(place);
  _s.begun = g_date_time_format(now, "%H:%M");
  g_date_time_unref(now);
  g_free(place);
  order->paths = dt_app_import_grid_paths();
  order->source = g_strdup(_s.source);
  // copies that are on the disk itself do not let it go
  order->card = _s.copy && scan->disks->len && !_is_with(scan->disks, order->folder);
  const char *top = order->card ? order->top : NULL;
  if(top && !dt_app_import_is_in(top, _s.source))
  {
    // all of a card is looked at before it may go; a big disk is not, and
    // nothing is said of it
    if(scan->cards->len) order->whole = g_strdup(top);
    else order->card = FALSE;
  }
  order->left_behind = order->others = scan->others;
  order->seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
  for(int i = scan->photos->len - 1; i >= 0; i--)
  {
    const dt_app_found_t *found = g_ptr_array_index(scan->photos, i);
    g_hash_table_insert(order->seen, g_strdup(found->path),
                        dt_app_import_key(found->path, found->size, found->mtime));
    if(dt_app_import_grid_is_chosen(i)) continue;
    if(!found->known && !found->doubt) order->left_behind++;
    else if(order->card)
    {
      dt_app_import_known_t *known = g_new0(dt_app_import_known_t, 1);
      known->path = g_strdup(found->path);
      known->originals = g_strdupv(found->originals);
      order->known = g_list_prepend(order->known, known);
    }
  }
  order->unread = g_new0(char *, scan->unread->len + 1);
  for(guint i = 0; i < scan->unread->len; i++)
    order->unread[i] = g_strdup(g_ptr_array_index(scan->unread, i));
  dt_app_import_start(order, _changed);
}

static void _capture_stop(gpointer data)
{
  dt_app_tether_stop();
}

static char *_capture_text(void)
{
  const int n = dt_app_tether_received(), single = dt_app_tether_single();
  char *second = !single ? NULL
    : g_strdup_printf(", dont %d sans deuxième copie", single);
  char *text = g_strdup_printf("%d photo%s reçue%s%s", n, n > 1 ? "s" : "", n > 1 ? "s" : "",
                               second ? second : "");
  g_free(second);
  return text;
}

static void _capture_changed(void)
{
  if(_s.capture_pill) dt_app_progress_end(_s.capture_pill);
  _s.capture_pill = 0;
  char *received = _capture_text();
  if(dt_app_tether_running())
  {
    char *text = g_strconcat("Capture connectée : ", received, NULL);
    _s.capture_pill = dt_app_progress_start(text, _capture_stop, NULL);
    g_free(text);
  }
  else
  {
    char *text = g_strconcat("Capture terminée : ", received, NULL);
    dt_app_message(text, dt_app_tether_single() > 0, NULL, NULL, NULL);
    g_free(text);
  }
  g_free(received);
}

static void _capture(void)
{
  _begin();
  if(dt_app_tether_start(_s.camera, _order_new(), _capture_changed))
  {
    dt_app_sheet_close();
    _capture_changed();
  }
  else
    dt_app_error("L’appareil n’a pas répondu", _s.camera, NULL, NULL);
}

static void _go(gpointer data)
{
  switch(dt_app_import_state().phase)
  {
    case DT_APP_IMPORT_NONE:
      if(dt_app_tether_running()) dt_app_tether_stop();
      else if(_s.camera) _capture();
      else _start();
      break;
    case DT_APP_IMPORT_RUNNING:
      break;
    case DT_APP_IMPORT_FINISHED:
      dt_app_import_show();
      dt_app_sheet_close();
      break;
    default:
      _begin();
      dt_app_import_resume();
      break;
  }
}

static void _cancel(gpointer data)
{
  const dt_app_import_state_t state = dt_app_import_state();
  if(state.phase == DT_APP_IMPORT_RUNNING)
    dt_app_import_stop();
  else if(state.phase == DT_APP_IMPORT_FINISHED && state.failed)
  {
    _begin();
    dt_app_import_resume();
  }
  else if(state.phase == DT_APP_IMPORT_FINISHED && (state.unsure || state.elsewhere))
  {
    // they are not greyed any more, and ticked
    char *whole = state.wide ? g_strdup(dt_app_import_order()->whole) : NULL;
    dt_app_import_forget();
    if(whole) _set_source(whole);
    else _scan_source();
    g_free(whole);
  }
  else if(state.phase == DT_APP_IMPORT_NONE || state.phase == DT_APP_IMPORT_FINISHED)
    dt_app_sheet_close();
  else
  {
    dt_app_import_forget();
    _scan_source();
  }
}

static char *_doubt_text(const dt_app_import_state_t *state,
                         const dt_app_import_order_t *order)
{
  GString *text = g_string_new(order->copy && order->paths ? "Terminé, fichiers copiés vérifiés." : "Terminé.");
  const gboolean many = state->unsure > 1, more = state->unread > 1;
  if(state->unsure)
    g_string_append_printf(text, " Mais %d photo%s « Déjà importée%s » n’%s pas de copie sûre "
                           "dans la bibliothèque.", state->unsure, many ? "s" : "",
                           many ? "s" : "", many ? "ont" : "a");
  if(state->unread)
    g_string_append_printf(text, " %d élément%s n’%s pas pu être lu%s.", state->unread,
                           more ? "s" : "", more ? "ont" : "a", more ? "s" : "");
  if(state->elsewhere)
    g_string_append_printf(text, " %d autre%s photo%s de la carte %s pas dans la bibliothèque.",
                           state->elsewhere, state->elsewhere > 1 ? "s" : "",
                           state->elsewhere > 1 ? "s" : "",
                           state->elsewhere > 1 ? "ne sont" : "n’est");
  if(order->card) g_string_append(text, " Garde la carte, ne l’efface pas.");
  return g_string_free(text, FALSE);
}

// what happened, in one or two sentences. To free.
static char *_state_text(const dt_app_import_state_t *state)
{
  const dt_app_import_order_t *order = dt_app_import_order();
  const gboolean one = state->failed == 1;
  switch(state->phase)
  {
    case DT_APP_IMPORT_NONE:
      return NULL;
    case DT_APP_IMPORT_RUNNING:
      return g_strdup(state->comparing || !order->paths ? "Vérification des photos déjà importées…"
                      : order->copy ? "Copie et vérification…" : "Ajout à la bibliothèque…");
    case DT_APP_IMPORT_STOPPED:
      if(!order->paths) return g_strdup("Vérification arrêtée. Rien n’a été effacé.");
      return g_strdup_printf("Arrêté : %d photo%s sur %d. Rien n’a été effacé.", state->done,
                             state->done > 1 ? "s" : "", state->total);
    case DT_APP_IMPORT_FULL:
    {
      char *size = dt_app_copy_size_text(state->missing);
      char *text = g_strdup_printf("Il manque %s%s. Rien n’a été effacé%s.", size,
                                   state->second ? " sur le disque de la deuxième copie" : "",
                                   order->card ? " de la carte" : "");
      g_free(size);
      return text;
    }
    case DT_APP_IMPORT_SOURCE_GONE:
      return g_strdup(order->card ? "La carte n’est plus là. Remets-la pour reprendre."
                                  : "Le dossier n’est plus là.");
    case DT_APP_IMPORT_NOT_WRITTEN:
      return g_strdup(state->second ? "Impossible d’écrire la deuxième copie."
                                    : "Impossible d’écrire dans ce dossier.");
    case DT_APP_IMPORT_FINISHED:
      break;
  }
  if(state->failed)
    return g_strdup_printf("%d photo%s n’%s pas été importée%s.%s", state->failed, one ? "" : "s",
                           one ? "a" : "ont", one ? "" : "s",
                           order->card ? " N’efface pas la carte." : "");
  if(state->unsure || state->unread || state->elsewhere) return _doubt_text(state, order);
  GString *text = g_string_new(order->copy ? "Terminé, fichiers vérifiés." : "Terminé.");
  // which card, now that another one came or went?
  if(order->copy && order->card && !_s.old)
  {
    const int left = order->left_behind + state->others;
    g_string_append(text, " Tu peux éjecter la carte.");
    if(left)
      g_string_append_printf(text, " %d autre%s fichier%s n’%s que sur elle : ne l’efface pas encore.",
                             left, left > 1 ? "s" : "",
                             left > 1 ? "s" : "",
                             left > 1 ? "sont" : "est");
  }
  if(state->plain)
    g_string_append_printf(text, "\n%d photo%s arrivée%s sans le préréglage : fichier%s illisible%s.",
                           state->plain, state->plain > 1 ? "s sont" : " est",
                           state->plain > 1 ? "s" : "", state->plain > 1 ? "s" : "",
                           state->plain > 1 ? "s" : "");
  return g_string_free(text, FALSE);
}

static gboolean _is_trouble(const dt_app_import_state_t *state)
{
  return state->phase > DT_APP_IMPORT_STOPPED
         || (state->phase == DT_APP_IMPORT_FINISHED
             && (state->failed || state->unsure || state->unread || state->elsewhere));
}

static void _show_photos(gpointer data)
{
  dt_app_import_show();
  dt_app_import_forget();
}

static void _open_sheet(gpointer data)
{
  dt_app_sheet_open("importer", NULL);
}

// data: the number of the warning
static void _read_warning(gpointer data)
{
  for(const GList *l = _s.warnings; l; l = g_list_next(l))
  {
    _warning_t *warning = l->data;
    if(warning->number == GPOINTER_TO_UINT(data)) warning->reading = TRUE;
  }
  _open_sheet(NULL);
}

static void _show_warning(_warning_t *warning)
{
  char *text = _message_text(warning->card, warning->name, warning->text);
  warning->message = dt_app_message(text, TRUE, "Ouvrir", _read_warning,
                                    GUINT_TO_POINTER(warning->number));
  g_free(text);
}

// the import is finished, and not all is safe
static void _warn(const dt_app_import_state_t *state)
{
  static guint number = 0;
  GList *next;
  for(GList *l = _s.warnings; l; l = next)
  {
    // the new one is about the same photos
    next = g_list_next(l);
    if(((_warning_t *)l->data)->again) _drop_warning(l);
  }
  _name_apart();
  _warning_t *warning = g_new0(_warning_t, 1);
  warning->number = ++number;
  warning->again = TRUE;
  warning->card = dt_app_import_order()->card;
  warning->name = g_strdup(_s.name);
  warning->missing = dt_app_import_missing();
  warning->text = _state_text(state);
  warning->detail = dt_app_import_detail();
  _s.warnings = g_list_append(_s.warnings, warning);
  _show_warning(warning);
}

static void _stop(gpointer data)
{
  dt_app_import_stop();
}

// the sheet is closed: the bottom of the photo tells the rest
static void _tell_below(void)
{
  const dt_app_import_state_t state = dt_app_import_state();
  if(state.phase == DT_APP_IMPORT_RUNNING)
  {
    if(!_s.pill)
      _s.pill = dt_app_progress_start(dt_app_import_order()->paths ? "Copie et vérification…"
                                      : "Vérification de la carte…", _stop, NULL);
    dt_app_progress_set(_s.pill, state.fraction);
    return;
  }
  if(!_s.pill) return;
  dt_app_progress_end(_s.pill);
  _s.pill = 0;
  const dt_app_import_order_t *order = dt_app_import_order();
  const gboolean trouble = _is_trouble(&state), finished = state.phase == DT_APP_IMPORT_FINISHED;
  dt_app_message_end(_s.said);
  _s.said = 0;
  _s.may_go = finished && !trouble && order->card;
  if(finished && trouble)
  {
    _warn(&state);
    return;
  }
  _name_apart();
  char *what = _state_text(&state);
  // two messages may be about two cards
  char *text = _message_text(order->card, _s.name, what);
  _s.said = dt_app_message(text, trouble || state.plain,
                           !finished ? "Ouvrir" : order->paths ? "Voir les photos" : NULL,
                           finished ? _show_photos : _open_sheet, NULL);
  g_free(text);
  g_free(what);
  // what is said of a card is no longer true once another one is there
  if(_s.may_go) _keep_looking();
}

static void _changed(void)
{
  _settle_warnings();
  if(g_strcmp0(dt_app_sheet_current(), "importer"))
    _tell_below();
  else
    _update();
}

/* ---- the sheet ---- */

static void _update_photos(const gboolean idle)
{
  const dt_app_scan_t *scan = dt_app_import_grid_scan();
  const int total = scan ? scan->photos->len : 0;
  const int chosen = dt_app_import_grid_chosen(), free_ones = dt_app_import_grid_new_ones();
  char *count = !total ? NULL
    : g_strdup_printf("%d choisie%s sur %d", chosen, chosen > 1 ? "s" : "", total);
  gtk_label_set_text(GTK_LABEL(_s.count), count ? count : "");
  g_free(count);
  gtk_widget_set_visible(_s.all, free_ones > 0);
  gtk_widget_set_sensitive(_s.all, idle);
  _set_label(_s.all, dt_app_import_grid_all_new_chosen() ? "Tout décocher" : "Tout cocher");

  const char *empty = _s.camera ? "Chaque photo prise arrive dans le dossier et l’album choisis."
    : !_s.source ? "Insère une carte ou choisis un dossier."
    : _s.scanning ? "Lecture…"
    : scan && scan->error ? "Ce dossier n’a pas pu être ouvert."
    : scan && scan->unread->len ? "Ce dossier n’a pas pu être lu en entier."
    : "Aucune photo ici.";
  gtk_label_set_text(GTK_LABEL(_s.empty_text), empty);
  gtk_stack_set_visible_child_name(GTK_STACK(_s.stack), total ? "photos" : "empty");
}

// darktable writes a small file beside each photo it knows: not on a card
static gboolean _can_stay(void)
{
  const dt_app_scan_t *scan = dt_app_import_grid_scan();
  return !_s.camera && scan && !scan->cards->len;
}

// all the photos of the card are known, and none is ticked: it can still be
// checked before it is taken out
static gboolean _can_check(void)
{
  const dt_app_scan_t *scan = dt_app_import_grid_scan();
  return !_s.camera && scan && scan->cards->len && scan->photos->len
         && !dt_app_import_grid_new_ones() && !dt_app_import_grid_chosen();
}

static void _update(void)
{
  if(!_s.go) return;
  const dt_app_import_state_t state = dt_app_import_state();
  const gboolean idle = state.phase == DT_APP_IMPORT_NONE;
  const int chosen = dt_app_import_grid_chosen();

  gtk_widget_set_sensitive(_s.source_place, idle);
  gtk_widget_set_sensitive(_s.stack, idle);
  gtk_widget_set_sensitive(_s.form, idle);
  _update_photos(idle);

  static const char *const files[] = { "Copier dans la bibliothèque", "Laisser sur place" };
  const int choices = _can_stay() ? 2 : 1;
  GtkWidget *list = gtk_bin_get_child(GTK_BIN(_s.files_place));
  if(!list || GPOINTER_TO_INT(g_object_get_data(G_OBJECT(list), "choices")) != choices)
  {
    list = dt_app_list_new(files, choices, _s.copy ? 0 : 1, _copy_chosen, NULL);
    g_object_set_data(G_OBJECT(list), "choices", GINT_TO_POINTER(choices));
    _put_list(_s.files_place, list, "app-import-files");
  }
  else
    dt_app_list_set(list, _s.copy ? 0 : 1);
  const dt_app_scan_t *scan = dt_app_import_grid_scan();
  _set_text(_s.stay_text, !_s.copy && scan && scan->unknown
            ? "De petits fichiers .xmp seront écrits sur ce disque, à côté des photos." : NULL);
  gtk_widget_set_sensitive(gtk_widget_get_parent(_s.folder), _s.copy);
  gtk_widget_set_sensitive(_s.second, _s.copy);

  char *folder = _s.copy ? _field(_s.folder, _folder_path) : NULL;
  char *second = _s.copy && _s.with_second && _s.second_disk && folder ? _second_folder(folder) : NULL;
  dt_app_check_set(_s.second, _s.copy && _s.with_second);
  char *where = second
    ? g_strconcat(second, _same_disk(folder, _s.second_disk)
                  ? "\nSur le même disque que la première : elle ne protège pas d’une panne." : "",
                  NULL)
    : NULL;
  _set_text(_s.second_text, where);
  gtk_widget_set_visible(_s.second_change, second != NULL);
  g_free(where);
  const gboolean check = idle && !dt_app_tether_running() && _can_check();
  const char *problem = idle && !check ? _problem(folder, second) : NULL;
  _set_text(_s.problem, problem);
  g_free(folder);
  g_free(second);

  // before an import, what the last ones left on a card
  char *text = _state_text(&state), *detail = idle ? NULL : dt_app_import_detail();
  if(idle || state.phase == DT_APP_IMPORT_FINISHED) _add_warnings(!idle, &text, &detail);
  gtk_widget_set_visible(_s.status, !idle || text);
  gtk_widget_set_visible(_s.bar, !idle);
  gtk_label_set_text(GTK_LABEL(_s.state), text ? text : "");
  g_free(text);
  GtkStyleContext *style = gtk_widget_get_style_context(_s.state);
  if(idle || _is_trouble(&state)) gtk_style_context_add_class(style, "app-attention");
  else gtk_style_context_remove_class(style, "app-attention");
  gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(_s.bar),
                                state.phase == DT_APP_IMPORT_FINISHED ? 1.0 : state.fraction);
  _set_text(_s.detail, detail);
  g_free(detail);

  char *import = chosen ? g_strdup_printf("Importer %d photo%s", chosen, chosen > 1 ? "s" : "")
                        : g_strdup("Importer");
  const gboolean running = state.phase == DT_APP_IMPORT_RUNNING;
  if(idle && (_s.camera || dt_app_tether_running()))
  {
    g_free(import);
    import = g_strdup(dt_app_tether_running() ? "Arrêter la capture" : "Commencer la capture");
  }
  if(check)
  {
    g_free(import);
    import = g_strdup("Vérifier la carte");
  }
  const gboolean finished = state.phase == DT_APP_IMPORT_FINISHED;
  const dt_app_import_order_t *order = dt_app_import_order();
  // a card was checked: there are no photos to go and see
  gtk_widget_set_visible(_s.go, !finished || order->paths);
  _set_label(_s.go, idle || running ? import : finished ? "Voir les photos" : "Reprendre");
  gtk_widget_set_sensitive(_s.go, !running && (!idle || dt_app_tether_running()
                                               || ((chosen || _s.camera || check) && !problem)));
  _set_label(_s.cancel, idle ? "Annuler" : running ? "Arrêter" : !finished ? "Abandonner"
                        : state.failed ? "Réessayer"
                        : state.unsure || state.elsewhere ? "Les importer" : "Fermer");
  g_free(import);
}

static void _toggle_all(gpointer data)
{
  dt_app_import_grid_choose_all(!dt_app_import_grid_all_new_chosen());
}

static GtkWidget *_field_new(const char *label,
                             GtkWidget *widget)
{
  GtkWidget *field = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  dt_gui_box_add(field, dt_app_text_new(label, DT_APP_TEXT_MUTED), widget);
  return field;
}

static GtkWidget *_place_new(void)
{
  // a GtkBin without a look nor a window
  GtkWidget *place = gtk_event_box_new();
  gtk_event_box_set_visible_window(GTK_EVENT_BOX(place), FALSE);
  return place;
}

static GtkWidget *_entry_new(const char *name)
{
  GtkWidget *entry = gtk_entry_new();
  gtk_widget_set_name(entry, name);
  gtk_entry_set_width_chars(GTK_ENTRY(entry), 8);
  gtk_widget_set_hexpand(entry, TRUE);
  g_signal_connect(entry, "changed", G_CALLBACK(_edited), NULL);
  return entry;
}

static GtkWidget *_named(GtkWidget *widget,
                         const char *name)
{
  gtk_widget_set_name(widget, name);
  return widget;
}

// a text that wraps, in a place of about chars letters: without that the sheet
// asks for the height it would have one word wide
static GtkWidget *_wrapped_new(const char *name,
                               const dt_app_text_t kind,
                               const int chars)
{
  GtkWidget *label = _named(dt_app_text_new("", kind), name);
  gtk_label_set_line_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
  gtk_label_set_width_chars(GTK_LABEL(label), chars);
  gtk_label_set_max_width_chars(GTK_LABEL(label), chars);
  return label;
}

static void _open_resume(gpointer data)
{
  dt_app_sheet_open("reprise", NULL);
}

static GtkWidget *_build_photos(void)
{
  _s.source_place = _place_new();
  _s.all = _named(dt_app_button_new("Tout décocher", _toggle_all, NULL), "app-import-all");
  _s.count = _named(dt_app_text_new("", DT_APP_TEXT_MUTED), "app-import-count");
  gtk_label_set_xalign(GTK_LABEL(_s.count), 1.0);

  GtkWidget *scrolled = gtk_scrolled_window_new(NULL, NULL);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_container_add(GTK_CONTAINER(scrolled), dt_app_import_grid_new(_update));

  GtkWidget *empty = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  _s.empty_text = _named(dt_app_text_new("", DT_APP_TEXT_MUTED), "app-import-empty");
  gtk_label_set_xalign(GTK_LABEL(_s.empty_text), 0.5);
  GtkWidget *choose = _named(dt_app_button_new("Choisir un dossier…", _ask_folder, NULL),
                             "app-import-folder");
  gtk_widget_set_halign(choose, GTK_ALIGN_CENTER);
  dt_gui_box_add(empty, _s.empty_text, choose);
  gtk_widget_set_valign(empty, GTK_ALIGN_CENTER);

  _s.stack = gtk_stack_new();
  gtk_stack_add_named(GTK_STACK(_s.stack), empty, "empty");
  gtk_stack_add_named(GTK_STACK(_s.stack), scrolled, "photos");
  gtk_widget_set_size_request(_s.stack, -1, 340);

  GtkWidget *left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
  dt_gui_box_add(left, _field_new("Source", _s.source_place),
                 dt_app_row_new(_s.all, _s.count, NULL), _s.stack,
                 dt_app_row_new(_named(dt_app_button_new("Reprendre un dossier de Lightroom…",
                                                         _open_resume, NULL),
                                       "app-import-lightroom"), NULL));
  gtk_widget_set_hexpand(left, TRUE);
  return left;
}

static GtkWidget *_build_form(void)
{
  _s.files_place = _place_new();
  _s.preset_place = _place_new();
  _s.folder = _entry_new("app-import-to");
  _s.album = _entry_new("app-import-album");
  gtk_entry_set_placeholder_text(GTK_ENTRY(_s.album), "Aucun");
  _s.second = _named(dt_app_check_new("Deuxième copie de sécurité", FALSE, _second_toggled, NULL),
                     "app-import-second");
  _s.second_text = _wrapped_new("app-import-second-where", DT_APP_TEXT_MUTED, 34);
  _s.second_change = _named(dt_app_button_new("Changer…", _change_second, NULL),
                            "app-import-second-change");
  gtk_widget_set_halign(_s.second_change, GTK_ALIGN_START);
  _s.problem = _wrapped_new("app-import-problem", DT_APP_TEXT_ATTENTION, 34);
  GtkWidget *browse = _named(dt_app_button_new("Choisir…", _folder_browse, NULL),
                             "app-import-browse");

  _s.form = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  _s.stay_text = _wrapped_new("app-import-stay", DT_APP_TEXT_MUTED, 34);
  dt_gui_box_add(_s.form, _field_new("Fichiers", _s.files_place), _s.stay_text,
                 _field_new("Dossier", dt_app_row_new(_s.folder, browse, NULL)),
                 _field_new("Ajouter à l’album", _s.album),
                 _field_new("Préréglage à l’arrivée", _s.preset_place),
                 _s.second, _s.second_text, _s.second_change, _s.problem);
  gtk_widget_set_size_request(_s.form, 310, -1);
  gtk_widget_set_hexpand(_s.form, FALSE);
  return _s.form;
}

static GtkWidget *_build(void)
{
  _s.copy = TRUE;
  char *disk = dt_conf_get_string(SECOND_DISK);
  _set_second_disk(disk);
  g_free(disk);

  GtkWidget *columns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 22);
  dt_gui_box_add(columns, _build_photos(), _build_form());

  _s.bar = gtk_progress_bar_new();
  _s.state = _wrapped_new("app-import-state", DT_APP_TEXT_NORMAL, 80);
  _s.detail = _wrapped_new("app-import-detail", DT_APP_TEXT_MUTED, 80);
  _s.status = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  // every photo is named, the sheet keeps its size
  GtkWidget *details = gtk_scrolled_window_new(NULL, NULL);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(details), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(details), TRUE);
  gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(details), 96);
  gtk_container_add(GTK_CONTAINER(details), _s.detail);
  dt_gui_box_add(_s.status, _s.bar, _s.state, details);

  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
  dt_gui_add_class(box, "app-importer");
  dt_gui_box_add(box, columns, _s.status);

  // they show and hide by themselves, whatever the sheet shows around them
  gtk_widget_show_all(box);
  gtk_widget_set_no_show_all(box, TRUE);
  _fill_sources();
  return box;
}

static GtkWidget *_build_footer(void)
{
  _s.cancel = _named(dt_app_button_new("Annuler", _cancel, NULL), "app-import-cancel");
  _s.go = _named(dt_app_primary_button_new("Importer", _go, NULL), "app-import-go");
  return dt_app_row_new(_s.cancel, _s.go, NULL);
}

static void _set_day(void)
{
  GDateTime *now = g_date_time_new_now_local();
  int year, month, day;
  g_date_time_get_ymd(now, &year, &month, &day);
  g_date_time_unref(now);
  char *path = dt_app_import_folder_of_day(_pictures(), year, month, day);
  char *folder = dt_app_import_folder_text(path, _pictures());
  gtk_entry_set_text(GTK_ENTRY(_s.folder), folder);
  g_clear_pointer(&_s.album_given, g_free);
  _name_album();
  g_free(folder);
  g_free(path);
}

static void _opened(gpointer data)
{
  if(_s.pill) dt_app_progress_end(_s.pill);
  _s.pill = 0;
  // unless there is a warning about it, that the user did not close
  const dt_app_import_state_t last = dt_app_import_state();
  _settle_warnings();
  _sort_warnings();
  gboolean warned = FALSE;
  for(const GList *l = _s.warnings; l; l = g_list_next(l))
    warned |= ((_warning_t *)l->data)->again;
  if(last.phase == DT_APP_IMPORT_FINISHED && !(warned && _is_trouble(&last)))
    dt_app_import_forget();
  dt_app_message_end(_s.said);
  _s.said = 0;
  if(dt_app_import_state().phase == DT_APP_IMPORT_NONE)
  {
    _s.with_second = _s.second_disk != NULL;
    _set_day();
    _fill_presets();
    _scan_source();
  }
  _look_for_cameras();
  _keep_looking();
  _update();
}

static void _closed(void)
{
  const dt_app_import_state_t state = dt_app_import_state();
  if(state.phase == DT_APP_IMPORT_RUNNING) _tell_below();
  if(state.phase == DT_APP_IMPORT_FINISHED)
  {
    // what was only said in the sheet
    _settle_warnings();
    if(_is_trouble(&state)) _warn(&state);
    dt_app_import_forget();
  }
  // to read one is not to close it
  for(const GList *l = _s.warnings; l; l = g_list_next(l))
  {
    _warning_t *warning = l->data;
    if(warning->reading && !dt_app_message_is_open(warning->message)) _show_warning(warning);
    warning->reading = FALSE;
  }
}

static gboolean _open_on(gpointer data)
{
  dt_app_sheet_open("importer", NULL);
  // what an import still says or has to do comes first
  if(dt_app_import_state().phase == DT_APP_IMPORT_NONE && g_strcmp0(_s.source, data)) _set_source(data);
  return G_SOURCE_REMOVE;
}

gboolean dt_app_import_from_card(const char *path)
{
  if(!dt_app_shell_active() || dt_app_import_disk(path) != DT_APP_DISK_CARD) return FALSE;
  char *folder = g_file_test(path, G_FILE_TEST_IS_DIR) ? g_strdup(path) : g_path_get_dirname(path);
  // the window may not be shown yet
  g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, _open_on, folder, g_free);
  return TRUE;
}

/* ---- for the tests ---- */

static void _describe(GString *json)
{
  static const char *const phases[] =
    { "none", "running", "finished", "stopped", "full", "gone", "not-written" };
  const dt_app_import_state_t state = dt_app_import_state();
  g_string_append_printf(json, "\"phase\":\"%s\",\"total\":%d,\"done\":%d,\"failed\":%d,"
                         "\"scanning\":%s,\"chosen\":%d,\"with_second\":%s,\"in_place\":%s,"
                         "\"copy\":%s,"
                         "\"text\":",
                         phases[state.phase], state.total, state.done, state.failed,
                         _s.scanning ? "true" : "false", dt_app_import_grid_chosen(),
                         _s.with_second ? "true" : "false", _can_stay() ? "true" : "false",
                         _s.copy ? "true" : "false");
  char *text = _state_text(&state);
  dt_app_probe_string(json, text ? text : "");
  g_free(text);
  text = dt_app_import_detail();
  g_string_append(json, ",\"detail\":");
  dt_app_probe_string(json, text);
  g_free(text);
  // the last one, with the warnings about other cards
  text = _s.go ? g_strconcat(gtk_label_get_text(GTK_LABEL(_s.state)), " // ",
                             gtk_label_get_text(GTK_LABEL(_s.detail)), NULL) : NULL;
  g_string_append(json, ",\"shown\":");
  dt_app_probe_string(json, text ? text : "");
  g_free(text);
  g_string_append(json, ",\"camera\":");
  dt_app_probe_string(json, _s.camera ? _s.camera : "");
  g_string_append(json, ",\"source\":");
  dt_app_probe_string(json, _s.source ? _s.source : "");
  g_string_append_c(json, ',');
  dt_app_import_grid_describe(json);
}

// "source <folder>" or "second <folder>", none to forget it: without the dialog
static void _probe(const char *argument,
                   GString *answer)
{
  if(g_str_has_prefix(argument, "source "))
    _set_source(argument + 7);
  else if(g_str_has_prefix(argument, "second"))
  {
    _set_second_disk(argument + (argument[6] ? 7 : 6));
    _s.with_second = _s.second_disk != NULL;
    _update();
  }
}

void dt_app_importer_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "importer",
    .tooltip = "Importer",
    .icon = DT_APP_ICON_IMPORT,
    .place = DT_APP_LEFT_SHEET,
    .describe = _describe,
  };
  static const dt_app_sheet_t sheet =
  {
    .id = "importer",
    .title = "Importer des photos",
    .wide = TRUE,
    .build = _build,
    .build_footer = _build_footer,
    .opened = _opened,
    .closed = _closed,
  };
  dt_app_register_tool(&tool);
  dt_app_register_sheet(&sheet);
  dt_app_probe_connect("importer", _probe);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
