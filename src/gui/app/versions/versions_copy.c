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

#include "gui/app/versions/versions_copy.h"
#include "common/undo.h"
#include "control/jobs.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_probe.h"
#include "gui/app/reglages/reglages_panel.h"
#include "gui/app/versions/versions_calc.h"
#include "gui/app/versions/versions_paste.h"
#include "gui/app/versions/versions_session.h"

static struct
{
  // of the sheet
  dt_app_photo_settings_t from;
  guint32 masked;
  GtkWidget *checks[DT_APP_GROUPS], *skipped, *copy;
  gboolean chosen[DT_APP_GROUPS];
  GtkWidget *negative_check;
  gboolean negative;
  guint reading;    // the message, 0 when no photo is being read
  // what was copied
  dt_app_copied_t copied;
  gboolean any;
  // waiting for the photo view
  guint wait_id;
  int waited;
} _c;

gboolean dt_app_can_paste(void)
{
  return _c.any;
}

/* ---- the sheet ---- */

// a section with a mask stays out: without the mask it would be on the whole
// photo, and a mask belongs to its photo
static guint32 _group_parts(const dt_app_group_t group)
{
  const guint32 parts = dt_app_group_parts(group);
  return parts & _c.masked ? 0 : parts;
}

static void _follow(void)
{
  gboolean any = _c.negative;
  for(int g = 0; g < DT_APP_GROUPS; g++) any |= _c.chosen[g];
  gtk_widget_set_sensitive(_c.copy, any);
}

static void _toggled(const int index,
                     gpointer data)
{
  _c.chosen[GPOINTER_TO_INT(data)] = index;
  _follow();
}

static void _toggled_negative(const int index,
                              gpointer data)
{
  _c.negative = index;
  _follow();
}

static GtkWidget *_build(void)
{
  GtkWidget *pad = dt_app_pad_new();
  dt_gui_add_class(pad, "app-versions-copy");
  GtkWidget *never = dt_app_text_new("Le cadre, la retouche et les masques ne sont jamais copiés.",
                                     DT_APP_TEXT_MUTED);
  // the sheet is as high as its text would be on the narrowest line
  gtk_label_set_width_chars(GTK_LABEL(never), 52);
  dt_gui_box_add(pad, never);
  _c.negative_check = dt_app_check_new("Négatif", FALSE, _toggled_negative, NULL);
  gtk_widget_set_name(_c.negative_check, "app-copier-negatif");
  gtk_widget_set_no_show_all(_c.negative_check, TRUE);
  dt_gui_box_add(pad, _c.negative_check);
  for(int g = 0; g < DT_APP_GROUPS; g++)
  {
    _c.checks[g] = dt_app_check_new(dt_app_copy_group_title(g), FALSE, _toggled,
                                    GINT_TO_POINTER(g));
    char *name = g_strdup_printf("app-copier-%d", g);
    gtk_widget_set_name(_c.checks[g], name);
    g_free(name);
    dt_gui_box_add(pad, _c.checks[g]);
  }
  _c.skipped = dt_app_text_new("", DT_APP_TEXT_MUTED);
  gtk_label_set_width_chars(GTK_LABEL(_c.skipped), 52);
  gtk_widget_set_name(_c.skipped, "app-copier-laisses");
  gtk_widget_set_no_show_all(_c.skipped, TRUE);
  dt_gui_box_add(pad, _c.skipped);
  return pad;
}

static void _cancel(gpointer data)
{
  dt_app_sheet_close();
}

static void _copy_now(gpointer data)
{
  _c.copied.s = _c.from.s;
  _c.copied.camera = _c.from.camera;
  _c.copied.parts = 0;
  for(int g = 0; g < DT_APP_GROUPS; g++)
    if(_c.chosen[g]) _c.copied.parts |= _group_parts(g);
  _c.copied.negative = _c.from.negative;
  if(_c.negative) _c.copied.parts |= DT_APP_NEGATIVE_BIT;
  _c.any = TRUE;
  dt_app_sheet_close();
  dt_app_toast("Réglages copiés, sans cadre, retouche ni masques");
  // the buttons "Coller" wake up
  dt_app_photo_changed();
}

static GtkWidget *_build_footer(void)
{
  GtkWidget *cancel = dt_app_button_new("Annuler", _cancel, NULL);
  gtk_widget_set_name(cancel, "app-copier-annuler");
  _c.copy = dt_app_primary_button_new("Copier", _copy_now, NULL);
  gtk_widget_set_name(_c.copy, "app-copier-copier");
  return dt_app_row_new(cancel, _c.copy, NULL);
}

// "Avec un masque, non copié : Effets, Détail"
static void _add_names(GString *text,
                       const char *what,
                       const guint32 parts)
{
  const char *sep = what;
  for(int g = 0; g < DT_APP_GROUPS; g++)
  {
    if(!(parts & dt_app_group_parts(g))) continue;
    if(sep == what && text->len) g_string_append_c(text, '\n');
    g_string_append(text, sep);
    g_string_append(text, dt_app_copy_group_title(g));
    sep = ", ";
  }
}

static void _opened(gpointer data)
{
  guint32 elsewhere = 0;
  for(int part = 0; part < DT_APP_PARTS; part++)
    if(_c.from.elsewhere[part]) elsewhere |= DT_APP_PART_BIT(part);
  for(int g = 0; g < DT_APP_GROUPS; g++)
  {
    const gboolean can = _group_parts(g) != 0;
    _c.chosen[g] = can && dt_app_copy_changed(g, &_c.from.s, &_c.from.camera);
    dt_app_check_set(_c.checks[g], _c.chosen[g]);
    gtk_widget_set_sensitive(_c.checks[g], can);
  }
  _c.negative = _c.from.negative.converted;
  dt_app_check_set(_c.negative_check, _c.negative);
  gtk_widget_set_visible(_c.negative_check, _c.negative);
  GString *text = g_string_new(NULL);
  _add_names(text, "Sous un masque, non copié : ", _c.masked);
  _add_names(text, "La part réglée dans darktable n’est pas copiée : ", elsewhere & ~_c.masked);
  if(_c.from.negative.elsewhere)
    g_string_append(text, text->len ? "\nNégatif : ce qui est réglé dans darktable est copié au plus près."
                                    : "Négatif : ce qui est réglé dans darktable est copié au plus près.");
  gtk_label_set_text(GTK_LABEL(_c.skipped), text->str);
  gtk_widget_set_visible(_c.skipped, text->len > 0);
  g_string_free(text, TRUE);
  _follow();
  // Return copies
  gtk_widget_grab_focus(_c.copy);
}

/* ---- copy ---- */

typedef struct _read_t
{
  dt_imgid_t imgid;
  dt_app_photo_settings_t p;
  guint32 masked;
  gboolean done;
} _read_t;

static gboolean _was_read(gpointer data)
{
  const _read_t *read = data;
  dt_app_progress_end(_c.reading);
  _c.reading = 0;
  if(!read->done)
    dt_app_toast("Cette photo ne peut pas être lue");
  else if(dt_app_view() == DT_APP_GRID && !dt_app_sheet_current())
  {
    _c.from = read->p;
    _c.masked = read->masked;
    dt_app_sheet_open("copier", NULL);
  }
  return G_SOURCE_REMOVE;
}

static int32_t _read_run(dt_job_t *job)
{
  _read_t *read = g_memdup(dt_control_job_get_params(job), sizeof(_read_t));
  read->done = dt_app_dev_read(read->imgid, &read->p, &read->masked);
  g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, _was_read, read, g_free);
  return 0;
}

static void _read_in_grid(const dt_imgid_t imgid)
{
  if(_c.reading) return;
  _c.reading = dt_app_progress_start("Lecture des réglages…", NULL, NULL);
  dt_app_progress_set(_c.reading, -1.0);
  _read_t *read = g_new0(_read_t, 1);
  read->imgid = imgid;
  dt_job_t *job = dt_control_job_create(_read_run, "app read settings");
  dt_control_job_set_params(job, read, g_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_FG, job);
}

// an arrow was just pressed: the photo asked for is still being read
static gboolean _is_open(void)
{
  GList *photos = dt_app_photos();
  const dt_imgid_t asked = photos ? GPOINTER_TO_INT(photos->data) : NO_IMGID;
  g_list_free(photos);
  return dt_app_in_darkroom() && darktable.develop->image_storage.id == asked;
}

static gboolean _again(gpointer data)
{
  void (*action)(void) = data;
  if(dt_app_view() == DT_APP_PHOTO && !_is_open() && _c.waited++ < 100) return G_SOURCE_CONTINUE;
  _c.wait_id = 0;
  if(_is_open()) action();
  return G_SOURCE_REMOVE;
}

// TRUE: not now, action is called when the photo is there
static gboolean _waits(void (*action)(void))
{
  if(dt_app_view() != DT_APP_PHOTO || _is_open()) return FALSE;
  _c.waited = 0;
  if(!_c.wait_id) _c.wait_id = g_timeout_add(100, _again, action);
  return TRUE;
}

void dt_app_copy(void)
{
  if(dt_app_sheet_current() || _waits(dt_app_copy)) return;
  const dt_imgid_t imgid = dt_app_photo();
  if(!dt_is_valid_imgid(imgid))
  {
    dt_app_toast("Aucune photo choisie");
    return;
  }
  if(dt_app_view() == DT_APP_GRID)
  {
    _read_in_grid(imgid);
    return;
  }
  // "Auto" may still be waiting for the photo
  dt_app_reglages_end();
  if(!dt_app_photo_settings_read(&_c.from)) return;
  _c.masked = dt_app_masked_parts();
  dt_app_sheet_open("copier", NULL);
}

/* ---- paste ---- */

typedef struct _asked_t
{
  dt_app_copied_t copied; // something else may be copied before the scan is read
  guint message;
} _asked_t;

// seen: what the scan is, for a copy that has a negative in it
static void _paste_now(const dt_app_copied_t *copied,
                       const dt_app_negative_seen_t *seen)
{
  dt_app_reglages_end();
  dt_app_photo_settings_t p;
  if(!dt_app_photo_settings_read(&p)) return;
  // without a group, what was done half a second before is undone with it
  dt_undo_start_group(darktable.undo, DT_UNDO_HISTORY);
  if(seen)
  {
    p.negative.converted = TRUE;
    p.negative.off = copied->negative.off;
    p.negative.n = dt_app_negative_for_roll(&copied->negative, seen);
    dt_app_photo_settings_write(&p, DT_APP_NEGATIVE_BIT);
    // temperature and tint are not the same sliders any more
    dt_app_photo_settings_read(&p);
  }
  dt_app_copy_onto(&copied->s, &copied->camera, copied->parts, &p.camera, &p.s);
  dt_app_session_label("Réglages collés");
  dt_app_photo_settings_write(&p, copied->parts);
  dt_undo_end_group(darktable.undo);
  dt_app_photo_changed();
  dt_app_toast(seen && seen->positive
               ? "Réglages collés sur 1 photo. Elle ne ressemble pas à un négatif"
               : "Réglages collés sur 1 photo");
}

static void _paste_seen(const dt_imgid_t imgid,
                        const dt_app_negative_seen_t *seen,
                        gpointer data)
{
  _asked_t *asked = data;
  dt_app_progress_end(asked->message);
  if(dt_app_in_darkroom() && darktable.develop->image_storage.id == imgid)
    _paste_now(&asked->copied, seen);
  else
    dt_app_paste_left(imgid, &asked->copied);
  g_free(asked);
}

static void _paste_open(void)
{
  if(!(_c.copied.parts & DT_APP_NEGATIVE_BIT))
  {
    _paste_now(&_c.copied, NULL);
    return;
  }
  dt_app_reglages_end();
  const dt_app_negative_look_t look = dt_app_negative_roll(&_c.copied.negative);
  _asked_t *asked = g_new0(_asked_t, 1);
  asked->copied = _c.copied;
  if(!dt_app_negative_look_start(&look, _paste_seen, asked))
  {
    g_free(asked);
    return;
  }
  asked->message = dt_app_progress_start("Lecture du négatif…", NULL, NULL);
  dt_app_progress_set(asked->message, -1.0);
}

void dt_app_paste(void)
{
  if(dt_app_sheet_current()) return;
  if(!_c.any)
  {
    dt_app_toast("Rien à coller : copie d’abord les réglages d’une photo");
    return;
  }
  if(_waits(dt_app_paste)) return;
  if(dt_app_view() == DT_APP_PHOTO)
  {
    if(dt_app_paste_refuses()) return;
    _paste_open();
    return;
  }
  GList *photos = dt_app_photos();
  if(photos)
    dt_app_paste_start(photos, &_c.copied);
  else
    dt_app_toast("Aucune photo choisie");
}

void dt_app_copy_clicked(gpointer data)
{
  dt_app_copy();
}

void dt_app_paste_clicked(gpointer data)
{
  dt_app_paste();
}

/* ---- for the tests ---- */

void dt_app_copy_describe(GString *json)
{
  g_string_append_printf(json, "\"can_paste\":%s,\"pasting\":%s,\"copy_chosen\":[",
                         _c.any ? "true" : "false", dt_app_paste_running() ? "true" : "false");
  const char *sep = "";
  if(_c.negative)
  {
    dt_app_probe_string(json, "Négatif");
    sep = ",";
  }
  for(int g = 0; g < DT_APP_GROUPS; g++)
    if(_c.chosen[g])
    {
      g_string_append(json, sep);
      dt_app_probe_string(json, dt_app_copy_group_title(g));
      sep = ",";
    }
  g_string_append_c(json, ']');
}

void dt_app_copy_register(void)
{
  static const dt_app_sheet_t sheet =
  {
    .id = "copier",
    .title = "Copier les réglages",
    .build = _build,
    .build_footer = _build_footer,
    .opened = _opened,
  };
  dt_app_register_sheet(&sheet);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
