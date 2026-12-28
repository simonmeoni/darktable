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

#include "common/datetime.h"
#include "common/image.h"
#include "common/image_cache.h"
#include "common/metadata.h"
#include "common/tags.h"
#include "common/undo.h"
#include "common/utility.h"
#include "control/signal.h"
#include "gui/app/app_format.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/gtk.h"

typedef enum _line_t
{
  _FILE = 0,
  _SIZE,
  _CAMERA,
  _LENS,
  _ISO,
  _EXPOSURE,
  _DATE,
  _ALBUMS,
  _LINES
} _line_t;

static const char *const _names[_LINES] =
  { "Fichier", "Taille", "Appareil", "Objectif", "ISO", "Exposition", "Date", "Albums" };

static GtkWidget *_values[_LINES];

/* ---- the title and the keywords ---- */

#define TITLE "Xmp.dc.title"
#define ALBUMS "albums|"

typedef struct _words_t
{
  char *title, *words; // "mer, plage", in the order of the names
} _words_t;

static struct
{
  GtkWidget *title, *words;
  dt_imgid_t imgid; // the photo they were read for
  _words_t read;
} _f = { .imgid = NO_IMGID };

static void _words_clear(_words_t *w)
{
  g_clear_pointer(&w->title, g_free);
  g_clear_pointer(&w->words, g_free);
}

// the albums are keywords of the library too: with another name here
static char *_read_tags(const dt_imgid_t imgid,
                        const gboolean albums)
{
  GList *tags = NULL;
  dt_tag_get_attached(imgid, &tags, TRUE);
  GString *text = g_string_new(NULL);
  for(const GList *l = tags; l; l = g_list_next(l))
  {
    const char *tag = ((const dt_tag_t *)l->data)->tag;
    if(g_str_has_prefix(tag, ALBUMS) != albums) continue;
    char **parts = g_strsplit(albums ? tag + strlen(ALBUMS) : tag, "|", -1);
    char *name = g_strjoinv(albums ? " / " : "|", parts);
    g_string_append_printf(text, "%s%s", text->len ? ", " : "", name);
    g_free(name);
    g_strfreev(parts);
  }
  dt_tag_free_result(&tags);
  return g_string_free(text, FALSE);
}

static _words_t _read(const dt_imgid_t imgid)
{
  GList *title = dt_metadata_get(imgid, TITLE, NULL);
  _words_t w = { .title = g_strdup(title ? title->data : ""), .words = _read_tags(imgid, FALSE) };
  g_list_free_full(title, g_free);
  return w;
}

static void _write(const dt_imgid_t imgid,
                   const _words_t *w)
{
  dt_metadata_set(imgid, TITLE, w->title, FALSE);
  char **wanted = g_strsplit(w->words, ",", -1);
  for(int i = 0; wanted[i]; i++) g_strstrip(wanted[i]);
  GList *tags = NULL;
  dt_tag_get_attached(imgid, &tags, TRUE);
  for(const GList *l = tags; l; l = g_list_next(l))
  {
    const dt_tag_t *tag = l->data;
    if(!g_str_has_prefix(tag->tag, ALBUMS) && !g_strv_contains((const char *const *)wanted, tag->tag))
      dt_tag_detach(tag->id, imgid, FALSE, FALSE);
  }
  dt_tag_free_result(&tags);
  for(int i = 0; wanted[i]; i++)
  {
    guint id = 0;
    // those are not keywords: the albums have their own panel
    if(!wanted[i][0] || g_str_has_prefix(wanted[i], ALBUMS) || g_str_has_prefix(wanted[i], "darktable|"))
      continue;
    if(dt_tag_new(wanted[i], &id)) dt_tag_attach(id, imgid, FALSE, FALSE);
  }
  g_strfreev(wanted);
  dt_image_synch_xmp(imgid);
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_TAG_CHANGED);
}

// the app has both views undo the steps of the tags, not those of darktable's
// metadata
typedef struct _step_t
{
  dt_imgid_t imgid;
  _words_t other;
} _step_t;

static void _step_pop(gpointer user_data,
                      const dt_undo_type_t type,
                      const dt_undo_data_t data,
                      const dt_undo_action_t action,
                      GList **imgs)
{
  _step_t *step = data;
  _words_t now = _read(step->imgid);
  _write(step->imgid, &step->other);
  _words_clear(&step->other);
  step->other = now;
  *imgs = g_list_prepend(*imgs, GINT_TO_POINTER(step->imgid));
}

static void _step_free(gpointer data)
{
  _step_t *step = data;
  _words_clear(&step->other);
  g_free(step);
}

static void _fill(void)
{
  gtk_entry_set_text(GTK_ENTRY(_f.title), _f.read.title ? _f.read.title : "");
  gtk_entry_set_text(GTK_ENTRY(_f.words), _f.read.words ? _f.read.words : "");
}

static gboolean _typed(void)
{
  return dt_is_valid_imgid(_f.imgid)
         && (g_strcmp0(gtk_entry_get_text(GTK_ENTRY(_f.title)), _f.read.title)
             || g_strcmp0(gtk_entry_get_text(GTK_ENTRY(_f.words)), _f.read.words));
}

static void _keep(void)
{
  if(!_typed()) return;
  _words_t w = { .title = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(_f.title)))),
                 .words = g_strdup(gtk_entry_get_text(GTK_ENTRY(_f.words))) };
  _step_t *step = g_new0(_step_t, 1);
  step->imgid = _f.imgid;
  step->other = _read(_f.imgid);
  _write(_f.imgid, &w);
  _words_clear(&w);
  _words_clear(&_f.read);
  _f.read = _read(_f.imgid);
  _fill();
  if(g_strcmp0(step->other.title, _f.read.title) || g_strcmp0(step->other.words, _f.read.words))
    dt_undo_record(darktable.undo, NULL, DT_UNDO_TAGS, step, _step_pop, _step_free);
  else
    _step_free(step);
  dt_app_refresh();
}

static void _done(GtkEntry *entry,
                  gpointer data)
{
  _keep();
  dt_app_release_focus();
}

static void _left(GtkEventController *controller,
                  gpointer data)
{
  _keep();
}

static gboolean _key(GtkEventControllerKey *controller,
                     const guint keyval,
                     const guint keycode,
                     const GdkModifierType state,
                     gpointer data)
{
  if(keyval != GDK_KEY_Escape) return FALSE;
  _fill();
  dt_app_release_focus();
  return TRUE;
}

static GtkWidget *_entry_new(GtkWidget *pad,
                             const char *label,
                             const char *hint,
                             const char *name)
{
  GtkWidget *entry = gtk_entry_new();
  gtk_widget_set_name(entry, name);
  gtk_entry_set_width_chars(GTK_ENTRY(entry), 1);
  gtk_entry_set_max_length(GTK_ENTRY(entry), 1000);
  gtk_entry_set_placeholder_text(GTK_ENTRY(entry), hint);
  atk_object_set_name(gtk_widget_get_accessible(entry), label);
  g_signal_connect(entry, "activate", G_CALLBACK(_done), NULL);
  dt_gui_connect_key(entry, _key, NULL);
  dt_gui_connect_focus(entry, NULL, _left, NULL);
  dt_gui_box_add(pad, dt_app_text_new(label, DT_APP_TEXT_MUTED), entry);
  return entry;
}

static void _show_words(const dt_imgid_t imgid)
{
  // typed, then another photo was asked for without leaving the field
  const gboolean other = imgid != _f.imgid;
  if(other) _keep();
  else if(_typed()) return;
  _words_clear(&_f.read);
  _f.imgid = imgid;
  _f.read = _read(imgid);
  _fill();
}

/* ---- the panel ---- */

static GtkWidget *_build(void)
{
  GtkWidget *pad = dt_app_pad_new();
  GtkWidget *grid = gtk_grid_new();
  gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
  gtk_grid_set_row_spacing(GTK_GRID(grid), 7);
  for(int i = 0; i < _LINES; i++)
  {
    GtkWidget *name = dt_app_text_new(_names[i], DT_APP_TEXT_MUTED);
    gtk_widget_set_valign(name, GTK_ALIGN_START);
    gtk_widget_set_hexpand(name, FALSE);
    _values[i] = dt_app_text_new("", DT_APP_TEXT_NORMAL);
    // a long file name has no space to break at
    gtk_label_set_line_wrap_mode(GTK_LABEL(_values[i]), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_selectable(GTK_LABEL(_values[i]), TRUE);
    gtk_widget_set_can_focus(_values[i], FALSE);
    gtk_widget_set_hexpand(_values[i], TRUE);
    gtk_grid_attach(GTK_GRID(grid), name, 0, i, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), _values[i], 1, i, 1, 1);
  }
  gtk_widget_set_name(_values[_ALBUMS], "app-infos-albums");
  dt_gui_box_add(pad, grid);
  _f.title = _entry_new(pad, "Titre", "Sans titre", "app-infos-title");
  _f.words = _entry_new(pad, "Mots-clés", "plage, voilier", "app-infos-words");
  return pad;
}

static void _set(const _line_t line,
                 gchar *text)
{
  gtk_label_set_text(GTK_LABEL(_values[line]), text && text[0] ? text : "Inconnu");
  g_free(text);
}

static void _photo_changed(const dt_imgid_t imgid)
{
  const dt_image_t *cached = dt_image_cache_get(imgid, 'r');
  if(!cached) return;
  const dt_image_t image = *cached;
  dt_image_cache_read_release(cached);

  // the size once developed is only known after a first computation
  const int width = image.final_width > 0 ? image.final_width : image.width;
  const int height = image.final_height > 0 ? image.final_height : image.height;

  _set(_FILE, g_strdup(image.filename));
  _set(_SIZE, width > 0 ? g_strdup_printf("%d × %d px", width, height) : NULL);
  // darktable writes "(null)" for a file without a camera
  gchar *camera = g_strstrip(g_strdup(image.camera_makermodel));
  if(strstr(camera, "(null)")) camera[0] = '\0';
  _set(_CAMERA, camera);
  _set(_LENS, g_strdup(image.exif_lens));
  _set(_ISO, image.exif_iso > 0.0f ? g_strdup_printf("%.0f", image.exif_iso) : NULL);

  gchar *exposure = NULL;
  if(image.exif_exposure > 0.0f && image.exif_aperture > 0.0f)
  {
    gchar *speed = dt_util_format_exposure(image.exif_exposure);
    char f[DT_APP_FORMAT_MAX];
    dt_app_format_aperture(f, sizeof(f), image.exif_aperture);
    exposure = g_strdup_printf("%s, %s, %.0f mm", speed, f, image.exif_focal_length);
    g_free(speed);
  }
  _set(_EXPOSURE, exposure);

  GTimeZone *utc = g_time_zone_new_utc();
  GDateTime *taken = dt_datetime_img_to_gdatetime(&image, utc);
  _set(_DATE, taken ? g_date_time_format(taken, "%d/%m/%Y %H:%M") : NULL);
  if(taken) g_date_time_unref(taken);
  g_time_zone_unref(utc);

  char *albums = _read_tags(imgid, TRUE);
  _set(_ALBUMS, albums[0] ? g_strdup(albums) : g_strdup("Aucun"));
  g_free(albums);
  _show_words(imgid);
}

static void _describe(GString *json)
{
  g_string_append(json, "\"camera\":");
  dt_app_probe_string(json, _values[_CAMERA]
                            ? gtk_label_get_text(GTK_LABEL(_values[_CAMERA])) : "");
}

void dt_app_infos_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "infos",
    .title = "Infos",
    .tooltip = "Infos",
    .icon = DT_APP_ICON_INFO,
    .place = DT_APP_RIGHT_END,
    .build = _build,
    .photo_changed = _photo_changed,
    .describe = _describe,
  };
  dt_app_register_tool(&tool);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
