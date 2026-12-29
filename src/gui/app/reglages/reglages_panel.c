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
#include "gui/app/app_module.h"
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
  GtkWidget *mix[3];    // hue, saturation, light of the color chosen
  int mix_color;
  GtkWidget *swatches[DT_APP_MIX_COLORS];
  GtkWidget *actions, *bw, *profile, *lens, *fringes, *picker;
  guint watch_id;
  guint32 late;         // parts moved since the last write
  gboolean by_hand;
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
  _r.by_hand = FALSE;
  // the last photo first
  if(!_r.asked) dt_app_preview_release();
}

static gboolean _watch(gpointer data)
{
  if(_button_down() || dt_app_reglages_auto_waits())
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
  if(!dt_app_photo_settings_write(&_r.p, parts))
    _r.asked = 0;
  else if(_r.by_hand)
    dt_app_preview_hold();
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
void dt_app_reglages_move(const guint32 parts)
{
  _r.late |= parts;
  _begin();
  _r.by_hand = TRUE;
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
  if(_r.late && _r.loaded && dt_app_editing())
    _write(_r.late);
  else
    // the hand rests: the histogram follows
    dt_app_preview_release();
}

/* ---- the panel follows the photo ---- */

static void _show_eye(const dt_app_group_t group)
{
  if(!_r.sections[group]) return;
  const gboolean used = !dt_app_group_is_neutral(group, &_r.p.s, &_r.p.camera);
  dt_app_section_set_eye(_r.sections[group], _r.p.off[group] ? DT_APP_EYE_OFF
                         : used ? DT_APP_EYE_USED : DT_APP_EYE_IDLE);
}

static void _show_slider(GtkWidget *slider,
                         const dt_app_setting_t setting)
{
  if(!slider) return;
  const double value = _r.p.s.v[setting];
  if(fabs(dt_app_slider_get(slider) - value) > 1e-9) dt_app_slider_set(slider, value);
  dt_app_slider_set_note(slider, _r.p.elsewhere[dt_app_setting_part(setting)]
                         ? "Réglé dans darktable" : NULL);
}

static void _show_note(GtkWidget *widget,
                       const gboolean shown)
{
  GtkWidget *note = g_object_get_data(G_OBJECT(widget), "app-note");
  if(note) gtk_widget_set_visible(note, shown);
}

static void _show(void)
{
  for(int i = 0; i < DT_APP_SETTINGS; i++) _show_slider(_r.sliders[i], i);
  for(int i = 0; i < 3; i++)
    _show_slider(_r.mix[i], DT_APP_SET_MIX_HUE + i * DT_APP_MIX_COLORS + _r.mix_color);
  for(int g = 0; g < DT_APP_GROUPS; g++) _show_eye(g);
  dt_app_button_set_active(_r.bw, _r.p.s.v[DT_APP_SET_BW] > 0.5);
  dt_app_list_set(_r.profile, (int)_r.p.s.v[DT_APP_SET_PROFILE]);
  dt_app_check_set(_r.lens, _r.p.s.v[DT_APP_SET_LENS] > 0.5);
  dt_app_check_set(_r.fringes, _r.p.s.v[DT_APP_SET_FRINGES] > 0.5);
  _show_note(_r.profile, _r.p.elsewhere[DT_APP_PART_PROFILE]);
  _show_note(_r.sections[DT_APP_GROUP_CURVE], _r.p.elsewhere[DT_APP_PART_CURVE]
             || _r.p.elsewhere[DT_APP_PART_CURVES_RGB]);
  dt_app_curve_redraw();
  dt_app_negative_show();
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
  dt_app_negative_photo_changed();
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
  dt_app_setting_t setting = GPOINTER_TO_INT(data);
  if(!_r.loaded) return;
  // the three sliders of the mixer are those of the color chosen
  for(int i = 0; i < 3; i++)
    if(slider == _r.mix[i]) setting += _r.mix_color;
  _r.p.s.v[setting] = dt_app_slider_get(slider);
  dt_app_reglages_move(DT_APP_PART_BIT(dt_app_setting_part(setting)));
}

static void _slider_done(GtkWidget *slider,
                         gpointer data)
{
  dt_app_reglages_end();
}

static GtkWidget *_slider_new(const dt_app_setting_t setting)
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
  return slider;
}

static GtkWidget *_slider(const dt_app_setting_t setting)
{
  _r.sliders[setting] = _slider_new(setting);
  return _r.sliders[setting];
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
  dt_app_reglages_end();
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

/* ---- the mixer ---- */

static const double _hues[DT_APP_MIX_COLORS] = { 0, 30, 60, 120, 180, 220, 270, 310 };
static const char *const _color_names[DT_APP_MIX_COLORS] =
  { "Rouges", "Oranges", "Jaunes", "Verts", "Turquoises", "Bleus", "Violets", "Magentas" };

// a hue in the middle of the range of light, as the drawing of the app has it
static GdkRGBA _hue_color(const double hue,
                          const double strength,
                          const double base)
{
  const double h = fmod(hue + 360.0, 360.0) / 60.0;
  return (GdkRGBA){ (CLAMP(fabs(h - 3.0) - 1.0, 0.0, 1.0) * strength + base) / 255.0,
                    (CLAMP(2.0 - fabs(h - 2.0), 0.0, 1.0) * strength + base) / 255.0,
                    (CLAMP(2.0 - fabs(h - 4.0), 0.0, 1.0) * strength + base) / 255.0, 1.0 };
}

static void _show_mix_color(void)
{
  // where the slider leads to, at both ends
  GdkRGBA c[5];
  for(int i = 0; i < 5; i++) c[i] = _hue_color(_hues[_r.mix_color] + 17.5 * (i - 2), 170.0, 40.0);
  dt_app_slider_set_gradient(_r.mix[0], c, 5);
  for(int i = 0; i < DT_APP_MIX_COLORS; i++)
  {
    dt_app_button_set_active(_r.swatches[i], i == _r.mix_color);
    gtk_widget_queue_draw(_r.swatches[i]);
  }
}

static gboolean _swatch_draw(GtkWidget *widget,
                             cairo_t *cr,
                             gpointer data)
{
  const int i = GPOINTER_TO_INT(data);
  const GdkRGBA c = _hue_color(_hues[i], 165.0, 50.0);
  const double x = gtk_widget_get_allocated_width(widget) / 2.0;
  const double y = gtk_widget_get_allocated_height(widget) / 2.0;
  cairo_arc(cr, x, y, 11.0, 0.0, 2.0 * M_PI);
  gdk_cairo_set_source_rgba(cr, &c);
  cairo_fill(cr);
  if(i == _r.mix_color)
  {
    cairo_arc(cr, x, y, 14.0, 0.0, 2.0 * M_PI);
    dt_app_set_source_color(cr, widget, "app_white", 1.0);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);
  }
  return FALSE;
}

static void _swatch_clicked(GtkWidget *button,
                            gpointer data)
{
  dt_app_reglages_end();
  _r.mix_color = GPOINTER_TO_INT(data);
  _show_mix_color();
  if(_r.loaded) _show();
}

static GtkWidget *_mixer(void)
{
  GtkWidget *section = _section(DT_APP_GROUP_MIXER);
  GtkWidget *body = dt_app_section_body(section);
  GtkWidget *row = dt_gui_hbox();
  dt_gui_add_class(row, "app-reglages-swatches");
  gtk_box_set_homogeneous(GTK_BOX(row), TRUE);
  for(int i = 0; i < DT_APP_MIX_COLORS; i++)
  {
    GtkWidget *area = gtk_drawing_area_new();
    gtk_widget_set_size_request(area, 30, 30);
    g_signal_connect(area, "draw", G_CALLBACK(_swatch_draw), GINT_TO_POINTER(i));
    GtkWidget *button = gtk_button_new();
    gtk_container_add(GTK_CONTAINER(button), area);
    gtk_widget_set_focus_on_click(button, FALSE);
    dt_gui_add_class(button, "app-reglages-swatch");
    gtk_widget_set_tooltip_text(button, _color_names[i]);
    atk_object_set_name(gtk_widget_get_accessible(button), _color_names[i]);
    gchar *name = g_strdup_printf("app-reglages-couleur-%d", i);
    gtk_widget_set_name(button, name);
    g_free(name);
    g_signal_connect(button, "clicked", G_CALLBACK(_swatch_clicked), GINT_TO_POINTER(i));
    _r.swatches[i] = button;
    dt_gui_box_add(row, button);
  }
  dt_gui_box_add(body, row);
  static const char *const names[3] = { "app-reglages-h", "app-reglages-s", "app-reglages-l" };
  for(int i = 0; i < 3; i++)
  {
    _r.mix[i] = _slider_new(DT_APP_SET_MIX_HUE + i * DT_APP_MIX_COLORS);
    gtk_widget_set_name(_r.mix[i], names[i]);
    dt_gui_box_add(body, _r.mix[i]);
  }
  _show_mix_color();
  return section;
}

/* ---- the other sections ---- */

static GtkWidget *_curve(void)
{
  GtkWidget *section = _section(DT_APP_GROUP_CURVE);
  GtkWidget *note = dt_app_text_new("Réglé dans darktable", DT_APP_TEXT_MUTED);
  gtk_widget_set_no_show_all(note, TRUE);
  gtk_widget_hide(note);
  g_object_set_data(G_OBJECT(section), "app-note", note);
  dt_gui_box_add(dt_app_section_body(section), dt_app_curve_new(), note);
  return section;
}

static GtkWidget *_grading(void)
{
  static const char *const rainbow[] =
    { "#dd5555", "#cccc55", "#55cc55", "#55cccc", "#5555dd", "#cc55cc", "#dd5555" };
  static const char *const names[3] = { "Ombres", "Tons moyens", "Hautes lumières" };
  GtkWidget *section = _section(DT_APP_GROUP_GRADING);
  GtkWidget *body = dt_app_section_body(section);
  for(int i = 0; i < 3; i++)
  {
    dt_gui_box_add(body, dt_app_text_new(names[i], DT_APP_TEXT_NORMAL),
                   _slider(DT_APP_SET_GRADE_HUE + i), _slider(DT_APP_SET_GRADE_STRENGTH + i));
    _gradient(DT_APP_SET_GRADE_HUE + i, rainbow, G_N_ELEMENTS(rainbow));
  }
  return section;
}

static GtkWidget *_effects(void)
{
  GtkWidget *section = _section(DT_APP_GROUP_EFFECTS);
  for(int i = DT_APP_SET_TEXTURE; i <= DT_APP_SET_GRAIN; i++)
    dt_gui_box_add(dt_app_section_body(section), _slider(i));
  return section;
}

static GtkWidget *_detail(void)
{
  GtkWidget *section = _section(DT_APP_GROUP_DETAIL);
  dt_gui_box_add(dt_app_section_body(section), _slider(DT_APP_SET_SHARPNESS),
                 _slider(DT_APP_SET_NOISE),
                 dt_app_text_new("À juger à 100 %.", DT_APP_TEXT_MUTED));
  return section;
}

// a choice made at once: one undo step
static void _set_now(const dt_app_setting_t setting,
                     const double value)
{
  if(!_r.loaded) return;
  dt_app_reglages_end();
  _r.p.s.v[setting] = value;
  dt_app_reglages_write(DT_APP_PART_BIT(dt_app_setting_part(setting)));
  dt_app_reglages_end();
}

static void _checked(const int checked,
                     gpointer data)
{
  _set_now(GPOINTER_TO_INT(data), checked);
}

static GtkWidget *_check(const dt_app_setting_t setting)
{
  GtkWidget *check = dt_app_check_new(dt_app_setting_info(setting)->label, FALSE, _checked,
                                      GINT_TO_POINTER(setting));
  gchar *name = g_strdup_printf("app-reglages-%s", dt_app_setting_info(setting)->key);
  gtk_widget_set_name(check, name);
  g_free(name);
  return check;
}

static GtkWidget *_optics(void)
{
  GtkWidget *section = _section(DT_APP_GROUP_OPTICS);
  _r.lens = _check(DT_APP_SET_LENS);
  _r.fringes = _check(DT_APP_SET_FRINGES);
  dt_gui_box_add(dt_app_section_body(section), _r.lens, _r.fringes);
  return section;
}

/* ---- the top ---- */

static void _bw(gpointer data)
{
  _set_now(DT_APP_SET_BW, _r.p.s.v[DT_APP_SET_BW] > 0.5 ? 0.0 : 1.0);
}

static void _profile_chosen(const int index,
                            gpointer data)
{
  _set_now(DT_APP_SET_PROFILE, index);
}

void dt_app_reglages_add_action(GtkWidget *button)
{
  dt_gui_box_add(_r.actions, button);
}

static GtkWidget *_top(void)
{
  static const char *const profiles[DT_APP_PROFILES] =
    { "Neutre", "Éclatant", "Portrait", "Film doux" };
  GtkWidget *pad = dt_app_pad_new();
  GtkWidget *automatic = dt_app_button_new("Auto", dt_app_reglages_auto, NULL);
  gtk_widget_set_name(automatic, "app-reglages-auto");
  _r.bw = dt_app_button_new("N&B", _bw, NULL);
  gtk_widget_set_name(_r.bw, "app-reglages-nb");
  _r.actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 7);
  gtk_widget_set_hexpand(_r.actions, TRUE);
  gtk_widget_set_halign(_r.actions, GTK_ALIGN_END);
  dt_gui_box_add(pad, dt_app_row_new(automatic, _r.bw, _r.actions, NULL));

  _r.profile = dt_app_list_new(profiles, DT_APP_PROFILES, 0, _profile_chosen, NULL);
  gtk_widget_set_name(_r.profile, "app-reglages-prof");
  gtk_widget_set_hexpand(_r.profile, TRUE);
  GtkWidget *label = gtk_label_new("Profil");
  GtkWidget *note = dt_app_text_new("Réglé dans darktable", DT_APP_TEXT_MUTED);
  gtk_widget_set_no_show_all(note, TRUE);
  gtk_widget_hide(note);
  g_object_set_data(G_OBJECT(_r.profile), "app-note", note);
  dt_gui_box_add(pad, dt_app_row_new(label, _r.profile, NULL), note);
  return pad;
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
  dt_gui_box_add(_r.panel, _top(), dt_app_negative_new(), _light(), _curve(), _color(), _mixer(), _grading(), _effects(),
                 _detail(), _optics());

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
  g_string_append(json, "},\"curves\":[");
  for(int c = 0; c < DT_APP_CURVES; c++)
  {
    g_string_append(json, c ? ",[" : "[");
    for(int i = 0; i < _r.p.s.curve[c].count; i++)
    {
      g_string_append(json, i ? ",[" : "[");
      dt_app_probe_number(json, _r.p.s.curve[c].x[i]);
      g_string_append_c(json, ',');
      dt_app_probe_number(json, _r.p.s.curve[c].y[i]);
      g_string_append_c(json, ']');
    }
    g_string_append_c(json, ']');
  }
  g_string_append(json, "],\"off\":[");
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
  dt_app_negative_describe(json);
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
  if(!dt_app_module("exposure")) return;
  dt_dev_write_history(darktable.develop);
  // or a thumbnail read meanwhile leaves it a part of the history
  dt_lock_image(darktable.develop->image_storage.id);
  dt_image_write_sidecar_file(darktable.develop->image_storage.id);
  dt_unlock_image(darktable.develop->image_storage.id);
}

void dt_app_reglages_connect_probe(void)
{
  dt_app_probe_connect("reglages-save", _probe_save);
  dt_app_probe_connect("reglages-set", _probe_set);
  dt_app_negative_connect_probe();
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
