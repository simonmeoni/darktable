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

#include "gui/app/reglages/reglages_panel.h"

#include "common/image.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define WATCH_MS 150
// a photo that takes longer than that is not waited for any more
#define PATIENCE_MS 1000

static struct
{
  dt_app_photo_settings_t p;
  gboolean loaded;      // p is that of the photo shown
  GtkWidget *panel;
  GtkWidget *sliders[DT_APP_SETTINGS];
  GtkWidget *sections[DT_APP_GROUPS];
  GtkWidget *picker;
  guint watch_id;
  guint32 late;         // parts moved since the last write
  gint64 asked;         // when the photo now computed was, 0: it is shown
  int frames;           // the rest is for the tests
  double write_ms, shown_ms, slowest_write_ms, slowest_shown_ms;
} _r;

static const struct { const char *id, *title; gboolean open; } _sections[DT_APP_GROUPS] =
{
  [DT_APP_GROUP_PROFILE] = { "profil", "Profil", FALSE },
  [DT_APP_GROUP_LIGHT] = { "lumiere", "Lumière", TRUE },
  [DT_APP_GROUP_CURVE] = { "courbe", "Courbe", FALSE },
  [DT_APP_GROUP_COLOR] = { "couleur", "Couleur", TRUE },
  [DT_APP_GROUP_MIXER] = { "melangeur", "Mélangeur de couleurs", FALSE },
  [DT_APP_GROUP_GRADING] = { "etalonnage", "Étalonnage", FALSE },
  [DT_APP_GROUP_EFFECTS] = { "effets", "Effets", FALSE },
  [DT_APP_GROUP_DETAIL] = { "detail", "Détail", FALSE },
  [DT_APP_GROUP_OPTICS] = { "optique", "Optique", FALSE },
};

/* ---- a person's gesture, one undo step ---- */

static gboolean _button_down(void)
{
  GdkSeat *seat = gdk_display_get_default_seat(gdk_display_get_default());
  GdkDevice *pointer = gdk_seat_get_pointer(seat);
  GdkWindow *window = gtk_widget_get_window(_r.panel);
  GdkModifierType state = 0;
  if(pointer && window) gdk_window_get_device_position(window, pointer, NULL, NULL, &state);
  return (state & GDK_BUTTON1_MASK) != 0;
}

static void _write(guint32 parts);

void dt_app_reglages_end(void)
{
  if(_r.late && _r.loaded) _write(_r.late);
  _r.late = 0;
  if(_r.watch_id) g_source_remove(_r.watch_id);
  _r.watch_id = 0;
  dt_app_edit_end();
}

static gboolean _watch(gpointer data)
{
  if(_button_down())
  {
    if(_r.late && g_get_monotonic_time() - _r.asked > PATIENCE_MS * 1000) _write(_r.late);
    return G_SOURCE_CONTINUE;
  }
  _r.watch_id = 0;
  dt_app_reglages_end();
  return G_SOURCE_REMOVE;
}

static void _begin(void)
{
  dt_app_edit_begin();
  // a slider brought back to where it started does not say that it is done
  if(!_r.watch_id) _r.watch_id = g_timeout_add(WATCH_MS, _watch, NULL);
}

dt_app_photo_settings_t *dt_app_reglages_state(void)
{
  return _r.loaded ? &_r.p : NULL;
}

static void _show(void);

static void _write(guint32 parts)
{
  _r.late = 0;
  // moving a slider of a section that is hidden shows it again
  for(int g = 0; g < DT_APP_GROUPS; g++)
  {
    const guint32 all = dt_app_group_parts(g);
    if(_r.p.off[g] && (parts & all))
    {
      _r.p.off[g] = FALSE;
      parts |= all;
    }
  }
  const gint64 start = g_get_monotonic_time();
  _r.asked = start;
  _begin();
  if(!dt_app_photo_settings_write(&_r.p, parts)) _r.asked = 0;
  _r.write_ms = (g_get_monotonic_time() - start) / 1000.0;
  _r.slowest_write_ms = fmax(_r.slowest_write_ms, _r.write_ms);
}

void dt_app_reglages_write(const guint32 parts)
{
  _write(parts | _r.late);
  _show();
}

// darktable starts the photo again at each change: under a hand that does not
// stop, it would never be shown. So one change at a time goes to it, and the
// next one, with all the moves made since, when that photo is there.
static void _move(const guint32 parts)
{
  _r.late |= parts;
  _begin();
  if(!_r.asked) _write(_r.late);
  _show();
}

static void _shown(gpointer instance,
                   gpointer data)
{
  if(!_r.asked) return;
  _r.shown_ms = (g_get_monotonic_time() - _r.asked) / 1000.0;
  _r.slowest_shown_ms = fmax(_r.slowest_shown_ms, _r.shown_ms);
  _r.frames++;
  _r.asked = 0;
  if(_r.late && _r.loaded && dt_app_editing()) _write(_r.late);
}

/* ---- the panel follows the photo ---- */

static void _show_eye(const dt_app_group_t group)
{
  if(!_r.sections[group]) return;
  const gboolean used = !dt_app_group_is_neutral(group, &_r.p.s, &_r.p.camera);
  dt_app_section_set_eye(_r.sections[group], _r.p.off[group] ? DT_APP_EYE_OFF
                         : used ? DT_APP_EYE_USED : DT_APP_EYE_IDLE);
}

static void _show(void)
{
  for(int i = 0; i < DT_APP_SETTINGS; i++)
  {
    GtkWidget *slider = _r.sliders[i];
    if(!slider) continue;
    if(fabs(dt_app_slider_get(slider) - _r.p.s.v[i]) > 1e-9) dt_app_slider_set(slider, _r.p.s.v[i]);
    dt_app_slider_set_note(slider, _r.p.elsewhere[dt_app_setting_part(i)]
                           ? "Réglé dans darktable" : NULL);
  }
  for(int g = 0; g < DT_APP_GROUPS; g++) _show_eye(g);
}

static void _read(void)
{
  _r.loaded = dt_app_photo_settings_read(&_r.p);
  if(!_r.loaded) return;
  if(_r.sliders[DT_APP_SET_TEMPERATURE])
    dt_app_slider_set_default(_r.sliders[DT_APP_SET_TEMPERATURE], _r.p.camera.shown);
  _show();
}

void dt_app_reglages_photo_changed(const dt_imgid_t imgid)
{
  // the same one may be announced again, under the hand of the person
  if(_r.loaded && dt_app_editing() && imgid == _r.p.imgid) return;
  _r.asked = 0;
  dt_app_reglages_end();
  _read();
}

void dt_app_reglages_history_changed(void)
{
  // our own writing, from under the hand of the person
  if(!dt_app_editing()) _read();
}

/* ---- sliders ---- */

static void _slider_changed(GtkWidget *slider,
                            gpointer data)
{
  const dt_app_setting_t setting = GPOINTER_TO_INT(data);
  if(!_r.loaded) return;
  _r.p.s.v[setting] = dt_app_slider_get(slider);
  _move(DT_APP_PART_BIT(dt_app_setting_part(setting)));
}

static void _slider_done(GtkWidget *slider,
                         gpointer data)
{
  dt_app_reglages_end();
}

static GtkWidget *_slider(const dt_app_setting_t setting)
{
  const dt_app_setting_info_t *info = dt_app_setting_info(setting);
  GtkWidget *slider = dt_app_slider_new(info->label, info->min, info->max, info->step,
                                        CLAMP(0.0, info->min, info->max),
                                        info->digits, info->min < 0.0, info->unit);
  gchar *name = g_strdup_printf("app-reglages-%s", info->key);
  gtk_widget_set_name(slider, name);
  g_free(name);
  g_signal_connect(slider, "value-changed", G_CALLBACK(_slider_changed),
                   GINT_TO_POINTER(setting));
  g_signal_connect(slider, "value-committed", G_CALLBACK(_slider_done), NULL);
  _r.sliders[setting] = slider;
  return slider;
}

static void _gradient(const dt_app_setting_t setting,
                      const char *const *colors,
                      const int n)
{
  GdkRGBA c[16];
  for(int i = 0; i < n; i++) gdk_rgba_parse(&c[i], colors[i]);
  dt_app_slider_set_gradient(_r.sliders[setting], c, n);
}

/* ---- sections ---- */

static void _eye(gpointer data)
{
  const dt_app_group_t group = GPOINTER_TO_INT(data);
  if(!_r.loaded || dt_app_group_is_neutral(group, &_r.p.s, &_r.p.camera)) return;
  _r.p.off[group] = !_r.p.off[group];
  _begin();
  dt_app_photo_settings_write(&_r.p, dt_app_group_parts(group));
  dt_app_reglages_end();
  _show();
}

static GtkWidget *_section(const dt_app_group_t group)
{
  gchar *id = g_strdup_printf("reglages/%s", _sections[group].id);
  GtkWidget *section = dt_app_section_new(id, _sections[group].title, _sections[group].open);
  g_free(id);
  gchar *name = g_strdup_printf("app-reglages-%s", _sections[group].id);
  gtk_widget_set_name(section, name);
  g_free(name);
  dt_app_section_connect_eye(section, _eye, GINT_TO_POINTER(group));
  _r.sections[group] = section;
  return section;
}

static GtkWidget *_light(void)
{
  GtkWidget *section = _section(DT_APP_GROUP_LIGHT);
  for(int i = DT_APP_SET_EXPOSURE; i <= DT_APP_SET_BLACKS; i++)
    dt_gui_box_add(dt_app_section_body(section), _slider(i));
  return section;
}

static void _pick(gpointer data)
{
  dt_app_reglages_pick(!dt_app_button_get_active(_r.picker));
}

void dt_app_reglages_picking(const gboolean picking)
{
  if(_r.picker) dt_app_button_set_active(_r.picker, picking);
}

static GtkWidget *_color(void)
{
  static const char *const cold_warm[] = { "#4a78c0", "#8a8a8a", "#d0b04a" };
  static const char *const green_magenta[] = { "#4a9a58", "#8a8a8a", "#a858b0" };
  GtkWidget *section = _section(DT_APP_GROUP_COLOR);
  GtkWidget *body = dt_app_section_body(section);
  _r.picker = dt_app_icon_button_new(DT_APP_ICON_PICKER, "Pipette : clique un gris de la photo",
                                     _pick, NULL);
  gtk_widget_set_name(_r.picker, "app-reglages-pipette");
  dt_gui_box_add(body, dt_app_row_new(dt_app_text_new("Balance des blancs", DT_APP_TEXT_NORMAL),
                                      _r.picker, NULL));
  for(int i = DT_APP_SET_TEMPERATURE; i <= DT_APP_SET_SATURATION; i++)
    dt_gui_box_add(body, _slider(i));
  _gradient(DT_APP_SET_TEMPERATURE, cold_warm, G_N_ELEMENTS(cold_warm));
  _gradient(DT_APP_SET_TINT, green_magenta, G_N_ELEMENTS(green_magenta));
  return section;
}

static void _open_darktable(gpointer data)
{
  dt_app_set_advanced(TRUE);
}

GtkWidget *dt_app_reglages_build(void)
{
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_UI_PIPE_FINISHED, _shown, NULL);
  _r.panel = dt_gui_vbox();
  dt_gui_add_class(_r.panel, "app-reglages");
  dt_gui_box_add(_r.panel, _light());
  dt_gui_box_add(_r.panel, _color());

  GtkWidget *pad = dt_app_pad_new();
  GtkWidget *button = dt_app_button_new("Ouvrir les modules darktable", _open_darktable, NULL);
  gtk_widget_set_name(button, "app-enter-advanced");
  dt_gui_box_add(pad, dt_app_row_new(button, NULL));
  dt_gui_box_add(_r.panel, pad);
  return _r.panel;
}

/* ---- for the tests ---- */

void dt_app_reglages_describe(GString *json)
{
  if(!_r.loaded)
  {
    g_string_append(json, "\"reglages\":null");
    return;
  }
  g_string_append(json, "\"reglages\":{\"values\":{");
  for(int i = 0; i < DT_APP_SETTINGS; i++)
  {
    g_string_append_printf(json, "%s\"%s\":", i ? "," : "", dt_app_setting_info(i)->key);
    dt_app_probe_number(json, _r.p.s.v[i]);
  }
  g_string_append(json, "},\"off\":[");
  for(int g = 0, n = 0; g < DT_APP_GROUPS; g++)
    if(_r.p.off[g]) g_string_append_printf(json, "%s\"%s\"", n++ ? "," : "", _sections[g].id);
  g_string_append(json, "],\"elsewhere\":[");
  for(int i = 0, n = 0; i < DT_APP_SETTINGS; i++)
    if(_r.p.elsewhere[dt_app_setting_part(i)])
      g_string_append_printf(json, "%s\"%s\"", n++ ? "," : "", dt_app_setting_info(i)->key);
  g_string_append(json, "],\"camera\":");
  dt_app_probe_number(json, _r.p.camera.shown);
  const struct { const char *name; double *ms; } times[] =
    { { "write", &_r.write_ms }, { "shown", &_r.shown_ms },
      { "slowest_write", &_r.slowest_write_ms }, { "slowest_shown", &_r.slowest_shown_ms } };
  for(int i = 0; i < G_N_ELEMENTS(times); i++)
  {
    g_string_append_printf(json, ",\"%s\":", times[i].name);
    dt_app_probe_number(json, *times[i].ms);
    // the slowest one since the last look
    if(i > 1) *times[i].ms = 0.0;
  }
  g_string_append_printf(json, ",\"frames\":%d", _r.frames);
  g_string_append(json, "}");
}

// "exp 1.5 hl -100": as if the sliders were moved, one undo step
static void _probe_set(const char *argument,
                       GString *answer)
{
  if(!_r.loaded)
  {
    g_string_append(answer, "no photo");
    return;
  }
  gchar **words = g_strsplit(argument, " ", -1);
  guint32 parts = 0;
  for(int i = 0; words[i] && words[i + 1]; i += 2)
  {
    const dt_app_setting_t setting = dt_app_setting_from_key(words[i]);
    if(setting == DT_APP_SETTINGS)
    {
      g_string_append_printf(answer, "%s? ", words[i]);
      continue;
    }
    _r.p.s.v[setting] = g_ascii_strtod(words[i + 1], NULL);
    parts |= DT_APP_PART_BIT(dt_app_setting_part(setting));
  }
  g_strfreev(words);
  if(parts) dt_app_reglages_write(parts);
  dt_app_reglages_end();
}

// the file beside the photo, without waiting for the end of the work on it
static void _probe_save(const char *argument,
                        GString *answer)
{
  if(!_r.loaded) return;
  dt_dev_write_history(darktable.develop);
  dt_image_write_sidecar_file(darktable.develop->image_storage.id);
}

void dt_app_reglages_connect_probe(void)
{
  dt_app_probe_connect("reglages-save", _probe_save);
  dt_app_probe_connect("reglages-set", _probe_set);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
