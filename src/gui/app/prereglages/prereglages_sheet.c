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
#include "gui/app/app_probe.h"

/* the sheet that reads the files of Lightroom, and the report of each one */

// what the sheet can name, the rest is counted
#define NAMED 200

typedef struct _import_t
{
  GList *paths;        // char *, files and folders
  char *example;       // or the content of a file
  dt_app_preset_t *last;
  int files, good;
  GPtrArray *errors;   // char *
} _import_t;

static struct
{
  GtkWidget *text, *buttons, *busy, *busy_text, *list_title, *list, *errors;
  gboolean running;
  gint done, total;
  dt_atomic_int stop;
  GPtrArray *said;     // char *, the errors of the last import
  guint timer;
} _s;

static struct
{
  GtkWidget *totals, *table, *back, *remove, *try;
  dt_app_preset_t *preset;
  const char *from;
} _r;

/* ---- the report ---- */

static void _add_total(const int count,
                       const char *text)
{
  char *number = g_strdup_printf("%d", count);
  GtkWidget *value = gtk_label_new(number);
  g_free(number);
  dt_gui_add_class(value, "app-report-number");
  gtk_label_set_xalign(GTK_LABEL(value), 0.0);
  GtkWidget *label = gtk_label_new(text);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0);
  dt_gui_add_class(label, "app-muted");
  dt_gui_box_add(_r.totals, dt_gui_vbox(value, label));
}

static void _add_cell(const int column,
                      const int row,
                      const char *text,
                      const char *class_name)
{
  // the width of each one, in letters
  static const int width[] = { 22, 14, 9, 42 };
  char *shorter = column == 1 && g_utf8_strlen(text, -1) > 24
    ? g_utf8_substring(text, 0, 24) : g_strdup(text);
  GtkWidget *cell = gtk_label_new(shorter);
  g_free(shorter);
  gtk_label_set_xalign(GTK_LABEL(cell), 0.0);
  gtk_label_set_yalign(GTK_LABEL(cell), 0.0);
  gtk_label_set_line_wrap(GTK_LABEL(cell), TRUE);
  gtk_label_set_line_wrap_mode(GTK_LABEL(cell), PANGO_WRAP_WORD_CHAR);
  gtk_label_set_width_chars(GTK_LABEL(cell), width[column]);
  gtk_label_set_max_width_chars(GTK_LABEL(cell), width[column]);
  gtk_widget_set_hexpand(cell, column == 3);
  dt_gui_add_class(cell, "app-report-cell");
  if(class_name) dt_gui_add_class(cell, class_name);
  gtk_grid_attach(GTK_GRID(_r.table), cell, column, row, 1, 1);
}

char *dt_app_report_summary(const dt_app_translation_t *t)
{
  const int near = dt_app_translation_count(t, DT_APP_VERDICT_NEAR);
  const int left = dt_app_translation_count(t, DT_APP_VERDICT_LEFT);
  return g_strdup_printf("%d repris, %d approché%s, %d ignoré%s",
                         dt_app_translation_count(t, DT_APP_VERDICT_KEPT),
                         near, near > 1 ? "s" : "", left, left > 1 ? "s" : "");
}

void dt_app_report_open(const char *title,
                        const dt_app_translation_t *t,
                        dt_app_preset_t *preset,
                        const char *back)
{
  if(preset) dt_app_preset_ref(preset);
  // builds it, and closes the other one
  dt_app_sheet_open("lr-bilan", NULL);
  if(_r.preset) dt_app_preset_unref(_r.preset);
  _r.preset = preset;
  _r.from = back;
  dt_app_sheet_set_title("lr-bilan", title);
  gtk_widget_set_visible(_r.remove, preset != NULL);
  gtk_widget_set_visible(_r.try, preset != NULL);

  dt_app_box_clear(_r.totals);
  const int near = dt_app_translation_count(t, DT_APP_VERDICT_NEAR);
  const int left = dt_app_translation_count(t, DT_APP_VERDICT_LEFT);
  _add_total(dt_app_translation_count(t, DT_APP_VERDICT_KEPT), "repris");
  _add_total(near, near > 1 ? "approchés" : "approché");
  _add_total(left, left > 1 ? "ignorés" : "ignoré");
  _add_total(t->zero, "laissés à zéro");

  dt_app_box_clear(_r.table);
  static const char *const heads[] = { "Réglage", "Dans Lightroom", "Ici", "Pourquoi" };
  static const char *const classes[DT_APP_VERDICTS] = { NULL, "app-report-near", "app-report-left" };
  for(int i = 0; i < 4; i++) _add_cell(i, 0, heads[i], "app-muted");
  for(guint i = 0; i < t->lines->len; i++)
  {
    const dt_app_report_line_t *line = g_ptr_array_index(t->lines, i);
    _add_cell(0, i + 1, line->label, NULL);
    _add_cell(1, i + 1, line->value ? line->value : "", NULL);
    _add_cell(2, i + 1, dt_app_verdict_text(line->verdict), classes[line->verdict]);
    _add_cell(3, i + 1, line->why ? line->why : "", "app-muted");
  }
  gtk_widget_show_all(_r.table);
  gtk_widget_show_all(_r.totals);
}

static GtkWidget *_report_build(void)
{
  _r.totals = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 28);
  gtk_widget_set_name(_r.totals, "app-report-totals");
  _r.table = gtk_grid_new();
  gtk_widget_set_name(_r.table, "app-report-table");
  gtk_grid_set_column_spacing(GTK_GRID(_r.table), 14);
  GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
  gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 380);
  gtk_container_add(GTK_CONTAINER(scroll), _r.table);
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  dt_gui_add_class(box, "app-prereglages");
  dt_gui_box_add(box, _r.totals, scroll);
  return box;
}

static void _back(gpointer data)
{
  dt_app_sheet_open(_r.from ? _r.from : "lr", NULL);
}

static void _bring_back(gpointer data)
{
  dt_app_preset_t *preset = data;
  dt_app_presets_bring_back(preset);
  dt_app_preset_unref(preset);
  dt_app_presets_panel_refresh();
}

static void _remove(gpointer data)
{
  dt_app_preset_t *preset = _r.preset;
  _r.preset = NULL;
  if(!preset) return;
  if(dt_app_presets_remove(preset))
  {
    char *text = g_strdup_printf("%s supprimé", preset->name);
    // what the message holds is let go of when the app quits
    dt_app_message(text, FALSE, "Annuler", _bring_back, dt_app_preset_ref(preset));
    g_free(text);
  }
  else dt_app_toast("Ce préréglage n’a pas pu être supprimé");
  dt_app_preset_unref(preset);
  dt_app_presets_panel_refresh();
  dt_app_sheet_open("lr", NULL);
}

static void _try(gpointer data)
{
  if(!_r.preset) return;
  dt_app_preset_t *preset = dt_app_preset_ref(_r.preset);
  dt_app_presets_try(preset);
  dt_app_preset_unref(preset);
}

static GtkWidget *_report_footer(void)
{
  _r.back = dt_app_button_new("Retour", _back, NULL);
  gtk_widget_set_name(_r.back, "app-report-back");
  _r.remove = dt_app_button_new("Supprimer", _remove, NULL);
  gtk_widget_set_name(_r.remove, "app-report-remove");
  _r.try = dt_app_primary_button_new("Essayer sur la photo", _try, NULL);
  gtk_widget_set_name(_r.try, "app-report-try");
  gtk_widget_set_no_show_all(_r.remove, TRUE);
  gtk_widget_set_no_show_all(_r.try, TRUE);
  return dt_app_row_new(_r.back, _r.remove, _r.try, NULL);
}

/* ---- the list of what was imported ---- */

static void _see(gpointer data)
{
  dt_app_preset_t *preset = data;
  dt_app_report_open(preset->name, preset->t, preset, "lr");
}

static void _update(void)
{
  if(!_s.list) return;
  dt_app_box_clear(_s.list);
  static GPtrArray *list = NULL; // the rows point into it
  if(list) g_ptr_array_unref(list);
  list = dt_app_presets_list();
  int n = 0;
  for(guint i = 0; i < list->len; i++)
  {
    dt_app_preset_t *preset = g_ptr_array_index(list, i);
    if(!preset->path) continue;
    char *note = dt_app_report_summary(preset->t);
    GtkWidget *row = dt_app_preset_row_new(preset->name, note, _see, preset);
    g_free(note);
    char *name = g_strdup_printf("app-lr-%d", n++);
    gtk_widget_set_name(row, name);
    g_free(name);
    dt_gui_box_add(_s.list, row);
  }
  gtk_widget_set_visible(_s.list_title, n > 0);
  gtk_widget_set_visible(gtk_widget_get_ancestor(_s.list, GTK_TYPE_SCROLLED_WINDOW), n > 0);

  GString *text = g_string_new(NULL);
  for(guint i = 0; _s.said && i < _s.said->len && i < NAMED; i++)
    g_string_append_printf(text, "%s%s", i ? "\n" : "", (char *)g_ptr_array_index(_s.said, i));
  if(_s.said && _s.said->len > NAMED)
    g_string_append_printf(text, "\n… et %d autres", _s.said->len - NAMED);
  gtk_label_set_text(GTK_LABEL(_s.errors), text->str);
  gtk_widget_set_visible(gtk_widget_get_ancestor(_s.errors, GTK_TYPE_SCROLLED_WINDOW), text->len > 0);
  g_string_free(text, TRUE);
  gtk_widget_set_visible(_s.busy, _s.running);
  gtk_widget_set_sensitive(_s.buttons, !_s.running);
}

/* ---- the import ---- */

static void _import_free(_import_t *import)
{
  g_list_free_full(import->paths, g_free);
  g_free(import->example);
  if(import->last) dt_app_preset_unref(import->last);
  if(import->errors) g_ptr_array_unref(import->errors);
  g_free(import);
}

static gboolean _imported(gpointer data)
{
  _import_t *import = data;
  _s.running = FALSE;
  if(_s.timer) g_source_remove(_s.timer);
  _s.timer = 0;
  if(_s.said) g_ptr_array_unref(_s.said);
  _s.said = import->errors;
  import->errors = NULL;
  dt_app_presets_panel_refresh();
  _update();
  const gboolean here = !g_strcmp0(dt_app_sheet_current(), "lr");
  if(here && import->files == 1 && import->good == 1) _see(import->last);
  else if(!here)
  {
    char *text = import->good > 1 ? g_strdup_printf("%d préréglages importés", import->good)
      : g_strdup_printf("%d préréglage importé", import->good);
    dt_app_toast(text);
    g_free(text);
  }
  _import_free(import);
  return G_SOURCE_REMOVE;
}

static void _import_one(_import_t *import,
                        const char *path)
{
  if(dt_atomic_get_int(&_s.stop) || !dt_control_running()) return;
  dt_app_lr_error_t error = DT_APP_LR_OK;
  dt_app_preset_t *preset = path ? dt_app_presets_import(path, &error)
    : dt_app_presets_add(import->example, strlen(import->example), "exemple.xmp", &error);
  import->files++;
  g_atomic_int_inc(&_s.done);
  if(preset)
  {
    import->good++;
    if(import->last) dt_app_preset_unref(import->last);
    import->last = preset;
    return;
  }
  char *name = path ? g_filename_display_basename(path) : g_strdup("exemple.xmp");
  g_ptr_array_add(import->errors, g_strdup_printf("%s : %s, non importé.", name,
                                                  dt_app_lr_error_text(error)));
  g_free(name);
}

static int32_t _import_run(dt_job_t *job)
{
  _import_t *import = *(_import_t **)dt_control_job_get_params(job);
  if(import->example) _import_one(import, NULL);
  g_atomic_int_set(&_s.total, g_list_length(import->paths));
  for(const GList *l = import->paths; l; l = g_list_next(l))
  {
    if(!g_file_test(l->data, G_FILE_TEST_IS_DIR))
    {
      _import_one(import, l->data);
      continue;
    }
    gboolean whole;
    GPtrArray *files = dt_app_presets_in_folder(l->data, &whole);
    if(!whole)
    {
      char *name = g_filename_display_basename(l->data);
      g_ptr_array_add(import->errors, g_strdup_printf
        ("%s : dossier trop grand, tout n’a pas été lu ; %u fichiers l’ont été. Choisis ses "
         "sous-dossiers un par un pour les autres.", name, files->len));
      g_free(name);
    }
    g_atomic_int_add(&_s.total, (gint)files->len - 1);
    if(!files->len)
    {
      char *name = g_filename_display_basename(l->data);
      g_ptr_array_add(import->errors,
                      g_strdup_printf("%s : aucun fichier .xmp ou .lrtemplate dans ce dossier.", name));
      g_free(name);
    }
    for(guint i = 0; i < files->len; i++) _import_one(import, g_ptr_array_index(files, i));
    // a single file of a folder is not what was pointed at
    import->files++;
    g_ptr_array_unref(files);
  }
  g_idle_add(_imported, import);
  return 0;
}

static gboolean _tell(gpointer data)
{
  char *text = g_strdup_printf("Lecture des fichiers : %d sur %d", g_atomic_int_get(&_s.done),
                               g_atomic_int_get(&_s.total));
  gtk_label_set_text(GTK_LABEL(_s.busy_text), text);
  g_free(text);
  return G_SOURCE_CONTINUE;
}

static void _start(GList *paths,
                   const char *example)
{
  if(_s.running || (!paths && !example)) return;
  _import_t *import = g_new0(_import_t, 1);
  import->paths = paths;
  import->example = g_strdup(example);
  import->errors = g_ptr_array_new_with_free_func(g_free);
  _s.running = TRUE;
  _s.done = _s.total = 0;
  dt_atomic_set_int(&_s.stop, FALSE);
  gtk_label_set_text(GTK_LABEL(_s.busy_text), "Lecture des fichiers…");
  _s.timer = g_timeout_add(200, _tell, NULL);
  dt_job_t *job = dt_control_job_create(&_import_run, "app read presets");
  _import_t **params = g_new(_import_t *, 1);
  *params = import;
  dt_control_job_set_params(job, params, g_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_BG, job);
  _update();
}

static void _stop(gpointer data)
{
  dt_atomic_set_int(&_s.stop, TRUE);
}

static void _choose(gpointer data)
{
  const gboolean folder = GPOINTER_TO_INT(data);
  GtkFileChooserNative *chooser = gtk_file_chooser_native_new
    (folder ? "Choisir un dossier de presets" : "Choisir des presets Lightroom",
     GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)),
     folder ? GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER : GTK_FILE_CHOOSER_ACTION_OPEN,
     "Choisir", "Annuler");
  gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(chooser), TRUE);
  if(!folder)
  {
    GtkFileFilter *filter = gtk_file_filter_new();
    static const char *const patterns[] = { "*.xmp", "*.XMP", "*.lrtemplate", "*.LRTEMPLATE" };
    for(int i = 0; i < G_N_ELEMENTS(patterns); i++) gtk_file_filter_add_pattern(filter, patterns[i]);
    gtk_file_filter_set_name(filter, "Presets Lightroom");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(chooser), filter);
  }
  dt_app_chooser_begin(chooser);
  GList *paths = NULL;
  if(dt_gui_native_dialog_run(GTK_NATIVE_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT)
  {
    GSList *names = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(chooser));
    for(GSList *l = names; l; l = g_slist_next(l)) paths = g_list_append(paths, l->data);
    g_slist_free(names);
    dt_app_chooser_end(chooser);
  }
  g_object_unref(chooser);
  _start(paths, NULL);
}

static void _example(gpointer data)
{
  static const char *const text =
    "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF"
    " xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description"
    " xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\" crs:PresetType=\"Normal\""
    " crs:Version=\"15.0\" crs:Contrast2012=\"-10\" crs:Highlights2012=\"-30\""
    " crs:Shadows2012=\"+30\" crs:Whites2012=\"0\" crs:Blacks2012=\"+8\" crs:Vibrance=\"+20\""
    " crs:Dehaze=\"+6\" crs:HueAdjustmentGreen=\"+18\" crs:SaturationAdjustmentGreen=\"-25\""
    " crs:LuminanceAdjustmentBlue=\"-12\" crs:HueAdjustmentRed=\"0\""
    " crs:SplitToningShadowHue=\"215\" crs:SplitToningShadowSaturation=\"18\""
    " crs:GrainAmount=\"14\" crs:PostCropVignetteAmount=\"-12\" crs:LensBlurAmount=\"20\""
    " crs:CameraProfile=\"Adobe Color\"><crs:Name><rdf:Alt><rdf:li xml:lang=\"x-default\">"
    "Voyage doux (exemple)</rdf:li></rdf:Alt></crs:Name><crs:ToneCurvePV2012><rdf:Seq>"
    "<rdf:li>0, 14</rdf:li><rdf:li>70, 66</rdf:li><rdf:li>190, 198</rdf:li>"
    "<rdf:li>255, 246</rdf:li></rdf:Seq></crs:ToneCurvePV2012></rdf:Description></rdf:RDF>"
    "</x:xmpmeta>";
  _start(NULL, text);
}

/* ---- the sheet ---- */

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

static GtkWidget *_wrapped(const char *text,
                           const dt_app_text_t kind)
{
  GtkWidget *label = dt_app_text_new(text, kind);
  gtk_label_set_line_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
  gtk_label_set_width_chars(GTK_LABEL(label), 60);
  gtk_label_set_max_width_chars(GTK_LABEL(label), 60);
  return label;
}

static GtkWidget *_build(void)
{
  _s.text = _wrapped("Donne tes fichiers .xmp ou .lrtemplate. Ils sont lus sur ton ordinateur et "
                     "ne sont envoyés nulle part.", DT_APP_TEXT_NORMAL);
  GtkWidget *files = dt_app_primary_button_new("Choisir des fichiers", _choose, GINT_TO_POINTER(FALSE));
  gtk_widget_set_name(files, "app-lr-files");
  GtkWidget *folder = dt_app_button_new("Choisir un dossier", _choose, GINT_TO_POINTER(TRUE));
  gtk_widget_set_name(folder, "app-lr-folder");
  GtkWidget *example = dt_app_button_new("Utiliser un exemple", _example, NULL);
  gtk_widget_set_name(example, "app-lr-example");
  _s.buttons = dt_app_row_new(files, folder, example, NULL);

  _s.busy_text = dt_app_text_new("", DT_APP_TEXT_MUTED);
  GtkWidget *stop = dt_app_button_new("Arrêter", _stop, NULL);
  gtk_widget_set_name(stop, "app-lr-stop");
  _s.busy = dt_app_row_new(_s.busy_text, stop, NULL);

  _s.list_title = dt_app_list_title_new("Importés");
  _s.list = dt_gui_vbox();
  _s.errors = _wrapped("", DT_APP_TEXT_ATTENTION);
  gtk_widget_set_name(_s.errors, "app-lr-errors");
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
  dt_gui_add_class(box, "app-prereglages");
  dt_gui_box_add(box, _s.text, _s.buttons, _s.busy, _s.list_title, _scrolled(_s.list, 260),
                 _scrolled(_s.errors, 110),
                 _wrapped("Où les trouver : dans Lightroom, clic droit sur un preset ou son "
                          "groupe, puis Exporter. Un pack acheté contient déjà ces fichiers, à "
                          "décompresser avant.", DT_APP_TEXT_MUTED));
  gtk_widget_show_all(box);
  gtk_widget_set_no_show_all(box, TRUE);
  return box;
}

static void _opened(gpointer data)
{
  _update();
}

static void _closed(void)
{
  if(_s.running || !_s.said) return;
  g_ptr_array_unref(_s.said);
  _s.said = NULL;
}

/* ---- for the tests ---- */

// prereglages-lire <file or folder>: as if it had been chosen; "prereglages-lire"
// says how it goes
static void _probe(const char *argument,
                   GString *answer)
{
  if(argument[0])
  {
    dt_app_sheet_open("lr", NULL);
    _start(g_list_prepend(NULL, g_strdup(argument)), NULL);
  }
  g_string_append_printf(answer, "{\"running\":%s,\"errors\":[", _s.running ? "true" : "false");
  for(guint i = 0; _s.said && i < _s.said->len; i++)
  {
    if(i) g_string_append_c(answer, ',');
    dt_app_probe_string(answer, g_ptr_array_index(_s.said, i));
  }
  g_string_append(answer, "]}");
}

void dt_app_presets_sheet_register(void)
{
  static const dt_app_sheet_t sheet =
  {
    .id = "lr",
    .title = "Importer des presets Lightroom",
    .build = _build,
    .opened = _opened,
    .closed = _closed,
  };
  static const dt_app_sheet_t report =
  {
    .id = "lr-bilan",
    .title = "Bilan",
    .wide = TRUE,
    .build = _report_build,
    .build_footer = _report_footer,
  };
  dt_app_register_sheet(&sheet);
  dt_app_register_sheet(&report);
  dt_app_probe_connect("prereglages-lire", _probe);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
