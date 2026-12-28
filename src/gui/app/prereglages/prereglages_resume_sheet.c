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

#include "common/atomic.h"
#include "control/control.h"
#include "control/jobs.h"
#include "control/signal.h"
#include "gui/app/app_probe.h"
#include "gui/app/importer/importer_job.h"
#include "gui/app/importer/importer_scan.h"
#include "gui/app/prereglages/prereglages_resume.h"

#include <string.h>

/* the sheet that brings back a folder that Lightroom has exported */

#define PAGE 100

typedef struct _resume_t
{
  char *folder;
  GPtrArray *photos;   // dt_app_resumed_t
  int albums, total, unread;
  gboolean stopped, error;
} _resume_t;

static struct
{
  GtkWidget *choose, *busy, *bar, *busy_text, *result, *totals, *said;
  GtkWidget *missing_title, *missing, *photos, *before, *after, *place, *see;
  gboolean running;
  char *folder;      // while it runs
  gint done, total;
  dt_atomic_int stop;
  guint timer, pill;
  _resume_t *last;
  guint page;
} _s;

static void _resume_free(_resume_t *resume)
{
  if(!resume) return;
  g_free(resume->folder);
  if(resume->photos) g_ptr_array_unref(resume->photos);
  g_free(resume);
}

/* ---- what came of it ---- */

static int _count(const dt_app_resume_status_t status)
{
  int n = 0;
  for(guint i = 0; i < _s.last->photos->len; i++)
    n += ((dt_app_resumed_t *)g_ptr_array_index(_s.last->photos, i))->status == status;
  return n;
}

static void _add_total(const int count,
                       const char *one,
                       const char *many)
{
  char *number = g_strdup_printf("%d", count);
  GtkWidget *value = gtk_label_new(number);
  g_free(number);
  dt_gui_add_class(value, "app-report-number");
  gtk_label_set_xalign(GTK_LABEL(value), 0.0);
  GtkWidget *label = gtk_label_new(count > 1 ? many : one);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0);
  dt_gui_add_class(label, "app-muted");
  dt_gui_box_add(_s.totals, dt_gui_vbox(value, label));
}

typedef struct _lost_t
{
  const char *label;
  int photos;
} _lost_t;

static gint _most_first(gconstpointer a,
                        gconstpointer b)
{
  const _lost_t *la = a, *lb = b;
  return la->photos != lb->photos ? lb->photos - la->photos : strcmp(la->label, lb->label);
}

// what is not done here, over all the photos: "Masques : 4 photos"
static char *_missing_text(void)
{
  GHashTable *count = g_hash_table_new(g_str_hash, g_str_equal);
  for(guint i = 0; i < _s.last->photos->len; i++)
  {
    const dt_app_resumed_t *photo = g_ptr_array_index(_s.last->photos, i);
    if(!photo->t) continue;
    // a photo may have several lines of the same name
    GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
    for(guint j = 0; j < photo->t->lines->len; j++)
    {
      const dt_app_report_line_t *line = g_ptr_array_index(photo->t->lines, j);
      if(line->verdict != DT_APP_VERDICT_LEFT || !g_hash_table_add(seen, line->label)) continue;
      const int n = GPOINTER_TO_INT(g_hash_table_lookup(count, line->label));
      g_hash_table_insert(count, line->label, GINT_TO_POINTER(n + 1));
    }
    g_hash_table_destroy(seen);
  }
  GArray *sorted = g_array_new(FALSE, FALSE, sizeof(_lost_t));
  GHashTableIter iter;
  gpointer key, value;
  g_hash_table_iter_init(&iter, count);
  while(g_hash_table_iter_next(&iter, &key, &value))
  {
    const _lost_t lost = { key, GPOINTER_TO_INT(value) };
    g_array_append_val(sorted, lost);
  }
  g_array_sort(sorted, _most_first);
  GString *text = g_string_new(NULL);
  for(guint i = 0; i < sorted->len; i++)
  {
    const _lost_t *lost = &g_array_index(sorted, _lost_t, i);
    g_string_append_printf(text, "%s%s : %d photo%s", i ? "\n" : "", lost->label, lost->photos,
                           lost->photos > 1 ? "s" : "");
  }
  g_array_free(sorted, TRUE);
  g_hash_table_destroy(count);
  return g_string_free(text, FALSE);
}

static void _add_line(GString *text,
                      char *line)
{
  g_string_append_printf(text, "%s%s", text->len ? "\n" : "", line);
  g_free(line);
}

// what is to be known before the list
static char *_said_text(void)
{
  const _resume_t *last = _s.last;
  GString *said = g_string_new(NULL);
  if(last->error) _add_line(said, g_strdup("Ce dossier ne peut pas être lu."));
  else if(!last->total) _add_line(said, g_strdup("Aucune photo dans ce dossier."));
  if(last->stopped)
    _add_line(said, g_strdup_printf("Arrêté : %d photos sur %d. Choisis le même dossier pour continuer.",
                                    last->photos->len, last->total));
  if(last->unread)
    _add_line(said, g_strdup_printf("%d fichiers ou dossiers n’ont pas pu être lus.", last->unread));
  int unwritten = 0, rewritten = 0;
  for(guint i = 0; i < last->photos->len; i++)
  {
    const dt_app_resumed_t *photo = g_ptr_array_index(last->photos, i);
    unwritten += photo->unwritten;
    rewritten += photo->rewritten && !photo->unwritten;
  }
  if(rewritten)
    _add_line(said, g_strdup_printf
      (rewritten > 1 ? "%d photos réglées ici n’avaient pas de fichier .xmp à jour : il est écrit à nouveau."
       : "%d photo réglée ici n’avait pas de fichier .xmp à jour : il est écrit à nouveau.", rewritten));
  if(unwritten)
    _add_line(said, g_strdup_printf
      ("%d photo%s : les réglages sont dans la bibliothèque, mais n’ont pas pu être écrits à côté "
       "(dossier protégé ou disque plein).", unwritten, unwritten > 1 ? "s" : ""));
  const int known = _count(DT_APP_RESUME_KNOWN);
  if(known)
    _add_line(said, g_strdup_printf
      (known > 1 ? "%d photos déjà réglées ici : leurs réglages sont gardés, ceux de Lightroom ne sont pas repris."
       : "%d photo déjà réglée ici : ses réglages sont gardés, ceux de Lightroom ne sont pas repris.", known));
  return g_string_free(said, FALSE);
}

static void _see_photo(gpointer data)
{
  const dt_app_resumed_t *photo = data;
  if(photo->t) dt_app_report_open(photo->name, photo->t, NULL, "reprise");
}

static gboolean _has_failed(const dt_app_resumed_t *photo)
{
  return photo->status == DT_APP_RESUME_REFUSED || photo->status == DT_APP_RESUME_NO_SETTINGS_READ;
}

static void _show_page(void)
{
  dt_app_box_clear(_s.photos);
  const guint n = _s.last->photos->len;
  const guint end = MIN(n, (_s.page + 1) * PAGE);
  for(guint i = _s.page * PAGE; i < end; i++)
  {
    dt_app_resumed_t *photo = g_ptr_array_index(_s.last->photos, i);
    char *note = photo->t ? dt_app_report_summary(photo->t) : g_strdup(photo->why);
    GtkWidget *row = dt_app_preset_row_new(photo->name, note, _see_photo, photo);
    g_free(note);
    if(_has_failed(photo)) dt_gui_add_class(row, "app-resume-failed");
    char *name = g_strdup_printf("app-reprise-%d", i);
    gtk_widget_set_name(row, name);
    g_free(name);
    gtk_widget_set_sensitive(row, photo->t || _has_failed(photo));
    dt_gui_box_add(_s.photos, row);
  }
  char *text = g_strdup_printf("%d à %d sur %d", n ? _s.page * PAGE + 1 : 0, end, n);
  gtk_label_set_text(GTK_LABEL(_s.place), text);
  g_free(text);
  gtk_widget_set_visible(gtk_widget_get_parent(_s.before), n > PAGE);
  gtk_widget_set_sensitive(_s.before, _s.page > 0);
  gtk_widget_set_sensitive(_s.after, end < n);
}

static void _turn(gpointer data)
{
  _s.page += GPOINTER_TO_INT(data);
  _show_page();
}

static void _update(void)
{
  if(!_s.choose) return;
  gtk_widget_set_sensitive(_s.choose, !_s.running);
  gtk_widget_set_visible(_s.busy, _s.running);
  gtk_widget_set_visible(_s.result, !_s.running && _s.last);
  gtk_widget_set_sensitive(_s.see, !_s.running && _s.last && _s.last->photos->len);
  if(_s.running || !_s.last) return;

  dt_app_box_clear(_s.totals);
  _add_total(_count(DT_APP_RESUME_DONE), "photo avec ses réglages", "photos avec leurs réglages");
  _add_total(_count(DT_APP_RESUME_PLAIN) + _count(DT_APP_RESUME_KNOWN)
             + _count(DT_APP_RESUME_APPLIED) + _count(DT_APP_RESUME_NOT_LOOKED), "sans réglage à reprendre",
             "sans réglage à reprendre");
  _add_total(_count(DT_APP_RESUME_REFUSED) + _count(DT_APP_RESUME_NO_SETTINGS_READ), "en échec",
             "en échec");
  _add_total(_s.last->albums, "album", "albums");
  gtk_widget_show_all(_s.totals);
  char *said = _said_text();
  gtk_label_set_text(GTK_LABEL(_s.said), said);
  gtk_widget_set_visible(_s.said, said[0]);
  g_free(said);
  char *missing = _missing_text();
  gtk_label_set_text(GTK_LABEL(_s.missing), missing);
  gtk_widget_set_visible(_s.missing_title, missing[0]);
  gtk_widget_set_visible(gtk_widget_get_ancestor(_s.missing, GTK_TYPE_SCROLLED_WINDOW), missing[0]);
  g_free(missing);
  _s.page = 0;
  _show_page();
}

/* ---- the job ---- */

static gboolean _stopped(gpointer data)
{
  return dt_atomic_get_int(&_s.stop) || !dt_control_running();
}

static void _open_sheet(gpointer data)
{
  dt_app_sheet_open("reprise", NULL);
}

// darktable says for each photo of a protected folder that it cannot write
// there: the report does, once
static void _hide_messages(gpointer instance,
                           gpointer data)
{
  dt_control_t *dc = darktable.control;
  char *folder = g_markup_escape_text(_s.folder, -1);
  dt_pthread_mutex_lock(&dc->log_mutex);
  gboolean ours = dc->log_ack != dc->log_pos;
  for(int i = MAX(dc->log_ack, dc->log_pos - (DT_CTL_LOG_SIZE - 1)); i < dc->log_pos; i++)
    ours &= strstr(dc->log_message[i & (DT_CTL_LOG_SIZE - 1)], folder) != NULL;
  dt_pthread_mutex_unlock(&dc->log_mutex);
  g_free(folder);
  if(ours) dt_control_log_ack_all();
}

static gboolean _finished(gpointer data)
{
  _resume_t *resume = data;
  _s.running = FALSE;
  _hide_messages(NULL, NULL);
  DT_CONTROL_SIGNAL_DISCONNECT(_hide_messages, &_s);
  g_free(_s.folder);
  _s.folder = NULL;
  if(_s.timer) g_source_remove(_s.timer);
  _s.timer = 0;
  if(_s.pill) dt_app_progress_end(_s.pill);
  _s.pill = 0;
  _resume_free(_s.last);
  _s.last = resume;
  dt_app_import_refresh();
  _update();
  if(g_strcmp0(dt_app_sheet_current(), "reprise"))
    dt_app_message("La reprise de Lightroom est finie.", FALSE, "Voir le bilan", _open_sheet, NULL);
  return G_SOURCE_REMOVE;
}

static int32_t _run(dt_job_t *job)
{
  _resume_t *resume = *(_resume_t **)dt_control_job_get_params(job);
  dt_app_scan_t *scan = dt_app_import_scan(resume->folder, _stopped, NULL);
  resume->error = scan->error;
  resume->total = scan->photos->len;
  resume->unread = scan->unread->len;
  g_atomic_int_set(&_s.total, resume->total);
  GHashTable *albums = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
  dt_app_preset_run_t *run = NULL;
  for(guint i = 0; i < scan->photos->len; i++)
  {
    resume->stopped = _stopped(NULL);
    if(resume->stopped) break;
    const dt_app_found_t *found = g_ptr_array_index(scan->photos, i);
    char *album = dt_app_resume_album(resume->folder, found->path);
    dt_app_resumed_t *photo = dt_app_resume_photo(found->path, album, &run);
    g_ptr_array_add(resume->photos, photo);
    if(album && photo->status != DT_APP_RESUME_REFUSED) g_hash_table_add(albums, album);
    else g_free(album);
    g_atomic_int_inc(&_s.done);
  }
  dt_app_preset_record(run);
  dt_app_preset_forget(run);
  dt_app_resume_settle(resume->photos);
  resume->albums = g_hash_table_size(albums);
  g_hash_table_destroy(albums);
  dt_app_scan_free(scan);
  g_idle_add(_finished, resume);
  return 0;
}

static gboolean _tell(gpointer data)
{
  const int done = g_atomic_int_get(&_s.done), total = g_atomic_int_get(&_s.total);
  const double fraction = total ? (double)done / total : 0.0;
  char *text = total ? g_strdup_printf("Photo %d sur %d", MIN(done + 1, total), total)
    : g_strdup("Lecture du dossier…");
  gtk_label_set_text(GTK_LABEL(_s.busy_text), text);
  g_free(text);
  gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(_s.bar), fraction);
  if(_s.pill) dt_app_progress_set(_s.pill, fraction);
  return G_SOURCE_CONTINUE;
}

static void _stop(gpointer data)
{
  dt_atomic_set_int(&_s.stop, TRUE);
}

// takes folder
static void _start(char *folder)
{
  if(_s.running || !folder)
  {
    g_free(folder);
    return;
  }
  dt_app_import_look_at_disks();
  // our own files go beside the photos
  if(dt_app_import_disk(folder) == DT_APP_DISK_CARD)
  {
    dt_app_toast("Ce dossier est sur une carte : copie-le d’abord sur ton disque");
    g_free(folder);
    return;
  }
  const size_t length = strlen(folder);
  if(length > 1 && folder[length - 1] == G_DIR_SEPARATOR) folder[length - 1] = 0;
  _resume_t *resume = g_new0(_resume_t, 1);
  resume->folder = folder;
  resume->photos = g_ptr_array_new_with_free_func(dt_app_resumed_free);
  _s.running = TRUE;
  _s.folder = g_strdup(folder);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_CONTROL_LOG_REDRAW, _hide_messages, &_s);
  _s.done = _s.total = 0;
  dt_atomic_set_int(&_s.stop, FALSE);
  _s.timer = g_timeout_add(200, _tell, NULL);
  _tell(NULL);
  dt_job_t *job = dt_control_job_create(&_run, "app bring back from lightroom");
  _resume_t **params = g_new(_resume_t *, 1);
  *params = resume;
  dt_control_job_set_params(job, params, g_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_BG, job);
  _update();
}

static void _choose(gpointer data)
{
  GtkFileChooserNative *chooser = gtk_file_chooser_native_new
    ("Choisir le dossier exporté de Lightroom", GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)),
     GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "Choisir", "Annuler");
  dt_app_chooser_begin(chooser);
  char *folder = NULL;
  if(dt_gui_native_dialog_run(GTK_NATIVE_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT)
  {
    folder = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));
    dt_app_chooser_end(chooser);
  }
  g_object_unref(chooser);
  _start(folder);
}

/* ---- the sheet ---- */

static GtkWidget *_wrapped(const char *text,
                           const dt_app_text_t kind)
{
  GtkWidget *label = dt_app_text_new(text, kind);
  gtk_label_set_line_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
  gtk_label_set_width_chars(GTK_LABEL(label), 100);
  gtk_label_set_max_width_chars(GTK_LABEL(label), 100);
  return label;
}

static GtkWidget *_scrolled(GtkWidget *child,
                            const int height)
{
  GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
  gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), height);
  gtk_container_add(GTK_CONTAINER(scroll), child);
  return scroll;
}

static GtkWidget *_named(GtkWidget *widget,
                         const char *name)
{
  gtk_widget_set_name(widget, name);
  return widget;
}

static GtkWidget *_build(void)
{
  _s.choose = _named(dt_app_primary_button_new("Choisir le dossier exporté…", _choose, NULL),
                     "app-reprise-choose");
  _s.bar = gtk_progress_bar_new();
  _s.busy_text = dt_app_text_new("", DT_APP_TEXT_MUTED);
  _s.busy = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  dt_gui_box_add(_s.busy, _s.bar,
                 dt_app_row_new(_s.busy_text, _named(dt_app_button_new("Arrêter", _stop, NULL),
                                                     "app-reprise-stop"), NULL));

  _s.totals = _named(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 28), "app-reprise-totals");
  _s.said = _named(_wrapped("", DT_APP_TEXT_ATTENTION), "app-reprise-said");
  _s.missing_title = dt_app_list_title_new("Ce qui manque");
  _s.missing = _named(_wrapped("", DT_APP_TEXT_MUTED), "app-reprise-missing");
  _s.photos = dt_gui_vbox();
  _s.before = _named(dt_app_button_new("Précédentes", _turn, GINT_TO_POINTER(-1)), "app-reprise-before");
  _s.after = _named(dt_app_button_new("Suivantes", _turn, GINT_TO_POINTER(1)), "app-reprise-after");
  _s.place = dt_app_text_new("", DT_APP_TEXT_MUTED);
  _s.result = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  dt_gui_box_add(_s.result, _s.totals, _s.said, _s.missing_title, _scrolled(_s.missing, 92),
                 dt_app_list_title_new("Photo par photo"), _scrolled(_s.photos, 210),
                 dt_app_row_new(_s.place, _s.before, _s.after, NULL));

  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
  dt_gui_add_class(box, "app-prereglages");
  dt_gui_box_add(box,
                 _wrapped("Exporte tes albums depuis Lightroom en « Original », avec leurs réglages, puis "
                          "choisis ici le dossier. Chaque dossier devient un album, et tu as un bilan par "
                          "photo.", DT_APP_TEXT_NORMAL),
                 _wrapped("Les photos restent où elles sont. Ni les originaux ni les fichiers de Lightroom "
                          "ne sont modifiés : l’app pose les siens à côté.", DT_APP_TEXT_MUTED),
                 dt_app_row_new(_s.choose, NULL), _s.busy, _s.result,
                 _wrapped("À refaire à la main : l’ordre des albums, les masques, les versions et la retouche "
                          "générative. Garde Lightroom tant que tu n’as pas vérifié le résultat.",
                          DT_APP_TEXT_MUTED));
  gtk_widget_show_all(box);
  gtk_widget_set_no_show_all(box, TRUE);
  return box;
}

static void _close(gpointer data)
{
  dt_app_sheet_close();
}

static void _see_photos(gpointer data)
{
  dt_app_sheet_close();
  dt_app_show_all_photos();
}

static GtkWidget *_build_footer(void)
{
  _s.see = _named(dt_app_primary_button_new("Voir les photos", _see_photos, NULL), "app-reprise-see");
  return dt_app_row_new(_named(dt_app_button_new("Fermer", _close, NULL), "app-reprise-close"),
                        _s.see, NULL);
}

static void _opened(gpointer data)
{
  if(_s.pill) dt_app_progress_end(_s.pill);
  _s.pill = 0;
  _update();
}

static void _closed(void)
{
  if(_s.running) _s.pill = dt_app_progress_start("Reprise de Lightroom…", _stop, NULL);
}

/* ---- for the tests ---- */

// prereglages-reprendre <folder>: as if it had been chosen; without it, how it goes
static void _probe(const char *argument,
                   GString *answer)
{
  if(argument[0])
  {
    dt_app_sheet_open("reprise", NULL);
    _start(g_strdup(argument));
  }
  g_string_append_printf(answer, "{\"running\":%s,\"darktable\":%s", _s.running ? "true" : "false",
                         gtk_widget_get_visible(dt_ui_log_msg(darktable.gui->ui)) ? "true" : "false");
  if(!_s.running && _s.last)
  {
    g_string_append_printf(answer, ",\"albums\":%d,\"total\":%d,\"photos\":[", _s.last->albums,
                           _s.last->total);
    for(guint i = 0; i < _s.last->photos->len; i++)
    {
      const dt_app_resumed_t *photo = g_ptr_array_index(_s.last->photos, i);
      g_string_append_printf(answer, "%s{\"status\":%d,\"kept\":%d,\"near\":%d,\"left\":%d,\"name\":",
                             i ? "," : "", photo->status,
                             photo->t ? dt_app_translation_count(photo->t, DT_APP_VERDICT_KEPT) : 0,
                             photo->t ? dt_app_translation_count(photo->t, DT_APP_VERDICT_NEAR) : 0,
                             photo->t ? dt_app_translation_count(photo->t, DT_APP_VERDICT_LEFT) : 0);
      dt_app_probe_string(answer, photo->name);
      if(photo->why)
      {
        g_string_append(answer, ",\"note\":");
        dt_app_probe_string(answer, photo->why);
      }
      g_string_append_c(answer, '}');
    }
    char *missing = _missing_text();
    g_string_append(answer, "],\"missing\":");
    dt_app_probe_string(answer, missing);
    g_free(missing);
    char *said = _said_text();
    g_string_append(answer, ",\"said\":");
    dt_app_probe_string(answer, said);
    g_free(said);
  }
  g_string_append_c(answer, '}');
}

void dt_app_resume_register(void)
{
  static const dt_app_sheet_t sheet =
  {
    .id = "reprise",
    .title = "Reprendre un dossier de Lightroom",
    .wide = TRUE,
    .build = _build,
    .build_footer = _build_footer,
    .opened = _opened,
    .closed = _closed,
  };
  dt_app_register_sheet(&sheet);
  dt_app_probe_connect("prereglages-reprendre", _probe);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
