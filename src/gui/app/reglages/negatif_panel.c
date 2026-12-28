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

#include "develop/develop.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"

#include <math.h>
#include <string.h>

typedef enum _pick_t
{
  _PICK_NONE = 0,
  _PICK_FILM, // the bare film
  _PICK_GRAY
} _pick_t;

static const struct
{
  const char *key, *label;
  double max, step;
  int digits;
  const char *unit;
} _info[DT_APP_NEGATIVE_SLIDERS] =
{
  [DT_APP_NEGATIVE_EXPOSURE] = { "ev", "Exposition", DT_APP_NEGATIVE_EXPOSURE_MAX, 0.05, 2, "EV" },
  [DT_APP_NEGATIVE_CONTRAST] = { "contraste", "Contraste", 100.0, 1.0, 0, NULL },
  [DT_APP_NEGATIVE_BLACKS] = { "noirs", "Noirs", 100.0, 1.0, 0, NULL },
  [DT_APP_NEGATIVE_HIGHLIGHTS] = { "hautes", "Hautes lumières", 100.0, 1.0, 0, NULL },
  [DT_APP_NEGATIVE_TEMPERATURE] = { "temperature", "Température", 100.0, 1.0, 0, NULL },
  [DT_APP_NEGATIVE_TINT] = { "teinte", "Teinte", 100.0, 1.0, 0, NULL },
};

static struct
{
  GtkWidget *section, *start, *controls, *film, *pick_film, *pick_gray, *gray_row;
  GtkWidget *doubt, *elsewhere, *sliders[DT_APP_NEGATIVE_SLIDERS];
  dt_imgid_t doubt_of; // the photo the text is about
  _pick_t picking;
  guint message;
} _n;

/* ---- write ---- */

// one undo step; temperature and tint may not be the same sliders any more
static void _write_now(void)
{
  dt_app_reglages_write(DT_APP_NEGATIVE_BIT);
  dt_app_reglages_end();
  dt_app_reglages_history_changed();
}

static void _pick(const _pick_t what);

/* ---- the scan is looked at ---- */

static void _tell(const dt_app_negative_seen_t *seen,
                  const dt_imgid_t imgid)
{
  const char *text = seen->colors
    ? "Ce film a des couleurs. Pour les enlever de la photo, clique N&B, en haut."
    : seen->doubt == DT_APP_NEGATIVE_NO_EDGE
    ? "Le bord du film n’est pas visible : sa couleur est estimée. Si tu vois du film nu, "
      "montre-le avec la pipette."
    : seen->doubt == DT_APP_NEGATIVE_POSITIVE
    ? "Cette photo ne ressemble pas à un négatif : vérifie le résultat, ou reviens en arrière."
    : NULL;
  gtk_label_set_text(GTK_LABEL(_n.doubt), text ? text : "");
  _n.doubt_of = text ? imgid : NO_IMGID;
}

typedef enum _reason_t
{
  _CONVERT = 0, // everything anew
  _FILM,        // the sliders stay
  _GRAY
} _reason_t;

static void _looked(const dt_app_negative_seen_t *seen,
                    gpointer data)
{
  const _reason_t reason = GPOINTER_TO_INT(data);
  dt_app_progress_end(_n.message);
  _n.message = 0;
  dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!seen || !p) return;
  // a slider may have moved meanwhile
  dt_app_reglages_end();
  if(reason != _CONVERT && !p->negative.converted) return;

  if(reason == _GRAY)
  {
    double temperature, tint;
    if(!seen->sampled || !dt_app_negative_gray(&p->negative.n, seen->rgb, &temperature, &tint))
    {
      dt_app_toast("Trop sombre ici : clique ailleurs");
      return;
    }
    p->negative.n.v[DT_APP_NEGATIVE_TEMPERATURE] = temperature;
    p->negative.n.v[DT_APP_NEGATIVE_TINT] = tint;
  }
  else if(seen->doubt == DT_APP_NEGATIVE_EMPTY)
  {
    dt_app_toast(reason == _FILM ? "Rien à lire ici : clique ailleurs"
                                 : "Conversion impossible : cette photo est vide ou unie");
    return;
  }
  else
  {
    p->negative.n.film = seen->film;
    if(reason == _CONVERT) memset(p->negative.n.v, 0, sizeof(p->negative.n.v));
    _tell(seen, p->imgid);
  }
  p->negative.converted = TRUE;
  p->negative.off = FALSE;
  _pick(_PICK_NONE);
  _write_now();
  dt_app_section_set_open(_n.section, TRUE);
}

static void _look(const dt_app_negative_look_t *look,
                  const _reason_t reason)
{
  dt_app_reglages_end();
  if(!dt_app_negative_look_start(look, _looked, GINT_TO_POINTER(reason))) return;
  _n.message = dt_app_progress_start("Lecture du négatif…", NULL, NULL);
  dt_app_progress_set(_n.message, -1.0);
}

static void _convert(gpointer data)
{
  if(!dt_app_reglages_state()) return;
  const dt_app_negative_look_t look = { .film = -1 };
  _look(&look, _CONVERT);
}

static void _auto(gpointer data)
{
  const dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!p) return;
  const dt_app_negative_look_t look = { .film = p->negative.n.film.color };
  _look(&look, _CONVERT);
}

static void _film_chosen(const int index,
                         gpointer data)
{
  const dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!p || !p->negative.converted) return;
  // the film is the same piece of plastic: its base stays, that a person may
  // have chosen
  dt_app_negative_look_t look = { .film = !index, .has_base = TRUE };
  memcpy(look.base, p->negative.n.film.base, sizeof(look.base));
  _look(&look, _FILM);
}

static void _revert(gpointer data)
{
  dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!p) return;
  dt_app_reglages_end();
  _pick(_PICK_NONE);
  p->negative.converted = p->negative.off = FALSE;
  _write_now();
}

static void _eye(gpointer data)
{
  dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!p || !p->negative.converted) return;
  dt_app_reglages_end();
  p->negative.off = !p->negative.off;
  _write_now();
}

/* ---- the two pickers ---- */

static gboolean _pressed(const dt_app_pointer_t *pointer)
{
  if(pointer->button != GDK_BUTTON_PRIMARY || !pointer->on_photo) return FALSE;
  const dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!p) return FALSE;
  const gboolean film = _n.picking == _PICK_FILM;
  const dt_app_negative_look_t look = { .film = p->negative.n.film.color, .pick = film,
                                        .sample = !film, .at = { pointer->u, pointer->v } };
  _look(&look, film ? _FILM : _GRAY);
  return TRUE;
}

static void _released(const dt_app_pointer_t *pointer)
{
}

static gboolean _key(const guint keyval,
                     const dt_app_key_state_t state,
                     const dt_app_pointer_t *pointer)
{
  if(keyval != GDK_KEY_Escape) return FALSE;
  if(state == DT_APP_KEY_PRESSED) _pick(_PICK_NONE);
  return TRUE;
}

static const char *_cursor(const dt_app_pointer_t *pointer)
{
  return "crosshair";
}

static const dt_app_canvas_t _canvas =
{
  .pressed = _pressed,
  .released = _released,
  .key = _key,
  .cursor = _cursor,
};

static void _pick(const _pick_t what)
{
  if(what == _n.picking) return;
  if(what) dt_app_reglages_pick(FALSE);
  if(what && !_n.picking) dt_app_canvas_push(&_canvas);
  if(!what) dt_app_canvas_pop(&_canvas);
  _n.picking = what;
  dt_app_button_set_active(_n.pick_film, what == _PICK_FILM);
  dt_app_button_set_active(_n.pick_gray, what == _PICK_GRAY);
  if(what)
    dt_app_toast(what == _PICK_FILM ? "Clique le film nu, au bord de l’image ou entre deux vues"
                                    : "Clique une zone grise de la photo");
}

void dt_app_negative_pick_end(void)
{
  if(_n.section) _pick(_PICK_NONE);
}

static void _pick_clicked(gpointer data)
{
  const _pick_t what = GPOINTER_TO_INT(data);
  if(dt_app_reglages_state()) _pick(_n.picking == what ? _PICK_NONE : what);
}

/* ---- the section follows the photo ---- */

void dt_app_negative_show(void)
{
  const dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!p || !_n.section) return;
  const dt_app_negative_state_t *s = &p->negative;
  gtk_widget_set_visible(_n.start, !s->converted);
  gtk_widget_set_visible(_n.controls, s->converted);
  dt_app_section_set_eye(_n.section, !s->converted ? DT_APP_EYE_IDLE
                                     : s->off ? DT_APP_EYE_OFF : DT_APP_EYE_USED);
  if(!s->converted) return;
  dt_app_choice_set(_n.film, !s->n.film.color);
  gtk_widget_set_visible(_n.gray_row, s->n.film.color);
  for(int k = 0; k < DT_APP_NEGATIVE_SLIDERS; k++)
  {
    if(fabs(dt_app_slider_get(_n.sliders[k]) - s->n.v[k]) > 1e-9)
      dt_app_slider_set(_n.sliders[k], s->n.v[k]);
    if(k >= DT_APP_NEGATIVE_TEMPERATURE) gtk_widget_set_visible(_n.sliders[k], s->n.film.color);
  }
  gtk_widget_set_visible(_n.elsewhere, s->elsewhere);
  gtk_widget_set_visible(_n.doubt, _n.doubt_of == p->imgid);
}

void dt_app_negative_photo_changed(void)
{
  const dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!p) return;
  if(_n.doubt_of != p->imgid) _n.doubt_of = NO_IMGID;
  dt_app_section_set_open(_n.section, p->negative.converted);
  dt_app_negative_show();
}

/* ---- build ---- */

static void _changed(GtkWidget *slider,
                     gpointer data)
{
  dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!p || !p->negative.converted) return;
  p->negative.n.v[GPOINTER_TO_INT(data)] = dt_app_slider_get(slider);
  if(p->negative.off)
  {
    // shows it again, as in the other sections
    p->negative.off = FALSE;
    dt_app_reglages_write(DT_APP_NEGATIVE_BIT);
    return;
  }
  dt_app_reglages_move(DT_APP_NEGATIVE_BIT);
}

static void _done(GtkWidget *slider,
                  gpointer data)
{
  dt_app_reglages_end();
}

static GtkWidget *_named(GtkWidget *widget,
                         const char *name)
{
  gtk_widget_set_name(widget, name);
  return widget;
}

// shown or not by dt_app_negative_show(), and by nothing else
static GtkWidget *_ruled(GtkWidget *widget)
{
  gtk_widget_show_all(widget);
  gtk_widget_set_no_show_all(widget, TRUE);
  gtk_widget_hide(widget);
  return widget;
}

GtkWidget *dt_app_negative_new(void)
{
  static const char *const films[] = { "Couleur", "Noir et blanc" };
  static const GdkRGBA cold_warm[] = { { 0.290, 0.471, 0.753, 1.0 }, { 0.541, 0.541, 0.541, 1.0 },
                                       { 0.816, 0.690, 0.290, 1.0 } };
  static const GdkRGBA green_magenta[] = { { 0.290, 0.604, 0.345, 1.0 }, { 0.541, 0.541, 0.541, 1.0 },
                                           { 0.659, 0.345, 0.690, 1.0 } };
  _n.doubt_of = NO_IMGID;
  _n.section = _named(dt_app_section_new("reglages/negatif", "Négatif", FALSE), "app-reglages-negatif");
  dt_app_section_connect_eye(_n.section, _eye, NULL);

  _n.start = dt_gui_vbox();
  dt_gui_box_add(_n.start,
                 dt_app_text_new("Pour un film scanné : l’app trouve la couleur du film et inverse l’image.",
                                 DT_APP_TEXT_MUTED),
                 dt_app_row_new(_named(dt_app_button_new("Convertir le négatif", _convert, NULL),
                                       "app-negatif-convertir"), NULL));

  _n.film = _named(dt_app_segmented_new(films, G_N_ELEMENTS(films), 0, _film_chosen, NULL),
                   "app-negatif-film");
  _n.pick_film = _named(dt_app_icon_button_new(DT_APP_ICON_PICKER, "Pipette : clique le film nu",
                                               _pick_clicked, GINT_TO_POINTER(_PICK_FILM)),
                        "app-negatif-bord");
  _n.pick_gray = _named(dt_app_icon_button_new(DT_APP_ICON_PICKER, "Pipette : clique un gris de la photo",
                                               _pick_clicked, GINT_TO_POINTER(_PICK_GRAY)),
                        "app-negatif-gris");
  _n.gray_row = _ruled(dt_app_row_new(dt_app_text_new("Gris neutre", DT_APP_TEXT_NORMAL),
                                      _n.pick_gray, NULL));
  _n.doubt = _ruled(_named(dt_app_text_new("", DT_APP_TEXT_MUTED), "app-negatif-doute"));
  _n.elsewhere = _ruled(dt_app_text_new("Réglé dans darktable", DT_APP_TEXT_MUTED));

  _n.controls = dt_gui_vbox();
  dt_gui_add_class(_n.controls, "app-negatif");
  dt_gui_box_add(_n.controls, _n.doubt, _n.film,
                 dt_app_row_new(dt_app_text_new("Bord du film", DT_APP_TEXT_NORMAL), _n.pick_film, NULL),
                 _n.gray_row);
  for(int k = 0; k < DT_APP_NEGATIVE_SLIDERS; k++)
  {
    GtkWidget *slider = dt_app_slider_new(_info[k].label, -_info[k].max, _info[k].max, _info[k].step,
                                          0.0, _info[k].digits, TRUE, _info[k].unit);
    gchar *name = g_strdup_printf("app-negatif-%s", _info[k].key);
    gtk_widget_set_name(slider, name);
    g_free(name);
    g_signal_connect(slider, "value-changed", G_CALLBACK(_changed), GINT_TO_POINTER(k));
    g_signal_connect(slider, "value-committed", G_CALLBACK(_done), NULL);
    if(k >= DT_APP_NEGATIVE_TEMPERATURE) _ruled(slider);
    _n.sliders[k] = slider;
    dt_gui_box_add(_n.controls, slider);
  }
  dt_app_slider_set_gradient(_n.sliders[DT_APP_NEGATIVE_TEMPERATURE], cold_warm, 3);
  dt_app_slider_set_gradient(_n.sliders[DT_APP_NEGATIVE_TINT], green_magenta, 3);
  dt_gui_box_add(_n.controls, _n.elsewhere,
                 dt_app_row_new(_named(dt_app_button_new("Auto", _auto, NULL), "app-negatif-auto"),
                                _named(dt_app_button_new("Revenir au négatif", _revert, NULL),
                                       "app-negatif-revenir"), NULL));

  dt_gui_box_add(dt_app_section_body(_n.section), _ruled(_n.start), _ruled(_n.controls));
  return _n.section;
}

/* ---- for the tests ---- */

void dt_app_negative_describe(GString *json)
{
  const dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!p) return;
  const dt_app_negative_state_t *s = &p->negative;
  g_string_append_printf(json, ",\"negatif\":{\"converted\":%s,\"off\":%s,\"elsewhere\":%s,"
                         "\"color\":%s,\"open\":%s,\"busy\":%s,\"picking\":%d,\"doubt\":",
                         s->converted ? "true" : "false", s->off ? "true" : "false",
                         s->elsewhere ? "true" : "false", s->n.film.color ? "true" : "false",
                         dt_app_section_get_open(_n.section) ? "true" : "false",
                         dt_app_negative_looking() ? "true" : "false", _n.picking);
  dt_app_probe_string(json, _n.doubt_of == p->imgid ? gtk_label_get_text(GTK_LABEL(_n.doubt)) : "");
  const struct { const char *name; const float *v; } film[] =
    { { "base", s->n.film.base }, { "slope", s->n.film.slope } };
  for(int i = 0; i < G_N_ELEMENTS(film); i++)
  {
    g_string_append_printf(json, ",\"%s\":[", film[i].name);
    for(int c = 0; c < 3; c++)
    {
      if(c) g_string_append_c(json, ',');
      dt_app_probe_number(json, film[i].v[c]);
    }
    g_string_append_c(json, ']');
  }
  g_string_append(json, ",\"values\":{");
  for(int k = 0; k < DT_APP_NEGATIVE_SLIDERS; k++)
  {
    g_string_append_printf(json, "%s\"%s\":", k ? "," : "", _info[k].key);
    dt_app_probe_number(json, s->n.v[k]);
  }
  g_string_append(json, "}}");
}

// "ev 0.5 noirs -20": as if the sliders were moved, one undo step
static void _probe_set(const char *argument,
                       GString *answer)
{
  dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!p || !p->negative.converted)
  {
    g_string_append(answer, "not converted");
    return;
  }
  gchar **words = g_strsplit(argument, " ", -1);
  for(int i = 0; words[i] && words[i + 1]; i += 2)
    for(int k = 0; k < DT_APP_NEGATIVE_SLIDERS; k++)
      if(!strcmp(words[i], _info[k].key)) p->negative.n.v[k] = g_ascii_strtod(words[i + 1], NULL);
  g_strfreev(words);
  dt_app_reglages_write(DT_APP_NEGATIVE_BIT);
  dt_app_reglages_end();
}

// the button, wherever it is in the panel
static void _probe_convert(const char *argument,
                           GString *answer)
{
  _convert(NULL);
}

void dt_app_negative_connect_probe(void)
{
  dt_app_probe_connect("negatif-set", _probe_set);
  dt_app_probe_connect("negatif-convertir", _probe_convert);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
