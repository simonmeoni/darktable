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

#include "gui/app/export/export.h"
#include "gui/app/albums/albums_model.h"
#include "gui/app/albums/albums_names.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/export/export_icc.h"
#include "gui/app/export/export_job.h"
#include "gui/app/export/export_paper.h"
#include "gui/app/export/export_proof.h"
#include "gui/app/export/print.h"
#include "gui/app/importer/importer_copy.h"
#include "gui/app/importer/importer_names.h"
#include "gui/app/versions/versions_paste.h"
#include "common/image_cache.h"
#include "control/conf.h"
#include "control/control.h"
#include "control/jobs.h"
#include "develop/develop.h"

/* what is remembered of the sheet: the paper only. The rest of a preset is
   always that of the table, so that "Exporter en Web" of an album can never
   let out a place because of a choice made another day. */

static const char *const _presets[] = { "Tirage", "Web", "Archive" };
static const char *const _patterns[] = { "{nom}_tirage", "{nom}_web", "{nom}_archive" };
static const char *const _formats[] = { "TIFF 16 bits", "JPEG, qualité 95", "JPEG, qualité 85", "PNG" };

enum { SIZE_30, SIZE_40, SIZE_WEB, SIZE_ORIGINAL, SIZE_OTHER, SIZES };
static const char *const _sizes[] = { "30 × 20 cm à 300 dpi", "40 × 27 cm à 300 dpi",
                                      "2048 px, grand côté", "Taille d’origine", "Autre taille…" };

enum { COLOR_SRGB, COLOR_ADOBE, COLOR_PROPHOTO, COLOR_PAPER, COLORS };
static const char *const _colors[] = { "sRGB", "Adobe RGB", "ProPhoto RVB", "Profil du papier (ICC)" };
static const char *const _sharpenings[] = { "Aucune", "Écran", "Papier mat", "Papier brillant" };
static const char *const _borders[] = { "Sans marge", "1 cm", "2 cm" };
static const char *const _metadata[] = { "Titre et auteur seulement", "Tout", "Aucune" };

typedef struct _photo_t
{
  int width, height;
} _photo_t;

static struct
{
  dt_app_export_preset_t preset;
  dt_app_export_settings_t settings;
  int size, color;
  guint album;         // 0: chosen photos
  char *what;          // name of the album
  GList *photos;       // ids, as they are when the sheet opens
  _photo_t *sizes;
  int n;
  int asked;           // counts the sizes that are asked
  char *first;         // file name of the first one
  char *folder;        // path; NULL when what is written cannot be one
  gboolean setting;    // the widgets are being filled, nobody chose
  GtkWidget *presets, *format, *size_list, *size_entry, *color_list, *icc, *icc_text, *icc_problem, *sharpen,
    *border_field, *border, *proof, *gamut, *proof_note, *print, *metadata_field, *metadata, *xmp,
    *pattern, *folder_entry, *number, *example, *problem, *go;
} _s;

/* ---- presets ---- */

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

static void _set_size(dt_app_export_size_t *size,
                      const int kind)
{
  size->dpi = 300;
  switch(kind)
  {
    case SIZE_30:
      size->unit = DT_APP_EXPORT_CM;
      size->width = 30.0;
      size->height = 20.0;
      break;
    case SIZE_40:
      size->unit = DT_APP_EXPORT_CM;
      size->width = 40.0;
      size->height = 27.0;
      break;
    case SIZE_WEB:
      size->unit = DT_APP_EXPORT_PIXELS;
      size->pixels = 2048;
      break;
    default:
      size->unit = DT_APP_EXPORT_ORIGINAL;
  }
}

static void _set_color(dt_app_export_settings_t *s,
                       const int color)
{
  static const dt_colorspaces_color_profile_type_t types[] =
    { DT_COLORSPACE_SRGB, DT_COLORSPACE_ADOBERGB, DT_COLORSPACE_PROPHOTO_RGB, DT_COLORSPACE_FILE };
  s->profile = types[color];
  g_clear_pointer(&s->icc, g_free);
  if(color == COLOR_PAPER) s->icc = dt_conf_get_string(DT_APP_EXPORT_PAPER_ICC);
}

// the profile of the paper is used once there is one
static int _paper_color(void)
{
  char *name = dt_conf_get_string(DT_APP_EXPORT_PAPER_ICC);
  const gboolean there = dt_app_export_icc_text(name) != NULL;
  g_free(name);
  return there ? COLOR_PAPER : COLOR_ADOBE;
}

// the table of DESIGN.md
static void _set_preset(dt_app_export_settings_t *s,
                        const dt_app_export_preset_t preset,
                        int *size,
                        int *color)
{
  dt_app_export_settings_clear(s);
  memset(s, 0, sizeof(*s));
  static const int sizes[] = { SIZE_30, SIZE_WEB, SIZE_ORIGINAL };
  *size = sizes[preset];
  *color = preset == DT_APP_EXPORT_PRINT ? _paper_color()
    : preset == DT_APP_EXPORT_WEB ? COLOR_SRGB : COLOR_PROPHOTO;
  s->format = preset == DT_APP_EXPORT_WEB ? DT_APP_EXPORT_JPEG85 : DT_APP_EXPORT_TIFF16;
  _set_size(&s->size, *size);
  _set_color(s, *color);
  s->sharpen = preset == DT_APP_EXPORT_WEB ? DT_APP_EXPORT_SHARPEN_SCREEN
    : preset == DT_APP_EXPORT_ARCHIVE ? DT_APP_EXPORT_SHARPEN_NONE
    : dt_conf_get_bool(DT_APP_EXPORT_PAPER_GLOSSY) ? DT_APP_EXPORT_SHARPEN_GLOSSY
    : DT_APP_EXPORT_SHARPEN_MATTE;
  s->metadata = preset == DT_APP_EXPORT_WEB ? DT_APP_EXPORT_METADATA_TITLE
    : preset == DT_APP_EXPORT_ARCHIVE ? DT_APP_EXPORT_METADATA_ALL : DT_APP_EXPORT_METADATA_NO_PLACE;
  s->xmp = preset == DT_APP_EXPORT_ARCHIVE;
  s->pattern = g_strdup(_patterns[preset]);
}

const char *dt_app_export_preset_name(const dt_app_export_preset_t preset)
{
  return _presets[preset];
}

char *dt_app_export_preset_note(const dt_app_export_preset_t preset)
{
  static const char *const notes[] = { "TIFF 16 bits, 30 × 20 cm", "JPEG, 2048 px",
                                       "TIFF, taille d’origine" };
  return g_strdup(notes[preset]);
}

// that of an album, or of a preset for chosen photos
static char *_folder_for(const guint album,
                         const dt_app_export_preset_t preset)
{
  char *name = album ? dt_app_album_export_folder(album) : g_strdup(_presets[preset]);
  char *path = g_build_filename(_pictures(), "Exports", name, NULL);
  g_free(name);
  return path;
}

void dt_app_export_album(const guint album,
                         const dt_app_export_preset_t preset)
{
  if(dt_app_paste_refuses()) return;
  dt_app_album_t *a = dt_app_album_get(album);
  if(!a) return;
  GList *photos = dt_app_album_photos(album);
  if(!photos)
  {
    char *text = g_strdup_printf("L’album « %s » est vide : rien à exporter.",
                                 dt_app_album_title(a->tag));
    dt_app_toast(text);
    g_free(text);
  }
  else
  {
    dt_app_export_settings_t settings = { 0 };
    int size, color;
    _set_preset(&settings, preset, &size, &color);
    char *folder = _folder_for(album, preset);
    dt_app_export_start(photos, dt_app_album_title(a->tag), folder, &settings);
    g_free(folder);
    dt_app_export_settings_clear(&settings);
  }
  g_list_free(photos);
  dt_app_album_free(a);
}

void dt_app_export_open_album(const guint album)
{
  dt_app_sheet_open("exporter", GUINT_TO_POINTER(album));
}

/* ---- the sheet: what it says ---- */

static void _show_text(GtkWidget *label,
                       const char *text)
{
  gtk_label_set_text(GTK_LABEL(label), text ? text : "");
  gtk_widget_set_visible(label, text != NULL);
}

static void _update(void)
{
  if(_s.setting) return;
  const dt_app_export_settings_t *s = &_s.settings;
  dt_app_export_size_t size = s->size;
  const gboolean size_ok = _s.size != SIZE_OTHER
    || dt_app_export_size_parse(gtk_entry_get_text(GTK_ENTRY(_s.size_entry)), &size);
  // a border as large as the paper leaves nothing to print
  const gboolean border_ok = size.unit != DT_APP_EXPORT_CM
                             || 2.0 * size.border < 0.8 * MIN(size.width, size.height);
  const char *problem = !_s.n ? (_s.album ? "Cet album est vide." : "Aucune photo n’est choisie.")
    : !size_ok ? "Écris une taille comme « 60 × 40 cm à 240 dpi » ou « 3000 px »."
    : !border_ok ? "La marge est trop grande pour ce papier."
    : !_s.folder ? "Ce dossier ne peut pas être utilisé." : NULL;
  _show_text(_s.problem, problem);
  gtk_widget_set_sensitive(_s.go, !problem);
  gtk_widget_set_visible(_s.example, !problem);
  if(problem) return;
  dt_app_export_focus(_s.go);

  uint64_t weight = 0;
  for(int i = 0; i < _s.n; i++)
    weight += dt_app_export_weight(&size, s->format, _s.sizes[i].width, _s.sizes[i].height);
  char *name = dt_app_export_file_name(s->pattern, _s.first, s->number ? 1 : 0, _s.n);
  char *heavy = dt_app_copy_size_text(weight);
  char *text = g_strdup_printf("Exemple : %s%s · environ %s en tout.\n"
                               "Si le nom existe déjà, l’app ajoute un numéro.",
                               name, dt_app_export_ending(s->format), heavy);
  _show_text(_s.example, text);
  g_free(text);
  g_free(heavy);
  g_free(name);
}

static void _set_folder(char *path)
{
  g_free(_s.folder);
  _s.folder = path;
  char *text = dt_app_import_folder_text(path, _pictures());
  // the text is only written: _s.folder is already the right one
  const gboolean before = _s.setting;
  _s.setting = TRUE;
  gtk_entry_set_text(GTK_ENTRY(_s.folder_entry), text);
  _s.setting = before;
  g_free(text);
}

static void _show_proof(void)
{
  const gboolean print = _s.preset == DT_APP_EXPORT_PRINT;
  const dt_app_export_proof_t proof = dt_app_export_proof();
  const gboolean possible = dt_app_view() == DT_APP_PHOTO && _s.color == COLOR_PAPER;
  gtk_widget_set_visible(_s.proof, print);
  gtk_widget_set_visible(_s.gamut, print);
  // what is on can always be taken off
  gtk_widget_set_sensitive(_s.proof, possible || proof != DT_APP_EXPORT_PROOF_NONE);
  gtk_widget_set_sensitive(_s.gamut, possible || proof == DT_APP_EXPORT_PROOF_GAMUT);
  dt_app_check_set(_s.proof, proof != DT_APP_EXPORT_PROOF_NONE);
  dt_app_check_set(_s.gamut, proof == DT_APP_EXPORT_PROOF_GAMUT);
  _show_text(_s.proof_note, !print ? NULL
             : dt_app_view() != DT_APP_PHOTO ? "L’épreuve se voit sur une photo ouverte."
             : _s.color != COLOR_PAPER ? "L’épreuve demande le profil ICC du papier."
             : "L’épreuve ne vaut que sur un écran calibré. Elle reste jusqu’à ce que tu l’enlèves ici.");
}

// one photo at a time, and the button says why it cannot be used
static void _show_print(void)
{
  const dt_app_print_state_t state = dt_app_print_state();
  gtk_widget_set_visible(_s.print, _s.preset == DT_APP_EXPORT_PRINT
                                   && state != DT_APP_PRINT_IMPOSSIBLE);
  gtk_widget_set_sensitive(_s.print, state == DT_APP_PRINT_READY && _s.n == 1);
  gtk_label_set_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(_s.print))),
                     state == DT_APP_PRINT_SEARCHING ? "Imprimer : recherche des imprimantes…"
                     : state == DT_APP_PRINT_NO_PRINTER ? "Imprimer : aucune imprimante trouvée"
                     : _s.n > 1 ? "Imprimer : une photo à la fois" : "Imprimer…");
}

// what depends on another choice
static void _show_parts(void)
{
  const dt_app_export_settings_t *s = &_s.settings;
  _show_proof();
  _show_print();
  gtk_widget_set_visible(_s.size_entry, _s.size == SIZE_OTHER);
  gtk_widget_set_visible(_s.icc, _s.color == COLOR_PAPER);
  _show_text(_s.icc_text, _s.color == COLOR_PAPER ? dt_app_export_icc_text(s->icc) : NULL);
  gtk_widget_set_visible(_s.border_field, _s.preset == DT_APP_EXPORT_PRINT);
  gtk_widget_set_visible(_s.metadata_field, _s.preset == DT_APP_EXPORT_WEB);
  gtk_widget_set_visible(_s.xmp, _s.preset == DT_APP_EXPORT_ARCHIVE);
  gtk_widget_set_visible(_s.number, _s.album != 0);
}

static void _fill(void)
{
  _s.setting = TRUE;
  const dt_app_export_settings_t *s = &_s.settings;
  dt_app_choice_set(_s.presets, _s.preset);
  dt_app_list_set(_s.format, s->format);
  dt_app_list_set(_s.size_list, _s.size);
  dt_app_list_set(_s.color_list, _s.color);
  dt_app_list_set(_s.sharpen, s->sharpen);
  dt_app_list_set(_s.border, 0);
  dt_app_list_set(_s.metadata, 0);
  dt_app_check_set(_s.xmp, s->xmp);
  dt_app_check_set(_s.number, s->number);
  gtk_entry_set_text(GTK_ENTRY(_s.pattern), s->pattern);
  _show_text(_s.icc_problem, NULL);
  _show_parts();
  _s.setting = FALSE;
  _update();
}

/* ---- the sheet: what is chosen in it ---- */

static void _preset_chosen(const int index,
                           gpointer data)
{
  const gboolean number = _s.settings.number;
  _s.preset = index;
  _set_preset(&_s.settings, index, &_s.size, &_s.color);
  _s.settings.number = number;
  if(!_s.album) _set_folder(_folder_for(0, index));
  _fill();
}

static void _format_chosen(const int index,
                           gpointer data)
{
  _s.settings.format = index;
  _update();
}

static void _size_chosen(const int index,
                         gpointer data)
{
  _s.size = index;
  if(index != SIZE_OTHER) _set_size(&_s.settings.size, index);
  _show_parts();
  _update();
  if(index == SIZE_OTHER) gtk_widget_grab_focus(_s.size_entry);
}

static void _color_chosen(const int index,
                          gpointer data)
{
  // without a profile the choice means nothing yet
  if(index == COLOR_PAPER && _paper_color() != COLOR_PAPER
     && !dt_app_export_paper_choose_icc(_s.icc_problem))
  {
    dt_app_list_set(_s.color_list, _s.color);
    return;
  }
  _s.color = index;
  _show_text(_s.icc_problem, NULL);
  _set_color(&_s.settings, index);
  _show_parts();
  _update();
}

static void _icc_change(gpointer data)
{
  if(!dt_app_export_paper_choose_icc(_s.icc_problem)) return;
  _set_color(&_s.settings, COLOR_PAPER);
  dt_app_export_proof_set(dt_app_export_proof(), _s.settings.icc);
  _show_parts();
}

static void _sharpen_chosen(const int index,
                            gpointer data)
{
  _s.settings.sharpen = index;
  if(index == DT_APP_EXPORT_SHARPEN_MATTE || index == DT_APP_EXPORT_SHARPEN_GLOSSY)
    dt_conf_set_bool(DT_APP_EXPORT_PAPER_GLOSSY, index == DT_APP_EXPORT_SHARPEN_GLOSSY);
}

static void _border_chosen(const int index,
                           gpointer data)
{
  _s.settings.size.border = index;
  _update();
}

static void _set_proof(const dt_app_export_proof_t proof)
{
  dt_app_export_proof_set(proof, _s.settings.icc);
  _show_proof();
}

static void _proof_toggled(const int checked,
                           gpointer data)
{
  _set_proof(checked ? DT_APP_EXPORT_PROOF_PAPER : DT_APP_EXPORT_PROOF_NONE);
}

static void _gamut_toggled(const int checked,
                           gpointer data)
{
  _set_proof(checked ? DT_APP_EXPORT_PROOF_GAMUT : DT_APP_EXPORT_PROOF_PAPER);
}

static void _print_clicked(gpointer data)
{
  if(_s.n == 1) dt_app_print_open(GPOINTER_TO_INT(_s.photos->data));
}

static void _metadata_chosen(const int index,
                             gpointer data)
{
  static const dt_app_export_metadata_t kinds[] =
    { DT_APP_EXPORT_METADATA_TITLE, DT_APP_EXPORT_METADATA_NO_PLACE, DT_APP_EXPORT_METADATA_NONE };
  _s.settings.metadata = kinds[index];
}

static void _xmp_toggled(const int checked,
                         gpointer data)
{
  _s.settings.xmp = checked;
}

static void _number_toggled(const int checked,
                            gpointer data)
{
  _s.settings.number = checked;
  _update();
}

static void _pattern_edited(GtkEditable *entry,
                            gpointer data)
{
  if(_s.setting) return;
  g_free(_s.settings.pattern);
  _s.settings.pattern = g_strdup(gtk_entry_get_text(GTK_ENTRY(entry)));
  _update();
}

static void _folder_edited(GtkEditable *entry,
                           gpointer data)
{
  if(_s.setting) return;
  g_free(_s.folder);
  _s.folder = dt_app_import_folder_path(gtk_entry_get_text(GTK_ENTRY(entry)), _pictures());
  _update();
}

static void _size_edited(GtkEditable *entry,
                         gpointer data)
{
  _update();
}

static void _folder_browse(gpointer data)
{
  GtkFileChooserNative *chooser = gtk_file_chooser_native_new
    ("Exporter dans…", GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)),
     GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "Choisir", "Annuler");
  gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(chooser), _pictures());
  char *path = NULL;
  if(dt_gui_native_dialog_run(GTK_NATIVE_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT)
    path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));
  g_object_unref(chooser);
  if(!path) return;
  _set_folder(path);
  _update();
}

static void _cancel(gpointer data)
{
  dt_app_sheet_close();
}

static void _go(gpointer data)
{
  if(_s.size == SIZE_OTHER
     && !dt_app_export_size_parse(gtk_entry_get_text(GTK_ENTRY(_s.size_entry)), &_s.settings.size))
    return;
  if(!_s.folder || !_s.photos || dt_app_paste_refuses()) return;
  dt_app_export_start(_s.photos, _s.what, _s.folder, &_s.settings);
  dt_app_sheet_close();
}

/* ---- the sheet: built once ---- */

static GtkWidget *_named(GtkWidget *widget,
                         const char *name)
{
  gtk_widget_set_name(widget, name);
  gtk_widget_set_hexpand(widget, TRUE);
  return widget;
}

static GtkWidget *_field_new(const char *label,
                             GtkWidget *widget)
{
  GtkWidget *field = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  dt_gui_box_add(field, dt_app_text_new(label, DT_APP_TEXT_MUTED), widget);
  return field;
}

static GtkWidget *_entry_new(const char *name,
                             GCallback edited)
{
  GtkWidget *entry = _named(gtk_entry_new(), name);
  gtk_entry_set_width_chars(GTK_ENTRY(entry), 8);
  g_signal_connect_data(entry, "changed", edited, NULL, NULL, 0);
  dt_app_export_entry_keys(entry, &_s.go);
  return entry;
}

static GtkWidget *_wrapped_new(const char *name,
                               const dt_app_text_t kind)
{
  // a width: the sheet would ask for the height it has with one word a line
  GtkWidget *label = _named(dt_app_text_new("", kind), name);
  gtk_label_set_line_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
  gtk_label_set_width_chars(GTK_LABEL(label), 44);
  gtk_label_set_max_width_chars(GTK_LABEL(label), 44);
  return label;
}

static GtkWidget *_list_new(const char *const *labels,
                            const int n,
                            dt_app_choice_t chosen,
                            const char *name)
{
  return _named(dt_app_list_new(labels, n, 0, chosen, NULL), name);
}

static GtkWidget *_build(void)
{
  _s.setting = TRUE; // until _opened(): nothing to update yet
  _s.presets = _named(dt_app_segmented_new(_presets, G_N_ELEMENTS(_presets), 0, _preset_chosen, NULL),
                      "app-exporter-presets");
  _s.format = _list_new(_formats, G_N_ELEMENTS(_formats), _format_chosen, "app-exporter-format");
  _s.size_list = _list_new(_sizes, SIZES, _size_chosen, "app-exporter-size");
  _s.size_entry = _entry_new("app-exporter-size-text", G_CALLBACK(_size_edited));
  gtk_entry_set_text(GTK_ENTRY(_s.size_entry), "60 × 40 cm à 300 dpi");
  _s.color_list = _list_new(_colors, COLORS, _color_chosen, "app-exporter-color");
  _s.icc_text = _wrapped_new("app-exporter-icc-text", DT_APP_TEXT_MUTED);
  _s.icc_problem = _wrapped_new("app-exporter-icc-problem", DT_APP_TEXT_ATTENTION);
  _s.icc = _named(dt_app_button_new("Changer de profil…", _icc_change, NULL), "app-exporter-icc");
  gtk_widget_set_hexpand(_s.icc, FALSE);
  gtk_widget_set_halign(_s.icc, GTK_ALIGN_START);
  _s.sharpen = _list_new(_sharpenings, G_N_ELEMENTS(_sharpenings), _sharpen_chosen,
                         "app-exporter-sharpen");
  GtkWidget *left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  dt_gui_box_add(left, _field_new("Format", _s.format), _field_new("Taille", _s.size_list),
                 _s.size_entry, _field_new("Couleur", _s.color_list), _s.icc_problem,
                 _s.icc_text, _s.icc,
                 _field_new("Netteté de sortie", _s.sharpen));

  _s.border = _list_new(_borders, G_N_ELEMENTS(_borders), _border_chosen, "app-exporter-border");
  _s.border_field = _field_new("Marges", _s.border);
  _s.proof = _named(dt_app_check_new("Épreuve à l’écran : simuler le papier", FALSE, _proof_toggled,
                                     NULL), "app-exporter-proof");
  _s.gamut = _named(dt_app_check_new("Signaler les couleurs non imprimables", FALSE, _gamut_toggled,
                                     NULL), "app-exporter-gamut");
  _s.proof_note = _wrapped_new("app-exporter-proof-note", DT_APP_TEXT_MUTED);
  _s.print = _named(dt_app_button_new("Imprimer…", _print_clicked, NULL), "app-exporter-print");
  gtk_widget_set_hexpand(_s.print, FALSE);
  gtk_widget_set_halign(_s.print, GTK_ALIGN_START);
  _s.metadata = _list_new(_metadata, G_N_ELEMENTS(_metadata), _metadata_chosen,
                          "app-exporter-metadata");
  _s.metadata_field = _field_new("Métadonnées", _s.metadata);
  GtkWidget *place = _wrapped_new("app-exporter-place", DT_APP_TEXT_MUTED);
  gtk_label_set_text(GTK_LABEL(place), "Le lieu de prise de vue est retiré.");
  dt_gui_box_add(_s.metadata_field, place);
  _s.xmp = _named(dt_app_check_new("Joindre les réglages (.xmp)", TRUE, _xmp_toggled, NULL),
                  "app-exporter-xmp");
  _s.pattern = _entry_new("app-exporter-name", G_CALLBACK(_pattern_edited));
  _s.folder_entry = _entry_new("app-exporter-folder", G_CALLBACK(_folder_edited));
  GtkWidget *browse = _named(dt_app_button_new("Choisir…", _folder_browse, NULL),
                             "app-exporter-browse");
  gtk_widget_set_hexpand(browse, FALSE);
  _s.number = _named(dt_app_check_new("Numéroter selon l’ordre de l’album", FALSE, _number_toggled,
                                      NULL), "app-exporter-number");
  _s.example = _wrapped_new("app-exporter-example", DT_APP_TEXT_MUTED);
  _s.problem = _wrapped_new("app-exporter-problem", DT_APP_TEXT_ATTENTION);
  GtkWidget *right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  dt_gui_box_add(right, _s.border_field, _s.proof, _s.gamut, _s.proof_note, _s.metadata_field,
                 _s.xmp, _field_new("Nom des fichiers", _s.pattern),
                 _field_new("Dossier", dt_app_row_new(_s.folder_entry, browse, NULL)), _s.number,
                 _s.example, _s.problem, _s.print);

  GtkWidget *columns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 22);
  gtk_box_set_homogeneous(GTK_BOX(columns), TRUE);
  dt_gui_box_add(columns, left, right);
  GtkWidget *all = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
  dt_gui_add_class(all, "app-exporter");
  dt_gui_box_add(all, _s.presets, columns);
  // the frame shows everything once: these come and go
  gtk_widget_show_all(all);
  GtkWidget *const parts[] = { _s.size_entry, _s.icc_problem, _s.icc_text, _s.icc, _s.border_field,
                               _s.proof, _s.gamut, _s.proof_note, _s.metadata_field, _s.xmp,
                               _s.number, _s.example, _s.problem, _s.print };
  for(int i = 0; i < G_N_ELEMENTS(parts); i++) gtk_widget_set_no_show_all(parts[i], TRUE);
  return all;
}

static GtkWidget *_build_footer(void)
{
  _s.go = dt_app_primary_button_new("Exporter", _go, NULL);
  gtk_widget_set_name(_s.go, "app-exporter-go");
  GtkWidget *cancel = dt_app_button_new("Annuler", _cancel, NULL);
  gtk_widget_set_name(cancel, "app-exporter-cancel");
  return dt_app_row_new(cancel, _s.go, NULL);
}

static void _read_photos(void)
{
  _s.n = g_list_length(_s.photos);
  _s.sizes = g_new0(_photo_t, MAX(_s.n, 1));
  int i = 0;
  for(const GList *l = _s.photos; l; l = g_list_next(l), i++)
  {
    const dt_image_t *image = dt_image_cache_get(GPOINTER_TO_INT(l->data), 'r');
    if(!image) continue;
    // cropped if it was already computed, else as the camera made it: enough for
    // a weight, that is only told
    _s.sizes[i].width = image->final_width > 0 ? image->final_width : image->width;
    _s.sizes[i].height = image->final_height > 0 ? image->final_height : image->height;
    if(!i) _s.first = g_strdup(image->filename);
    dt_image_cache_read_release(image);
  }
  if(!_s.first) _s.first = g_strdup("Photo");
}

// of one photo the weight is told as it will be: it may be open, and its size
// not be the one that darktable remembers
typedef struct _measure_t
{
  dt_imgid_t imgid;
  int number, width, height;
} _measure_t;

static gboolean _measured(gpointer data)
{
  const _measure_t *m = data;
  if(m->number != _s.asked || !_s.sizes || m->width <= 0 || m->height <= 0) return G_SOURCE_REMOVE;
  _s.sizes[0].width = m->width;
  _s.sizes[0].height = m->height;
  _update();
  return G_SOURCE_REMOVE;
}

static int32_t _measure_work(dt_job_t *job)
{
  _measure_t *m = g_memdup(dt_control_job_get_params(job), sizeof(_measure_t));
  dt_app_export_photo_size(m->imgid, &m->width, &m->height);
  g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, _measured, m, g_free);
  return 0;
}

static void _measure(void)
{
  _s.asked++;
  if(_s.n != 1) return;
  if(dt_view_get_current() == DT_VIEW_DARKROOM) dt_dev_write_history(darktable.develop);
  _measure_t *m = g_new0(_measure_t, 1);
  m->imgid = GPOINTER_TO_INT(_s.photos->data);
  m->number = _s.asked;
  dt_job_t *job = dt_control_job_create(_measure_work, "app export size");
  dt_control_job_set_params(job, m, g_free);
  dt_control_add_job(DT_JOB_QUEUE_SYSTEM_BG, job);
}

static void _forget(void)
{
  g_clear_pointer(&_s.photos, g_list_free);
  g_clear_pointer(&_s.sizes, g_free);
  g_clear_pointer(&_s.first, g_free);
  g_clear_pointer(&_s.what, g_free);
  g_clear_pointer(&_s.folder, g_free);
}

static void _opened(gpointer data)
{
  _forget();
  _s.album = GPOINTER_TO_UINT(data);
  dt_app_album_t *album = _s.album ? dt_app_album_get(_s.album) : NULL;
  if(!album) _s.album = 0;
  _s.photos = album ? dt_app_album_photos(_s.album)
                    : dt_app_without_versions(dt_app_photos());
  if(album) _s.what = g_strdup(dt_app_album_title(album->tag));
  dt_app_album_free(album);
  _read_photos();

  char *count = _s.n == 1 ? g_strdup("1 photo") : g_strdup_printf("%d photos", _s.n);
  char *title = _s.what ? g_strdup_printf("Exporter l’album « %s » (%s)", _s.what, count)
    : _s.n ? g_strdup_printf("Exporter %s", count) : g_strdup("Exporter");
  dt_app_sheet_set_title("exporter", title);
  g_free(title);
  g_free(count);

  _s.preset = DT_APP_EXPORT_PRINT;
  _set_preset(&_s.settings, _s.preset, &_s.size, &_s.color);
  _set_folder(_folder_for(_s.album, _s.preset));
  _fill();
  dt_app_print_look(_show_print);
  _measure();
}

/* ---- for the tests ---- */

// "export": the state; "export album <id> <preset>": as the menu of the album
static void _probe(const char *argument,
                   GString *answer)
{
  char **words = g_strsplit(argument, " ", -1);
  if(g_strv_length(words) == 3 && !strcmp(words[0], "album"))
    dt_app_export_album(atoi(words[1]), CLAMP(atoi(words[2]), 0, DT_APP_EXPORT_PRESETS - 1));
  g_strfreev(words);
  g_string_append_c(answer, '{');
  dt_app_export_describe(answer);
  g_string_append_c(answer, '}');
}

void dt_app_export_register(void)
{
  static const dt_app_sheet_t sheet =
  {
    .id = "exporter",
    .title = "Exporter",
    .wide = TRUE,
    .build = _build,
    .build_footer = _build_footer,
    .opened = _opened,
  };
  dt_app_register_sheet(&sheet);
  dt_app_probe_connect("export", _probe);
  dt_app_export_clean_later();
  dt_app_print_register();
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
