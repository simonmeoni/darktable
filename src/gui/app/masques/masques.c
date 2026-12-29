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
#include "gui/app/app_shell.h"
#include "gui/app/app_module.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_widgets.h"
#include "gui/app/masques/masques_find.h"
#include "gui/app/masques/masques_look.h"
#include "gui/app/masques/masques_model.h"
#include "gui/app/masques/masques_modules.h"
#include "gui/app/masques/masques_probe.h"
#include "gui/app/masques/masques_stroke.h"
#include "gui/app/peau/peau.h"
#include "gui/app/reglages/reglages_modules.h"
#include "gui/app/retouche/brush.h"
#include "gui/gtk.h"

#include "control/conf.h"
#include "control/control.h"
#include "control/jobs.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "develop/pixelpipe_hb.h"

#include <math.h>
#include <string.h>

#define COLOR_KEY "app/masques/couleur" // of the zone, for all the photos
#define TOUCH 12.0     // pixels around a handle that take it
#define KNOB 6.0
#define OBJECT_TOOLTIP "Objet (S)"
#define WITHOUT "Cette version de l’app a été faite sans Sujet, Fond et Objet"

typedef enum _tool_t
{
  _SUBJECT = 0,
  _SKY,
  _BACKGROUND,
  _OBJECT,
  _BRUSH,
  _LINEAR,
  _RADIAL,
  _LIGHT,
  _COLOR,
  _TOOLS,
  _AGAIN, // not a tool: what a mask has lost
  _NO_TOOL = -1
} _tool_t;

static const struct { dt_app_area_kind_t kind; const char *name, *toast; } _tools[_TOOLS] =
{
  [_SUBJECT] = { DT_APP_AREA_PIXELS, "Sujet", NULL },
  [_SKY] = { DT_APP_AREA_PIXELS, "Ciel", NULL },
  [_BACKGROUND] = { DT_APP_AREA_PIXELS, "Fond", NULL },
  [_OBJECT] = { DT_APP_AREA_PIXELS, "Objet", "Clique l’objet à isoler" },
  [_BRUSH] = { DT_APP_AREA_BRUSH, "Pinceau", "Peins la zone sur la photo" },
  [_LINEAR] = { DT_APP_AREA_LINEAR, "Dégradé droit", "Glisse de l’effet plein vers l’effet nul" },
  [_RADIAL] = { DT_APP_AREA_RADIAL, "Dégradé rond", "Glisse du centre vers le bord" },
  [_LIGHT] = { DT_APP_AREA_LIGHT, "Lumière", NULL },
  [_COLOR] = { DT_APP_AREA_COLOR, "Couleur", "Clique la couleur à choisir" },
};

typedef enum _gesture_t
{
  _NONE = 0,
  _PAINT,
  _TRACE,  // a new gradient
  _HANDLE, // one of a gradient that is there
  _SLIDER,
} _gesture_t;

typedef enum _handle_t
{
  _FIRST = 0, // where it is full, or the center
  _SECOND,    // where it ends, or the right side
  _THIRD,     // between them, or the other side
} _handle_t;

// red, green, blue and white: coral is for what is to be looked at
static const double _colors[4][3] =
{
  { 0xe5 / 255.0, 0x48 / 255.0, 0x4d / 255.0 },
  { 0x35 / 255.0, 0xc2 / 255.0, 0x6b / 255.0 },
  { 0x4d / 255.0, 0x8d / 255.0, 0xf5 / 255.0 },
  { 0xf2 / 255.0, 0xf2 / 255.0, 0xf2 / 255.0 },
};

static struct
{
  // the panel
  GtkWidget *rows, *empty, *title, *tiles, *brush, *size, *soft, *erase;
  GtkWidget *lost, *card, *name, *how[3], *invert, *show_check, *dots[4], *changed_elsewhere;
  GtkWidget *light, *from, *to, *color, *reach;
  GtkWidget *settings, *sliders[DT_APP_LOCALS];
  GtkWidget *model, *model_text, *model_size, *model_get;
  gchar *rows_key; // what the rows show

  dt_imgid_t imgid;
  GList *masks;    // as they are in the history
  dt_mask_id_t chosen;
  _tool_t tool;
  int combine;     // dt_app_combine_t of what comes next, -1: a new mask
  gboolean same_brush; // the next stroke goes with the last ones
  gboolean shown, show_by_itself; // the zone
  gboolean handles_hidden;
  float brush_size, brush_soft;
  gboolean erasing;

  // the gesture under way
  _gesture_t gesture;
  dt_app_mask_t *live;     // the chosen one, as the gesture makes it
  gboolean zone_pending;
  guint32 values_pending;  // bits of dt_app_local_t
  GArray *stroke;          // u, v
  float trace[4];          // u, v where it began and where the pointer is
  double pressed_x, pressed_y;
  gboolean moving;
  int area;                // whose handle
  _handle_t handle;
  gint64 touched;
  guint timer;

  _tool_t model_for;   // the tool that asked for the model, or _NO_TOOL
  dt_mask_id_t model_mask; // for _AGAIN
  gboolean measuring, downloading, stop_download;
  gint64 model_bytes;  // 0: not known

  // for the tests
  gint64 applied;
  double write_ms, shown_ms, slowest_write_ms, slowest_shown_ms;
} _m = { .tool = _NO_TOOL, .combine = -1, .model_for = _NO_TOOL, .brush_size = 45.0f,
         .brush_soft = 50.0f };

static void _reload(void);

/* ---- what is chosen ---- */

static const dt_app_mask_t *_find(const dt_mask_id_t id)
{
  for(const GList *l = _m.masks; dt_is_valid_maskid(id) && l; l = g_list_next(l))
    if(((dt_app_mask_t *)l->data)->id == id) return l->data;
  return NULL;
}

// during a gesture the photo follows a little later
static const dt_app_mask_t *_chosen(void)
{
  return _m.live ? _m.live : _find(_m.chosen);
}

// the last area of that kind: the one that its sliders are about
static dt_app_area_t *_area_of(const dt_app_mask_t *m,
                               const dt_app_area_kind_t kind)
{
  for(int i = m && m->zone ? (int)m->zone->areas->len - 1 : -1; i >= 0; i--)
  {
    dt_app_area_t *a = g_ptr_array_index(m->zone->areas, i);
    if(a->kind == kind) return a;
  }
  return NULL;
}

static gboolean _has_lost(const dt_app_mask_t *m)
{
  for(guint i = 0; m->zone && i < m->zone->areas->len; i++)
    if(dt_app_find_is_lost(((dt_app_area_t *)g_ptr_array_index(m->zone->areas, i))->form)) return TRUE;
  return FALSE;
}

static gboolean _ends_with_brush(const dt_app_mask_t *m)
{
  if(!m || !m->zone || !m->zone->areas->len) return FALSE;
  return ((dt_app_area_t *)g_ptr_array_index(m->zone->areas, m->zone->areas->len - 1))->kind
         == DT_APP_AREA_BRUSH;
}

static int _color_index(void)
{
  return CLAMP(dt_conf_get_int(COLOR_KEY), 0, 3);
}

const double *dt_app_zone_color(void)
{
  return _colors[_color_index()];
}

/* ---- the panel follows ---- */

static void _choose(const dt_mask_id_t id);

static void _row_clicked(gpointer data)
{
  _choose(GPOINTER_TO_INT(data));
}

static void _eye_clicked(gpointer data)
{
  const dt_mask_id_t id = GPOINTER_TO_INT(data);
  const dt_app_mask_t *m = _find(id);
  if(m) dt_app_mask_set_off(id, !m->off);
  _reload();
}

static void _remove_mask(const dt_mask_id_t id)
{
  if(!dt_app_mask_remove(id)) return;
  if(id == _m.chosen)
  {
    _m.chosen = NO_MASKID;
    _m.tool = _NO_TOOL;
    _m.combine = -1;
  }
  _reload();
}

static void _trash_clicked(gpointer data)
{
  _remove_mask(GPOINTER_TO_INT(data));
}

static const char *_icon_of(const dt_app_mask_t *m)
{
  static const char *const icons[] =
  {
    [DT_APP_AREA_BRUSH] = DT_APP_ICON_BRUSH,
    [DT_APP_AREA_LINEAR] = DT_APP_ICON_GRADIENT_LINEAR,
    [DT_APP_AREA_RADIAL] = DT_APP_ICON_GRADIENT_RADIAL,
    [DT_APP_AREA_LIGHT] = DT_APP_ICON_LUMINANCE,
    [DT_APP_AREA_COLOR] = DT_APP_ICON_PICKER,
    [DT_APP_AREA_PIXELS] = DT_APP_ICON_OBJECT,
    [DT_APP_AREA_OTHER] = DT_APP_ICON_MASKS,
  };
  if(!m->zone || !m->zone->areas->len) return DT_APP_ICON_MASKS;
  const dt_app_area_t *a = g_ptr_array_index(m->zone->areas, 0);
  dt_app_find_t what;
  if(!dt_app_find_kind(a->form, &what)) return icons[a->kind];
  return what == DT_APP_FIND_SKY ? DT_APP_ICON_SKY
         : what == DT_APP_FIND_OBJECT ? DT_APP_ICON_OBJECT
         : a->inverse ? DT_APP_ICON_BACKGROUND : DT_APP_ICON_SUBJECT;
}

static GtkWidget *_row_new(const dt_app_mask_t *m,
                           const int index)
{
  const gpointer id = GINT_TO_POINTER(m->id);
  GtkWidget *choose = dt_app_button_new("", _row_clicked, id);
  gtk_container_remove(GTK_CONTAINER(choose), gtk_bin_get_child(GTK_BIN(choose)));
  GtkWidget *name = gtk_label_new(m->name);
  gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
  gtk_label_set_xalign(GTK_LABEL(name), 0.0);
  GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 9);
  dt_gui_box_add(content, dt_app_icon_new(_icon_of(m), 17), dt_gui_expand(name));
  if(_has_lost(m))
  {
    GtkWidget *lost = gtk_label_new("zone perdue");
    dt_gui_add_class(lost, "app-muted");
    dt_gui_box_add(content, lost);
  }
  gtk_container_add(GTK_CONTAINER(choose), content);
  dt_gui_add_class(choose, "app-masques-choix");
  atk_object_set_name(gtk_widget_get_accessible(choose), m->name);
  dt_app_button_set_active(choose, m->id == _m.chosen);

  GtkWidget *eye = dt_app_icon_button_new(m->off ? DT_APP_ICON_EYE_OFF : DT_APP_ICON_EYE,
                                          "Couper ou remettre ce masque", _eye_clicked, id);
  GtkWidget *trash = dt_app_icon_button_new(DT_APP_ICON_TRASH, "Supprimer ce masque",
                                            _trash_clicked, id);
  GtkWidget *widgets[] = { choose, eye, trash };
  static const char *const names[] = { "choix", "oeil", "supprimer" };
  for(int i = 0; i < 3; i++)
  {
    gchar *text = g_strdup_printf("app-masques-%s-%d", names[i], index);
    gtk_widget_set_name(widgets[i], text);
    g_free(text);
  }
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
  dt_gui_box_add(row, dt_gui_expand(choose), eye, trash);
  if(m->off) dt_gui_add_class(row, "app-masques-coupe");
  gtk_widget_show_all(row);
  return row;
}

static void _show_rows(void)
{
  // only when they would change: one of them may be under the pointer
  GString *key = g_string_new(NULL);
  for(const GList *l = _m.masks; l; l = g_list_next(l))
  {
    const dt_app_mask_t *m = l->data;
    g_string_append_printf(key, "%d %d %d %d %s %s\n", m->id, m->off, m->id == _m.chosen,
                           _has_lost(m), _icon_of(m), m->name);
  }
  if(!g_strcmp0(key->str, _m.rows_key))
  {
    g_string_free(key, TRUE);
    return;
  }
  g_free(_m.rows_key);
  _m.rows_key = g_string_free(key, FALSE);
  dt_gui_container_destroy_children(GTK_CONTAINER(_m.rows));
  int i = 0;
  for(const GList *l = _m.masks; l; l = g_list_next(l), i++)
    dt_gui_box_add(_m.rows, _row_new(l->data, i));
}

static void _show_model(void)
{
  static const struct { int tool; const char *tooltip; } all[] =
    { { _SUBJECT, NULL }, { _BACKGROUND, NULL }, { _OBJECT, OBJECT_TOOLTIP } };
  const gboolean none = dt_app_model_state() == DT_APP_MODEL_NONE;
  for(int i = 0; i < G_N_ELEMENTS(all); i++)
  {
    GtkWidget *tile = dt_app_choice_button(_m.tiles, all[i].tool);
    gtk_widget_set_sensitive(tile, !none);
    gtk_widget_set_tooltip_text(tile, none ? WITHOUT : all[i].tooltip);
  }
  gtk_widget_set_visible(_m.model, _m.model_for != _NO_TOOL);
  if(_m.model_for == _NO_TOOL) return;
  gtk_label_set_text(GTK_LABEL(_m.model_text), none
    ? WITHOUT ". Les autres outils marchent."
    : "Sujet, Fond et Objet ont besoin d’un modèle, à télécharger une seule fois. Il travaille sur "
      "ton ordinateur : tes photos ne partent nulle part.");
  gchar *size = _m.measuring ? g_strdup("Taille : un instant…")
    : _m.model_bytes ? g_strdup_printf("Taille : %d Mo", (int)ceil(_m.model_bytes / 1e6))
    : g_strdup("Taille inconnue : le site de téléchargement ne répond pas.");
  gtk_label_set_text(GTK_LABEL(_m.model_size), size);
  g_free(size);
  gtk_widget_set_visible(_m.model_size, !none);
  gtk_widget_set_visible(_m.model_get, !none);
  gtk_widget_set_sensitive(_m.model_get, !_m.measuring && !_m.downloading);
}

static void _show_panel(void)
{
  if(!_m.rows) return;
  _show_rows();
  const dt_app_mask_t *m = _chosen();
  gtk_widget_set_visible(_m.empty, !_m.masks);
  gtk_widget_set_visible(_m.rows, _m.masks != NULL);
  static const char *const titles[] = { "Ajouter : choisis un outil.", "Soustraire : choisis un outil.",
                                        "Croiser : choisis un outil." };
  gtk_label_set_text(GTK_LABEL(_m.title), _m.combine < 0 ? "Nouveau masque" : titles[_m.combine]);
  dt_app_choice_set(_m.tiles, _m.tool);
  _show_model();

  const dt_app_area_t *radial = _m.tool == _NO_TOOL ? _area_of(m, DT_APP_AREA_RADIAL) : NULL;
  const gboolean brush = _m.tool == _BRUSH;
  gtk_widget_set_visible(_m.brush, brush || radial);
  gtk_widget_set_visible(_m.size, brush);
  gtk_widget_set_visible(_m.erase, brush);
  float size[2] = { 1.0f, 1.0f }, n[DT_APP_AREA_NUMBERS];
  dt_app_mask_photo_size(size);
  const gboolean sliding = _m.gesture == _SLIDER;
  if(brush && !sliding)
  {
    dt_app_slider_set(_m.size, _m.brush_size);
    dt_app_slider_set(_m.soft, _m.brush_soft);
    dt_app_check_set(_m.erase, _m.erasing);
  }
  else if(radial && !sliding)
  {
    dt_app_area_get(radial, size, n);
    dt_app_slider_set(_m.soft, n[DT_APP_RADIAL_SOFT]);
  }

  gtk_widget_set_visible(_m.card, m != NULL);
  gtk_widget_set_visible(_m.settings, m != NULL);
  if(!m) return;
  if(!gtk_widget_has_focus(_m.name)) gtk_entry_set_text(GTK_ENTRY(_m.name), m->name);
  gtk_widget_set_visible(_m.changed_elsewhere, !m->zone);
  gtk_widget_set_visible(_m.lost, _has_lost(m));
  for(int i = 0; i < 3; i++)
  {
    gtk_widget_set_sensitive(_m.how[i], m->zone != NULL);
    dt_app_button_set_active(_m.how[i], _m.combine == i);
  }
  gtk_widget_set_sensitive(_m.invert, m->zone != NULL);
  dt_app_button_set_active(_m.invert, m->zone && m->zone->inverted);
  dt_app_check_set(_m.show_check, _m.shown);
  for(int i = 0; i < 4; i++) dt_app_button_set_active(_m.dots[i], i == _color_index());

  const dt_app_area_t *light = _area_of(m, DT_APP_AREA_LIGHT);
  const dt_app_area_t *color = _area_of(m, DT_APP_AREA_COLOR);
  gtk_widget_set_visible(_m.light, light != NULL);
  gtk_widget_set_visible(_m.color, color != NULL);
  if(sliding) return;
  if(light)
  {
    dt_app_area_get(light, size, n);
    dt_app_slider_set(_m.from, n[DT_APP_LIGHT_FROM]);
    dt_app_slider_set(_m.to, n[DT_APP_LIGHT_TO]);
  }
  if(color)
  {
    dt_app_area_get(color, size, n);
    dt_app_slider_set(_m.reach, n[DT_APP_COLOR_REACH]);
  }
  for(int i = 0; i < DT_APP_LOCALS; i++)
  {
    dt_app_slider_set(_m.sliders[i], m->v[i]);
    dt_app_slider_set_note(_m.sliders[i], m->elsewhere[i] ? "Réglé dans darktable" : NULL);
  }
}

static const char *const _over = "Recherche arrêtée : son masque n’existe plus";

// it was for a mask that is not there any more
static gboolean _is_over(const dt_app_find_request_t *request)
{
  return dt_is_valid_maskid(request->to) && !_find(request->to);
}

static void _found(const dt_app_find_request_t *request,
                   const dt_app_find_end_t end,
                   dt_masks_form_t *form);

static void _reload(void)
{
  dt_app_masks_free(_m.masks);
  _m.masks = dt_app_masks_list();
  if(_m.imgid == dt_app_photo() && dt_app_find_cancel(_found, _is_over)) dt_app_toast(_over);
  if(!_find(_m.chosen))
  {
    _m.chosen = NO_MASKID;
    _m.combine = -1;
    _m.same_brush = FALSE;
  }
  _show_panel();
  dt_app_canvas_redraw();
}

/* ---- the zone on the photo ---- */

static void _show_zone(const gboolean show,
                       const gboolean by_itself)
{
  _m.shown = show;
  _m.show_by_itself = show && by_itself;
  if(_m.show_check) dt_app_check_set(_m.show_check, show);
  dt_app_canvas_redraw();
}

// one sees what one draws, but not over a setting being made
static void _zone_changes(void)
{
  if(!_m.shown) _show_zone(TRUE, TRUE);
}

static void _setting_changes(void)
{
  if(_m.shown && _m.show_by_itself) _show_zone(FALSE, FALSE);
}

/* ---- a gesture on the chosen mask: the photo follows it ---- */

static void _applied(const gint64 start)
{
  _m.applied = g_get_monotonic_time();
  _m.write_ms = (_m.applied - start) / 1000.0;
  _m.slowest_write_ms = MAX(_m.slowest_write_ms, _m.write_ms);
}

static void _apply(void)
{
  if(!_m.live || (!_m.zone_pending && !_m.values_pending)) return;
  const gint64 start = g_get_monotonic_time();
  if(_m.zone_pending) dt_app_mask_set_zone(_m.live->id, _m.live->zone);
  for(int i = 0; i < DT_APP_LOCALS; i++)
    if(_m.values_pending & (1u << i)) dt_app_mask_set(_m.live->id, i, _m.live->v[i]);
  _m.zone_pending = FALSE;
  _m.values_pending = 0;
  _applied(start);
}

static void _drop(void)
{
  if(_m.timer) g_source_remove(_m.timer);
  _m.timer = 0;
  dt_app_mask_free(_m.live);
  _m.live = NULL;
  _m.zone_pending = FALSE;
  _m.values_pending = 0;
}

static void _finish(void)
{
  if(!_m.live) return;
  _apply();
  dt_app_masks_end();
  _drop();
  _m.gesture = _NONE;
  _reload();
}

static gboolean _follow(gpointer data)
{
  const dt_develop_t *dev = darktable.develop;
  const gint64 idle = g_get_monotonic_time() - _m.touched;
  // a computation that is started again at each move never ends
  const gboolean ready = dev->full.pipe && dev->full.pipe->status == DT_DEV_PIXELPIPE_VALID;
  if(ready || idle > 150000) _apply();
  // a slider brought back to its first value says nothing at its end
  if(_m.gesture == _SLIDER && idle > 700000 && !darktable.control->button_down)
  {
    _m.timer = 0;
    _finish();
    return G_SOURCE_REMOVE;
  }
  return G_SOURCE_CONTINUE;
}

static gboolean _begin(const _gesture_t gesture)
{
  if(_m.gesture == gesture && _m.live) return TRUE;
  _finish();
  const dt_app_mask_t *m = _find(_m.chosen);
  if(!m) return FALSE;
  _m.live = g_new(dt_app_mask_t, 1);
  *_m.live = *m;
  _m.live->zone = m->zone ? dt_app_zone_copy(m->zone) : NULL;
  _m.gesture = gesture;
  dt_app_masks_begin();
  _m.timer = g_timeout_add(30, _follow, NULL);
  return TRUE;
}

static void _touched(void)
{
  _m.touched = g_get_monotonic_time();
  dt_app_canvas_redraw();
}

static void _photo_shown(gpointer instance,
                         gpointer data)
{
  if(!_m.applied) return;
  _m.shown_ms = (g_get_monotonic_time() - _m.applied) / 1000.0;
  _m.slowest_shown_ms = MAX(_m.slowest_shown_ms, _m.shown_ms);
  _m.applied = 0;
}

/* ---- masks and areas ---- */

static void _choose(const dt_mask_id_t id)
{
  _finish();
  _m.chosen = id;
  _m.combine = -1;
  // a mask painted by hand is there to be painted
  _m.same_brush = _ends_with_brush(_find(id));
  _m.tool = _m.same_brush ? _BRUSH : _NO_TOOL;
  _reload();
}

// named after the tool
static void _new_mask(const _tool_t tool,
                      const dt_app_zone_t *zone)
{
  GList *names = NULL;
  for(const GList *l = _m.masks; l; l = g_list_next(l))
    names = g_list_prepend(names, ((dt_app_mask_t *)l->data)->name);
  gchar *name = dt_app_mask_new_name(_tools[tool].name, names);
  _m.chosen = dt_app_mask_add(name, zone);
  if(!dt_is_valid_maskid(_m.chosen))
    dt_app_error("Le masque n’a pas pu être créé", NULL, NULL, NULL);
  g_free(name);
  g_list_free(names);
}

// what was just made: an area of those numbers, or a shape found in the photo,
// that is taken. In a new mask, or with the one called to
static void _place(const _tool_t tool,
                   const int combine,
                   const dt_mask_id_t to,
                   const float numbers[DT_APP_AREA_NUMBERS],
                   dt_masks_form_t *form)
{
  float size[2];
  if(!dt_app_mask_photo_size(size))
  {
    if(form) dt_masks_free_form(form);
    return;
  }
  const gint64 start = g_get_monotonic_time();
  const dt_app_mask_t *m = combine >= 0 ? _find(to) : NULL;
  const gboolean with = m && m->zone;
  dt_app_zone_t *zone = with ? dt_app_zone_copy(m->zone) : dt_app_zone_new();
  const dt_app_combine_t how = with ? combine : DT_APP_COMBINE_ADD;
  if(form)
  {
    dt_app_area_t *a = dt_app_zone_add_form(zone, how, form);
    if(tool == _BACKGROUND) a->inverse = !a->inverse;
  }
  else
    dt_app_zone_add(zone, _tools[tool].kind, how, numbers, size);
  if(with)
  {
    dt_app_mask_set_zone(m->id, zone);
    _m.chosen = m->id;
  }
  else
    _new_mask(tool, zone);
  dt_app_zone_free(zone);
  _applied(start);
  _m.combine = -1;
  _m.tool = _NO_TOOL;
  _m.same_brush = FALSE;
  _zone_changes();
  _reload();
}

static void _add_area(const _tool_t tool,
                      const float numbers[DT_APP_AREA_NUMBERS])
{
  _place(tool, _m.combine, _m.chosen, numbers, NULL);
}

/* ---- what the app finds ---- */

// what a mask had lost, in its place. One of them may be there several times
static void _put_again(const dt_app_find_request_t *request,
                       dt_masks_form_t *form)
{
  const dt_app_mask_t *m = _find(request->to);
  dt_app_zone_t *zone = m && m->zone ? dt_app_zone_copy(m->zone) : NULL;
  int count = 0;
  gboolean same = FALSE;
  for(guint i = 0; zone && i < zone->areas->len; i++)
  {
    dt_app_area_t *a = g_ptr_array_index(zone->areas, i);
    dt_app_find_t what;
    float u = 0.0f, v = 0.0f;
    if(!dt_app_find_kind(a->form, &what) || what != request->what) continue;
    if(!dt_app_find_is_lost(a->form))
    {
      // the same pixels have the same name: being written was enough
      const dt_dtdata_ref_t *old = dt_masks_pixel_ref(a->form), *new = dt_masks_pixel_ref(form);
      same = same || !strncmp(old->entry, new->entry, sizeof(old->entry));
      continue;
    }
    dt_app_find_place(a->form, &u, &v);
    if(u != request->u || v != request->v || a->inverse != request->rest) continue;
    dt_app_area_set_form(a, dt_masks_dup_masks_form(form));
    count++;
  }
  dt_masks_free_form(form);
  if(count ? dt_app_mask_set_zone(request->to, zone) : same)
  {
    dt_app_toast("Zone refaite");
    // it may be the same shape for darktable, that keeps the photo without it
    dt_dev_reprocess_center(darktable.develop, 0);
    dt_dev_reprocess_preview(darktable.develop, 0);
  }
  if(zone) dt_app_zone_free(zone);
  _reload();
}

static void _found(const dt_app_find_request_t *request,
                   const dt_app_find_end_t end,
                   dt_masks_form_t *form)
{
  static const char *const nothing[] =
  {
    [DT_APP_FIND_SUBJECT] = "Pas de sujet net sur cette photo",
    [DT_APP_FIND_SKY] = "Pas de ciel repéré sur cette photo",
    [DT_APP_FIND_OBJECT] = "Aucun objet net à cet endroit",
  };
  static const char *const done[] = { "Sujet isolé", "Ciel isolé", "Fond isolé", "Objet isolé" };
  if(end == DT_APP_FIND_NOTHING) dt_app_toast(nothing[request->what]);
  if(!form) return;
  if(_is_over(request))
  {
    dt_masks_free_form(form);
    dt_app_toast(_over);
    return;
  }
  // a gesture may be under way: it was asked for before
  _finish();
  if(request->tag == _AGAIN)
  {
    _put_again(request, form);
    return;
  }
  _place(request->tag, request->how, request->to, NULL, form);
  dt_app_toast(done[request->tag]);
}

static void _look_for(const _tool_t tool,
                      const float u,
                      const float v)
{
  const dt_app_find_request_t request =
  {
    .what = tool == _SKY ? DT_APP_FIND_SKY : tool == _OBJECT ? DT_APP_FIND_OBJECT
                                                             : DT_APP_FIND_SUBJECT,
    .u = u,
    .v = v,
    .rest = (tool == _BACKGROUND) != (_m.combine == DT_APP_COMBINE_SUBTRACT),
    .tag = tool,
    .how = _m.combine,
    // nothing is chosen any more once the first of two new masks is there
    .to = _m.combine < 0 ? NO_MASKID : _m.chosen,
  };
  dt_app_find(&request, _found);
}

static void _look_again(const dt_mask_id_t id);

static void _use_model_tool(const _tool_t tool);

static gboolean _measured(gpointer data)
{
  _m.measuring = FALSE;
  _show_panel();
  return G_SOURCE_REMOVE;
}

static int32_t _measure_job(dt_job_t *job)
{
  _m.model_bytes = dt_app_model_size();
  g_main_context_invoke(NULL, _measured, NULL);
  return 0;
}

typedef struct _download_t
{
  guint progress;
  gchar *error;
} _download_t;

static void _downloaded_part(const double done,
                             gpointer data)
{
  dt_app_progress_set(((_download_t *)data)->progress, done);
}

static void _get_model(gpointer data);

static gboolean _downloaded(gpointer data)
{
  _download_t *d = data;
  _tool_t tool = _m.model_for;
  dt_app_progress_end(d->progress);
  _m.downloading = FALSE;
  if(d->error)
  {
    if(!_m.stop_download)
      dt_app_error("Le modèle n’a pas pu être téléchargé", d->error, _get_model, NULL);
  }
  else
  {
    _m.model_for = _NO_TOOL;
    dt_app_toast("Modèle prêt");
    // what was asked for at first
    if(dt_app_view() != DT_APP_PHOTO) tool = _NO_TOOL;
    if(tool == _AGAIN) _look_again(_m.model_mask);
    else if(tool != _NO_TOOL) _use_model_tool(tool);
  }
  _show_panel();
  g_free(d->error);
  g_free(d);
  return G_SOURCE_REMOVE;
}

static int32_t _download_job(dt_job_t *job)
{
  _download_t *d = g_new(_download_t, 1);
  *d = *(_download_t *)dt_control_job_get_params(job);
  d->error = dt_app_model_download(_downloaded_part, d, &_m.stop_download);
  g_main_context_invoke(NULL, _downloaded, d);
  return 0;
}

static void _stop_download(gpointer data)
{
  _m.stop_download = TRUE;
}

static void _get_model(gpointer data)
{
  dt_job_t *job = _m.downloading ? NULL : dt_control_job_create(_download_job, "app: get the model");
  if(!job) return;
  _m.downloading = TRUE;
  _m.stop_download = FALSE;
  _download_t *d = g_new0(_download_t, 1);
  d->progress = dt_app_progress_start("Téléchargement du modèle…", _stop_download, NULL);
  dt_control_job_set_params(job, d, g_free);
  dt_control_add_job(DT_JOB_QUEUE_USER_BG, job);
  _show_panel();
}

// FALSE: it was told in the panel what is missing
static gboolean _has_model(const _tool_t tool)
{
  const dt_app_model_state_t state = dt_app_model_state();
  if(state == DT_APP_MODEL_READY) return TRUE;
  _m.model_for = tool;
  if(state == DT_APP_MODEL_MISSING && !_m.model_bytes && !_m.measuring)
  {
    dt_job_t *job = dt_control_job_create(_measure_job, "app: size of the model");
    if(job)
    {
      _m.measuring = TRUE;
      dt_control_add_job(DT_JOB_QUEUE_USER_BG, job);
    }
  }
  return FALSE;
}

static void _look_again(const dt_mask_id_t id)
{
  const dt_app_mask_t *m = _find(id);
  _m.model_for = _NO_TOOL;
  gboolean known = FALSE;
  for(guint i = 0; m && m->zone && i < m->zone->areas->len; i++)
  {
    const dt_app_area_t *a = g_ptr_array_index(m->zone->areas, i);
    dt_app_find_request_t request = { .rest = a->inverse, .tag = _AGAIN, .to = id };
    if(!dt_app_find_is_lost(a->form) || !dt_app_find_kind(a->form, &request.what)) continue;
    dt_app_find_place(a->form, &request.u, &request.v);
    known = TRUE;
    if(request.what != DT_APP_FIND_SKY && !_has_model(_AGAIN))
      _m.model_mask = id;
    else
      dt_app_find(&request, _found);
  }
  if(!known) dt_app_toast("Cette zone a été faite dans darktable : refais-la là-bas");
  _show_panel();
}

static void _again_clicked(gpointer data)
{
  _finish();
  _look_again(_m.chosen);
}

/* ---- the panel ---- */

static void _tool_chosen(const int index,
                         gpointer data)
{
  _finish();
  _m.same_brush = FALSE;
  _m.model_for = _NO_TOOL;
  if(index != _OBJECT && index < _BRUSH)
  {
    // one click is enough, and nothing is in hand after it
    _m.tool = _NO_TOOL;
    if(index == _SKY || _has_model(index)) _look_for(index, 0.0f, 0.0f);
    _reload();
    return;
  }
  if(index == _OBJECT && !_has_model(index))
  {
    _m.tool = _NO_TOOL;
    _reload();
    return;
  }
  _m.tool = index;
  if(index == _LIGHT)
  {
    const float numbers[DT_APP_AREA_NUMBERS] = { 60.0f, 100.0f };
    _add_area(_LIGHT, numbers);
    return;
  }
  if(_m.combine < 0) _m.chosen = NO_MASKID;
  if(_tools[index].toast) dt_app_toast(_tools[index].toast);
  _reload();
}

static void _use_model_tool(const _tool_t tool)
{
  _tool_chosen(tool, NULL);
}

static void _combine_clicked(gpointer data)
{
  _finish();
  const int how = GPOINTER_TO_INT(data);
  _m.combine = _m.combine == how ? -1 : how;
  _m.tool = _NO_TOOL;
  _m.same_brush = FALSE;
  _show_panel();
  dt_app_canvas_redraw();
}

static void _invert_clicked(gpointer data)
{
  _finish();
  const dt_app_mask_t *m = _find(_m.chosen);
  if(!m || !m->zone) return;
  dt_app_zone_t *zone = dt_app_zone_copy(m->zone);
  zone->inverted = !zone->inverted;
  dt_app_mask_set_zone(m->id, zone);
  dt_app_zone_free(zone);
  _zone_changes();
  _reload();
}

static void _show_toggled(const int on,
                          gpointer data)
{
  _show_zone(on, FALSE);
}

static void _dot_clicked(gpointer data)
{
  dt_conf_set_int(COLOR_KEY, GPOINTER_TO_INT(data));
  _show_zone(TRUE, FALSE);
  _show_panel();
}

static void _rename(void)
{
  const dt_app_mask_t *m = _find(_m.chosen);
  if(!m) return;
  const char *text = gtk_entry_get_text(GTK_ENTRY(_m.name));
  if(!strcmp(text, m->name)) return;
  _finish();
  if(!dt_app_mask_rename(_m.chosen, text)) gtk_entry_set_text(GTK_ENTRY(_m.name), m->name);
  _reload();
}

static void _name_done(GtkEntry *entry,
                       gpointer data)
{
  // the end of the focus keeps it
  dt_app_release_focus();
}

static void _name_left(GtkEventController *controller,
                       gpointer data)
{
  _rename();
}

static gboolean _name_key(GtkEventControllerKey *controller,
                          guint keyval,
                          guint keycode,
                          GdkModifierType state,
                          gpointer data)
{
  if(keyval != GDK_KEY_Escape) return FALSE;
  const dt_app_mask_t *m = _find(_m.chosen);
  if(m) gtk_entry_set_text(GTK_ENTRY(_m.name), m->name);
  dt_app_release_focus();
  return TRUE;
}

static void _erase_toggled(const int on,
                           gpointer data)
{
  _m.erasing = on;
  dt_app_canvas_redraw();
}

static void _brush_slid(GtkWidget *slider,
                        gpointer data)
{
  const float value = dt_app_slider_get(slider);
  if(_m.tool == _BRUSH)
  {
    if(slider == _m.size) _m.brush_size = value;
    else _m.brush_soft = value;
    dt_app_canvas_redraw();
    return;
  }
  if(slider != _m.soft || !_begin(_SLIDER)) return;
  dt_app_area_t *radial = _area_of(_m.live, DT_APP_AREA_RADIAL);
  float size[2], n[DT_APP_AREA_NUMBERS];
  if(!radial || !dt_app_mask_photo_size(size) || !dt_app_area_get(radial, size, n)) return;
  n[DT_APP_RADIAL_SOFT] = value;
  dt_app_area_set(radial, n, size);
  _m.zone_pending = TRUE;
  _zone_changes();
  _touched();
}

static void _range_slid(GtkWidget *slider,
                        gpointer data)
{
  if(!_begin(_SLIDER)) return;
  dt_app_area_t *a = _area_of(_m.live, slider == _m.reach ? DT_APP_AREA_COLOR : DT_APP_AREA_LIGHT);
  float size[2], n[DT_APP_AREA_NUMBERS];
  if(!a || !dt_app_mask_photo_size(size) || !dt_app_area_get(a, size, n)) return;
  const float value = dt_app_slider_get(slider);
  if(slider == _m.reach)
    n[DT_APP_COLOR_REACH] = value;
  else
  {
    n[slider == _m.from ? DT_APP_LIGHT_FROM : DT_APP_LIGHT_TO] = value;
    // the one that is moved pushes the other
    if(n[DT_APP_LIGHT_FROM] > n[DT_APP_LIGHT_TO])
    {
      n[slider == _m.from ? DT_APP_LIGHT_TO : DT_APP_LIGHT_FROM] = value;
      dt_app_slider_set(slider == _m.from ? _m.to : _m.from, value);
    }
  }
  dt_app_area_set(a, n, size);
  _m.zone_pending = TRUE;
  _zone_changes();
  _touched();
}

static void _setting_slid(GtkWidget *slider,
                          gpointer data)
{
  if(!_begin(_SLIDER)) return;
  const int i = GPOINTER_TO_INT(data);
  _m.live->v[i] = dt_app_slider_get(slider);
  _m.values_pending |= 1u << i;
  _setting_changes();
  _touched();
}

static void _slid_end(GtkWidget *slider,
                      gpointer data)
{
  if(_m.gesture == _SLIDER) _finish();
}

static GtkWidget *_named(GtkWidget *widget,
                         const char *name)
{
  gchar *text = g_strdup_printf("app-masques-%s", name);
  gtk_widget_set_name(widget, text);
  g_free(text);
  return widget;
}

static GtkWidget *_connected(GtkWidget *slider,
                             const char *name,
                             GCallback changed,
                             const int data)
{
  g_signal_connect_data(slider, "value-changed", changed, GINT_TO_POINTER(data), NULL, 0);
  g_signal_connect(G_OBJECT(slider), "value-committed", G_CALLBACK(_slid_end), NULL);
  return _named(slider, name);
}

static GtkWidget *_slider(const char *name,
                          const char *label,
                          const double min,
                          const double max,
                          const double value,
                          const char *unit,
                          GCallback changed)
{
  return _connected(dt_app_slider_new(label, min, max, 1.0, value, 0, FALSE, unit), name, changed, 0);
}

static gboolean _dot_draw(GtkWidget *area,
                          cairo_t *cr,
                          gpointer data)
{
  const double *color = _colors[GPOINTER_TO_INT(data)];
  const double x = gtk_widget_get_allocated_width(area) / 2.0;
  const double y = gtk_widget_get_allocated_height(area) / 2.0;
  cairo_set_source_rgb(cr, color[0], color[1], color[2]);
  cairo_arc(cr, x, y, 7.0, 0.0, 2.0 * G_PI);
  cairo_fill(cr);
  return FALSE;
}

static GtkWidget *_card_new(void)
{
  _m.name = _named(gtk_entry_new(), "nom");
  gtk_entry_set_width_chars(GTK_ENTRY(_m.name), 8);
  atk_object_set_name(gtk_widget_get_accessible(_m.name), "Nom du masque");
  g_signal_connect(G_OBJECT(_m.name), "activate", G_CALLBACK(_name_done), NULL);
  dt_gui_connect_focus(_m.name, NULL, _name_left, NULL);
  dt_gui_connect_key(_m.name, _name_key, NULL);

  static const char *const labels[] = { "Ajouter", "Soustraire", "Croiser" };
  static const char *const ids[] = { "ajouter", "soustraire", "croiser" };
  for(int i = 0; i < 3; i++)
    _m.how[i] = _named(dt_app_button_new(labels[i], _combine_clicked, GINT_TO_POINTER(i)), ids[i]);
  _m.invert = _named(dt_app_button_new("Inverser", _invert_clicked, NULL), "inverser");
  GtkWidget *first = dt_app_row_new(_m.how[0], _m.how[1], NULL);
  GtkWidget *second = dt_app_row_new(_m.how[2], _m.invert, NULL);
  gtk_box_set_homogeneous(GTK_BOX(first), TRUE);
  gtk_box_set_homogeneous(GTK_BOX(second), TRUE);

  _m.show_check = _named(dt_app_check_new("Afficher la zone", FALSE, _show_toggled, NULL), "zone");
  GtkWidget *dots = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
  static const char *const colors[] = { "Zone en rouge", "Zone en vert", "Zone en bleu",
                                        "Zone en blanc" };
  for(int i = 0; i < 4; i++)
  {
    _m.dots[i] = dt_app_icon_button_new(DT_APP_ICON_MASKS, colors[i], _dot_clicked,
                                        GINT_TO_POINTER(i));
    gtk_container_remove(GTK_CONTAINER(_m.dots[i]), gtk_bin_get_child(GTK_BIN(_m.dots[i])));
    GtkWidget *area = gtk_drawing_area_new();
    gtk_widget_set_size_request(area, 18, 18);
    g_signal_connect_data(area, "draw", G_CALLBACK(_dot_draw), GINT_TO_POINTER(i), NULL, 0);
    gtk_container_add(GTK_CONTAINER(_m.dots[i]), area);
    gchar *name = g_strdup_printf("couleur-%d", i);
    _named(_m.dots[i], name);
    g_free(name);
    dt_gui_add_class(_m.dots[i], "app-masques-point");
    dt_gui_box_add(dots, _m.dots[i]);
  }
  _m.changed_elsewhere = _named(dt_app_text_new("Zone modifiée dans darktable", DT_APP_TEXT_MUTED),
                                "ailleurs");

  _m.lost = dt_gui_vbox(_named(dt_app_text_new("Le fichier de cette zone n’est plus à côté de la photo : "
                                               "ce masque n’a pas d’effet.", DT_APP_TEXT_NORMAL), "perdue"),
                        _named(dt_app_button_new("Refaire", _again_clicked, NULL), "refaire"));
  gtk_box_set_spacing(GTK_BOX(_m.lost), 7);

  GCallback range = G_CALLBACK(_range_slid);
  _m.from = _slider("de", "De", 0, 100, 60, "%", range);
  _m.to = _slider("a", "À", 0, 100, 100, "%", range);
  _m.light = dt_gui_vbox(_m.from, _m.to);
  _m.reach = _slider("etendue", "Étendue", 1, 100, 40, NULL, range);
  _m.color = dt_gui_vbox(_m.reach);

  GtkWidget *card = _named(dt_app_card_new(), "carte");
  gtk_box_set_spacing(GTK_BOX(card), 7);
  dt_gui_box_add(card, _m.name, _m.changed_elsewhere, _m.lost, first, second, _m.show_check, dots, _m.light,
                 _m.color);
  return card;
}

static GtkWidget *_settings_new(void)
{
  static const struct { const char *name; dt_app_setting_t like; } sliders[DT_APP_LOCALS] =
  {
    [DT_APP_LOCAL_EXPOSURE] = { "exposition", DT_APP_SET_EXPOSURE },
    [DT_APP_LOCAL_CONTRAST] = { "contraste", DT_APP_SET_CONTRAST },
    [DT_APP_LOCAL_HIGHLIGHTS] = { "hautes-lumieres", DT_APP_SET_HIGHLIGHTS },
    [DT_APP_LOCAL_SHADOWS] = { "ombres", DT_APP_SET_SHADOWS },
    [DT_APP_LOCAL_TEMPERATURE] = { "temperature", DT_APP_SETTINGS },
    [DT_APP_LOCAL_SATURATION] = { "saturation", DT_APP_SET_SATURATION },
    [DT_APP_LOCAL_TEXTURE] = { "texture", DT_APP_SET_TEXTURE },
    [DT_APP_LOCAL_CLARITY] = { "clarte", DT_APP_SET_CLARITY },
  };
  GtkWidget *section = _named(dt_app_section_new("masques/reglages", "Réglages du masque", TRUE),
                              "reglages");
  GtkWidget *body = dt_app_section_body(section);
  for(int i = 0; i < DT_APP_LOCALS; i++)
  {
    GtkWidget *slider;
    if(sliders[i].like == DT_APP_SETTINGS)
    {
      slider = dt_app_slider_new("Température", -100, 100, 1, 0, 0, TRUE, NULL);
      GdkRGBA colors[3];
      gdk_rgba_parse(&colors[0], "#4a78c0");
      gdk_rgba_parse(&colors[1], "#8a8a8a");
      gdk_rgba_parse(&colors[2], "#d0b04a");
      dt_app_slider_set_gradient(slider, colors, 3);
    }
    else
    {
      const dt_app_setting_info_t *info = dt_app_setting_info(sliders[i].like);
      slider = dt_app_slider_new(info->label, info->min, info->max, info->step, 0, info->digits,
                                 TRUE, info->unit);
    }
    _m.sliders[i] = _connected(slider, sliders[i].name, G_CALLBACK(_setting_slid), i);
    dt_gui_box_add(body, slider);
  }
  return section;
}

static GtkWidget *_build(void)
{
  _m.empty = _named(dt_app_text_new("Choisis ce que tu veux régler à part.", DT_APP_TEXT_MUTED),
                    "vide");
  _m.rows = _named(gtk_box_new(GTK_ORIENTATION_VERTICAL, 3), "liste");
  _m.title = _named(dt_app_text_new("", DT_APP_TEXT_SECTION), "titre");
  static const dt_app_tile_t tiles[_TOOLS] =
  {
    [_SUBJECT] = { DT_APP_ICON_SUBJECT, "Sujet" },
    [_SKY] = { DT_APP_ICON_SKY, "Ciel" },
    [_BACKGROUND] = { DT_APP_ICON_BACKGROUND, "Fond" },
    [_OBJECT] = { DT_APP_ICON_OBJECT, "Objet", OBJECT_TOOLTIP },
    [_BRUSH] = { DT_APP_ICON_BRUSH, "Pinceau", "Pinceau (B)" },
    [_LINEAR] = { DT_APP_ICON_GRADIENT_LINEAR, "Dégradé droit", "Dégradé droit (L)" },
    [_RADIAL] = { DT_APP_ICON_GRADIENT_RADIAL, "Dégradé rond", "Dégradé rond (R)" },
    [_LIGHT] = { DT_APP_ICON_LUMINANCE, "Lumière", "Plage de lumière" },
    [_COLOR] = { DT_APP_ICON_PICKER, "Couleur", "Plage de couleur" },
  };
  _m.tiles = _named(dt_app_tiles_new(tiles, _TOOLS, -1, _tool_chosen, NULL), "outils");
  _named(dt_app_choice_button(_m.tiles, _SUBJECT), "sujet");
  _m.model_text = _named(dt_app_text_new("", DT_APP_TEXT_NORMAL), "modele-texte");
  _m.model_size = _named(dt_app_text_new("", DT_APP_TEXT_MUTED), "modele-taille");
  _m.model_get = _named(dt_app_button_new("Télécharger", _get_model, NULL), "modele-telecharger");
  _m.model = _named(dt_app_card_new(), "modele");
  gtk_box_set_spacing(GTK_BOX(_m.model), 7);
  dt_gui_box_add(_m.model, _m.model_text, _m.model_size, _m.model_get);
  GCallback brush = G_CALLBACK(_brush_slid);
  _m.size = _slider("taille", "Taille du pinceau", 1, DT_APP_BRUSH_MAX, _m.brush_size, NULL, brush);
  _m.soft = _slider("douceur", "Douceur du bord", 0, 100, _m.brush_soft, NULL, brush);
  _m.erase = _named(dt_app_check_new("Gomme", FALSE, _erase_toggled, NULL), "gomme");
  _m.brush = dt_gui_vbox(_m.size, _m.soft, _m.erase);
  _m.card = _card_new();

  GtkWidget *pad = dt_app_pad_new();
  dt_gui_box_add(pad, _m.empty, _m.rows, _m.title, _m.tiles, _m.model, _m.brush, _m.card);
  _m.settings = _settings_new();
  GtkWidget *panel = dt_gui_vbox(pad, _m.settings);
  dt_gui_add_class(panel, "app-masques");
  gtk_widget_show_all(panel);
  // shown by _show_panel() only
  GtkWidget *alone[] = { _m.empty, _m.rows, _m.brush, _m.size, _m.erase, _m.card, _m.settings,
                         _m.light, _m.color, _m.changed_elsewhere, _m.lost, _m.model, _m.model_size,
                         _m.model_get };
  for(int i = 0; i < G_N_ELEMENTS(alone); i++) gtk_widget_set_no_show_all(alone[i], TRUE);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_UI_PIPE_FINISHED, _photo_shown, NULL);
  _show_panel();
  return panel;
}

/* ---- places on the photo ---- */

// the three handles of a gradient, in the view; FALSE if it has none
static gboolean _handles(const dt_app_area_t *a,
                         float at[6])
{
  float size[2], n[DT_APP_AREA_NUMBERS];
  if((a->kind != DT_APP_AREA_LINEAR && a->kind != DT_APP_AREA_RADIAL)
     || !dt_app_mask_photo_size(size) || !dt_app_area_get(a, size, n))
    return FALSE;
  if(a->kind == DT_APP_AREA_LINEAR)
  {
    memcpy(at, n, 4 * sizeof(float));
    at[4] = 0.5f * (n[0] + n[2]);
    at[5] = 0.5f * (n[1] + n[3]);
  }
  else
  {
    const float side = MIN(size[0], size[1]), v = n[DT_APP_RADIAL_ANGLE] * M_PI_F / 180.0f;
    const float x = side / size[0], y = side / size[1];
    at[0] = n[DT_APP_RADIAL_U];
    at[1] = n[DT_APP_RADIAL_V];
    at[2] = at[0] + n[DT_APP_RADIAL_RX] * cosf(v) * x;
    at[3] = at[1] + n[DT_APP_RADIAL_RX] * sinf(v) * y;
    at[4] = at[0] - n[DT_APP_RADIAL_RY] * sinf(v) * x;
    at[5] = at[1] + n[DT_APP_RADIAL_RY] * cosf(v) * y;
  }
  return dt_app_photo_to_view(at, 3);
}

static gboolean _handles_shown(const dt_app_mask_t *m)
{
  return m && m->zone && !m->off && _m.tool == _NO_TOOL && !_m.handles_hidden;
}

static gboolean _handle_at(const dt_app_pointer_t *p,
                           int *area,
                           _handle_t *handle)
{
  const dt_app_mask_t *m = _chosen();
  if(!_handles_shown(m)) return FALSE;
  double nearest = TOUCH;
  for(guint i = 0; i < m->zone->areas->len; i++)
  {
    float at[6];
    if(!_handles(g_ptr_array_index(m->zone->areas, i), at)) continue;
    for(int h = 0; h < 3; h++)
    {
      const double d = hypot(p->x - at[2 * h], p->y - at[2 * h + 1]);
      if(d >= nearest) continue;
      nearest = d;
      *area = i;
      *handle = h;
    }
  }
  return nearest < TOUCH;
}

// a gradient as traced, FALSE as long as it is too small to be meant
static gboolean _traced(float numbers[DT_APP_AREA_NUMBERS])
{
  float size[2];
  if(!_m.moving || !dt_app_mask_photo_size(size)) return FALSE;
  if(_m.tool == _LINEAR)
  {
    memcpy(numbers, _m.trace, 4 * sizeof(float));
    return TRUE;
  }
  const float side = MIN(size[0], size[1]);
  numbers[DT_APP_RADIAL_U] = _m.trace[0];
  numbers[DT_APP_RADIAL_V] = _m.trace[1];
  numbers[DT_APP_RADIAL_RX] = MAX(fabsf(_m.trace[2] - _m.trace[0]) * size[0] / side, 0.01f);
  numbers[DT_APP_RADIAL_RY] = MAX(fabsf(_m.trace[3] - _m.trace[1]) * size[1] / side, 0.01f);
  numbers[DT_APP_RADIAL_SOFT] = 50.0f;
  numbers[DT_APP_RADIAL_ANGLE] = 0.0f;
  return TRUE;
}

/* ---- the mouse ---- */

static float _radius(void)
{
  return dt_app_brush_radius(_m.brush_size);
}

static void _add_stroke_point(const dt_app_pointer_t *p)
{
  const float at[2] = { p->u, p->v };
  g_array_append_vals(_m.stroke, at, 2);
}

static gboolean _pressed(const dt_app_pointer_t *p)
{
  if(p->button != GDK_BUTTON_PRIMARY) return FALSE;
  _finish();
  _m.pressed_x = p->x;
  _m.pressed_y = p->y;
  _m.moving = FALSE;
  if(_handle_at(p, &_m.area, &_m.handle)) return _begin(_HANDLE);
  if(_m.tool == _NO_TOOL || !p->on_photo) return FALSE;
  if(_m.tool == _BRUSH)
  {
    _m.gesture = _PAINT;
    g_array_set_size(_m.stroke, 0);
    _add_stroke_point(p);
  }
  else
  {
    _m.gesture = _TRACE;
    _m.trace[0] = _m.trace[2] = p->u;
    _m.trace[1] = _m.trace[3] = p->v;
  }
  dt_app_canvas_redraw();
  return TRUE;
}

static void _move_handle(const dt_app_pointer_t *p)
{
  dt_app_area_t *a = g_ptr_array_index(_m.live->zone->areas, _m.area);
  float size[2], n[DT_APP_AREA_NUMBERS];
  if(!dt_app_mask_photo_size(size) || !dt_app_area_get(a, size, n)) return;
  if(a->kind == DT_APP_AREA_LINEAR)
  {
    if(_m.handle == _THIRD)
    {
      const float by[2] = { p->u - 0.5f * (n[0] + n[2]), p->v - 0.5f * (n[1] + n[3]) };
      for(int i = 0; i < 4; i++) n[i] += by[i % 2];
    }
    else
    {
      n[2 * _m.handle] = p->u;
      n[2 * _m.handle + 1] = p->v;
    }
  }
  else if(_m.handle == _FIRST)
  {
    n[DT_APP_RADIAL_U] = p->u;
    n[DT_APP_RADIAL_V] = p->v;
  }
  else
  {
    const float side = MIN(size[0], size[1]);
    const float dx = (p->u - n[DT_APP_RADIAL_U]) * size[0] / side;
    const float dy = (p->v - n[DT_APP_RADIAL_V]) * size[1] / side;
    if(_m.handle == _SECOND)
    {
      // it turns the ellipse too
      n[DT_APP_RADIAL_RX] = MAX(hypotf(dx, dy), 0.01f);
      n[DT_APP_RADIAL_ANGLE] = atan2f(dy, dx) * 180.0f / M_PI_F;
    }
    else
    {
      const float v = n[DT_APP_RADIAL_ANGLE] * M_PI_F / 180.0f;
      n[DT_APP_RADIAL_RY] = MAX(fabsf(dy * cosf(v) - dx * sinf(v)), 0.01f);
    }
  }
  dt_app_area_set(a, n, size);
  _m.zone_pending = TRUE;
  _zone_changes();
  _touched();
}

static gboolean _moved(const dt_app_pointer_t *p)
{
  if(!p->button)
  {
    if(_m.tool == _BRUSH) dt_app_canvas_redraw();
    return FALSE;
  }
  // a click is never perfectly still
  if(!_m.moving && hypot(p->x - _m.pressed_x, p->y - _m.pressed_y) < 3.0) return TRUE;
  _m.moving = TRUE;
  if(_m.gesture == _PAINT)
    _add_stroke_point(p);
  else if(_m.gesture == _TRACE)
  {
    _m.trace[2] = p->u;
    _m.trace[3] = p->v;
  }
  else if(_m.gesture == _HANDLE && _m.live)
    _move_handle(p);
  dt_app_canvas_redraw();
  return TRUE;
}

static void _painted(void)
{
  if(!_m.stroke->len) return;
  const gint64 start = g_get_monotonic_time();
  const float radius = _radius(), soft = _m.brush_soft / 100.0f;
  float points[2 * DT_APP_STROKE_POINTS];
  const int count = dt_app_stroke_thin((const float *)_m.stroke->data, _m.moving ? _m.stroke->len / 2 : 1,
                                       radius, points);
  g_array_set_size(_m.stroke, 0);
  const dt_app_mask_t *m = _find(_m.chosen);
  const gboolean here = m && m->zone && (_m.combine >= 0 || (_m.same_brush && _ends_with_brush(m)));
  dt_app_zone_t *zone = here ? dt_app_zone_copy(m->zone) : dt_app_zone_new();
  dt_app_area_t *brush = here && _m.combine < 0
    ? g_ptr_array_index(zone->areas, zone->areas->len - 1)
    : dt_app_zone_add_brush(zone, here ? _m.combine : DT_APP_COMBINE_ADD);
  if(_m.erasing && !brush->strokes->len)
  {
    dt_app_toast("Rien à gommer ici");
    dt_app_zone_free(zone);
    return;
  }
  dt_app_area_add_stroke(brush, points, count, radius, soft, _m.erasing);
  if(here)
    dt_app_mask_set_zone(m->id, zone);
  else
    _new_mask(_BRUSH, zone);
  dt_app_zone_free(zone);
  _applied(start);
  _m.combine = -1;
  _m.same_brush = TRUE;
  _zone_changes();
}

static void _color_picked(const float hue,
                          const float chroma,
                          gpointer data)
{
  // the tool may have changed since the click
  if(_m.tool != _COLOR) return;
  const float numbers[DT_APP_AREA_NUMBERS] = { hue, chroma, 40.0f };
  _add_area(_COLOR, numbers);
}

static void _released(const dt_app_pointer_t *p)
{
  const _gesture_t gesture = _m.gesture;
  if(gesture == _HANDLE)
  {
    _finish();
    return;
  }
  if(gesture != _PAINT && gesture != _TRACE) return;
  _m.gesture = _NONE;
  if(_m.imgid == dt_app_photo())
  {
    float numbers[DT_APP_AREA_NUMBERS] = { 0.0f };
    if(gesture == _PAINT)
      _painted();
    else if(_m.tool == _OBJECT)
      _look_for(_OBJECT, _m.trace[0], _m.trace[1]);
    else if(_m.tool == _COLOR)
      dt_app_zone_pick_color(_m.trace[0], _m.trace[1], _color_picked, NULL);
    else if(_traced(numbers))
      _add_area(_m.tool, numbers);
  }
  _reload();
}

static void _step(GtkWidget *slider,
                  const double by)
{
  dt_app_slider_set(slider, dt_app_slider_get(slider) + by);
  _brush_slid(slider, NULL);
}

static gboolean _scrolled(const dt_app_pointer_t *p)
{
  if((!p->alt && !p->shift) || _m.tool != _BRUSH) return FALSE;
  _step(p->alt ? _m.size : _m.soft, (p->alt ? 2.0 : 5.0) * p->scroll);
  return TRUE;
}

// as in the retouch tool: Option and Shift may be needed to write them
static gboolean _key(const guint keyval,
                     const dt_app_key_state_t state,
                     const dt_app_pointer_t *p)
{
  const gboolean less = keyval == GDK_KEY_bracketleft || keyval == GDK_KEY_braceleft;
  const gboolean soft = keyval == GDK_KEY_braceleft || keyval == GDK_KEY_braceright;
  if(!less && keyval != GDK_KEY_bracketright && keyval != GDK_KEY_braceright) return FALSE;
  if(p->command || _m.tool != _BRUSH) return FALSE;
  if(state != DT_APP_KEY_RELEASED && _m.gesture == _NONE)
    _step(soft ? _m.soft : _m.size, (soft ? 5.0 : 2.0) * (less ? -1.0 : 1.0));
  return TRUE;
}

static void _crossed(void)
{
  dt_app_canvas_redraw();
}

static const char *_cursor(const dt_app_pointer_t *p)
{
  int area;
  _handle_t handle;
  if(_m.gesture == _HANDLE) return "grabbing";
  if(_handle_at(p, &area, &handle)) return "grab";
  if(_m.tool == _NO_TOOL || !p->on_photo) return NULL;
  if(_m.tool == _BRUSH && dt_app_length_to_view(p->u, p->v, _radius()) > 3.0f) return "none";
  return "crosshair";
}

/* ---- the drawing ---- */

static void _draw_knob(cairo_t *cr,
                       const double x,
                       const double y)
{
  cairo_new_path(cr);
  cairo_arc(cr, x, y, KNOB, 0.0, 2.0 * G_PI);
  cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
  cairo_fill_preserve(cr);
  cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.55);
  cairo_set_line_width(cr, 1.0);
  cairo_stroke(cr);
}

// the lines go straight on the original: a correction of the lens bends them
static void _draw_line(cairo_t *cr,
                       const float u,
                       const float v,
                       const float du,
                       const float dv)
{
  float points[2 * 33];
  for(int i = 0; i < 33; i++)
  {
    points[2 * i] = u + du * (i - 16) / 16.0f;
    points[2 * i + 1] = v + dv * (i - 16) / 16.0f;
  }
  if(!dt_app_photo_to_view(points, 33)) return;
  cairo_new_path(cr);
  for(int i = 0; i < 33; i++) cairo_line_to(cr, points[2 * i], points[2 * i + 1]);
}

static void _draw_handles(cairo_t *cr,
                          const dt_app_area_t *a)
{
  float at[6], size[2], n[DT_APP_AREA_NUMBERS];
  if(!_handles(a, at) || !dt_app_mask_photo_size(size)) return;
  dt_app_area_get(a, size, n);
  if(a->kind == DT_APP_AREA_LINEAR)
  {
    // across, as far as the photo goes
    const float dx = (n[2] - n[0]) * size[0], dy = (n[3] - n[1]) * size[1];
    const float far = hypotf(size[0], size[1]) / MAX(hypotf(dx, dy), 1e-3f);
    const float du = -dy * far / size[0], dv = dx * far / size[1];
    _draw_line(cr, n[0], n[1], du, dv);
    dt_app_white_on_black(cr, 1.4);
    const double dashes[] = { 6.0, 5.0 };
    cairo_save(cr);
    cairo_set_dash(cr, dashes, 2, 0.0);
    _draw_line(cr, n[2], n[3], du, dv);
    dt_app_white_on_black(cr, 1.4);
    cairo_restore(cr);
  }
  else
  {
    float points[2 * 64];
    const float side = MIN(size[0], size[1]), v = n[DT_APP_RADIAL_ANGLE] * M_PI_F / 180.0f;
    for(int i = 0; i < 64; i++)
    {
      const float t = i * 2.0f * M_PI_F / 64.0f;
      const float x = n[DT_APP_RADIAL_RX] * cosf(t), y = n[DT_APP_RADIAL_RY] * sinf(t);
      points[2 * i] = n[DT_APP_RADIAL_U] + (x * cosf(v) - y * sinf(v)) * side / size[0];
      points[2 * i + 1] = n[DT_APP_RADIAL_V] + (x * sinf(v) + y * cosf(v)) * side / size[1];
    }
    if(!dt_app_photo_to_view(points, 64)) return;
    cairo_new_path(cr);
    for(int i = 0; i < 64; i++) cairo_line_to(cr, points[2 * i], points[2 * i + 1]);
    cairo_close_path(cr);
    dt_app_white_on_black(cr, 1.4);
  }
  for(int h = 0; h < 3; h++) _draw_knob(cr, at[2 * h], at[2 * h + 1]);
}

static void _draw_trace(cairo_t *cr)
{
  float numbers[DT_APP_AREA_NUMBERS] = { 0.0f }, size[2];
  if(_m.tool == _COLOR || _m.tool == _OBJECT || !_traced(numbers) || !dt_app_mask_photo_size(size)) return;
  dt_app_zone_t *zone = dt_app_zone_new();
  _draw_handles(cr, dt_app_zone_add(zone, _tools[_m.tool].kind, DT_APP_COMBINE_ADD, numbers, size));
  dt_app_zone_free(zone);
}

static void _draw(cairo_t *cr,
                  const int width,
                  const int height,
                  const dt_app_pointer_t *p)
{
  const dt_app_mask_t *m = _chosen();
  if(m && !m->off && _m.shown)
  {
    dt_iop_module_t *carrier = dt_app_mask_module(m->id);
    if(carrier) dt_app_zone_look_draw(cr, width, height, carrier, dt_app_zone_color());
  }
  if(_m.gesture == _PAINT)
    dt_app_stroke_draw(cr, (const float *)_m.stroke->data, _m.stroke->len / 2, _radius(),
                       _m.brush_soft / 100.0f, _m.erasing, dt_app_zone_color());
  if(_m.gesture == _TRACE) _draw_trace(cr);
  if(_handles_shown(m))
    for(guint i = 0; i < m->zone->areas->len; i++)
      _draw_handles(cr, g_ptr_array_index(m->zone->areas, i));
  if(p && p->on_photo && _m.tool == _BRUSH)
    dt_app_stroke_draw_brush(cr, p, _radius(), _m.brush_soft / 100.0f, _m.erasing);
}

/* ---- keys ---- */

static gboolean _press_tool(const _tool_t tool)
{
  _tool_chosen(tool, NULL);
  return TRUE;
}

static gboolean _press_object(void)
{
  return _press_tool(_OBJECT);
}

static gboolean _press_brush(void)
{
  return _press_tool(_BRUSH);
}

static gboolean _press_linear(void)
{
  return _press_tool(_LINEAR);
}

static gboolean _press_radial(void)
{
  return _press_tool(_RADIAL);
}

static gboolean _press_remove(void)
{
  _finish();
  if(!_find(_m.chosen)) return FALSE;
  _remove_mask(_m.chosen);
  return TRUE;
}

static gboolean _press_hide(void)
{
  _m.handles_hidden = !_m.handles_hidden;
  dt_app_toast(_m.handles_hidden ? "Repères cachés (H)" : "Repères affichés");
  dt_app_canvas_redraw();
  return TRUE;
}

/* ---- the tool ---- */

static void _opened(void)
{
  // darktable's own module would show its shapes
  dt_app_module_focus(NULL);
  _m.imgid = dt_app_photo();
  _reload();
  const dt_iop_module_t *first =
    _m.masks ? dt_app_mask_module(((dt_app_mask_t *)_m.masks->data)->id) : NULL;
  if(dt_app_zone_look_keep() && first)
    dt_dev_reprocess_center(darktable.develop, first->iop_order);
}

static void _stop(void)
{
  _finish();
  _m.gesture = _NONE;
  g_array_set_size(_m.stroke, 0);
}

static void _closed(void)
{
  _stop();
  _m.tool = _NO_TOOL;
  _m.combine = -1;
  _m.model_for = _NO_TOOL;
  // it would make a mask that nobody sees come
  if(dt_app_find_cancel(_found, NULL))
    dt_app_toast(dt_app_tool_is_open("masques")
                 ? "Recherche arrêtée : la photo n’est plus affichée"
                 : "Recherche arrêtée : l’outil Masques est fermé");
  dt_app_zone_look_forget();
  dt_app_find_forget();
}

static void _photo_changed(const dt_imgid_t imgid)
{
  if(imgid != _m.imgid)
  {
    // the gesture was for the other photo
    if(_m.live) dt_app_masks_end();
    _drop();
    _m.gesture = _NONE;
    g_array_set_size(_m.stroke, 0);
    if(dt_app_find_cancel(_found, NULL))
      dt_app_toast("Recherche arrêtée : la photo n’est plus affichée");
    dt_app_zone_look_forget();
    _m.chosen = NO_MASKID;
    _m.tool = _NO_TOOL;
    _m.combine = -1;
    _m.imgid = imgid;
  }
  _reload();
}

static void _history_changed(void)
{
  if(!_m.live) _reload();
}

static gboolean _escape(void)
{
  if(_m.gesture == _PAINT || _m.gesture == _TRACE)
  {
    // the button is still down: what follows until it is released is nothing
    _m.gesture = _NONE;
    g_array_set_size(_m.stroke, 0);
    dt_app_canvas_redraw();
    return TRUE;
  }
  _finish();
  if(_m.tool == _NO_TOOL && _m.combine < 0 && !_find(_m.chosen)) return FALSE;
  // first the tool, then the mask
  if(_m.tool == _NO_TOOL && _m.combine < 0) _m.chosen = NO_MASKID;
  _m.tool = _NO_TOOL;
  _m.combine = -1;
  _m.same_brush = FALSE;
  _reload();
  return TRUE;
}

static gboolean _used(const dt_imgid_t imgid)
{
  return dt_app_masks_any();
}

static void _describe(GString *json)
{
  g_string_append_printf(json, "\"tool\":%d,\"combine\":%d,\"chosen\":%d,\"zone\":%s,"
                         "\"erasing\":%s,\"handles_hidden\":%s,", _m.tool, _m.combine, _m.chosen,
                         _m.shown ? "true" : "false", _m.erasing ? "true" : "false",
                         _m.handles_hidden ? "true" : "false");
  const struct { const char *name; double *value; } numbers[] =
    { { "size", NULL }, { "soft", NULL }, { "write", &_m.write_ms }, { "shown_after", &_m.shown_ms },
      { "slowest_write", &_m.slowest_write_ms }, { "slowest_shown", &_m.slowest_shown_ms } };
  for(int i = 0; i < G_N_ELEMENTS(numbers); i++)
  {
    g_string_append_printf(json, "\"%s\":", numbers[i].name);
    dt_app_probe_number(json, i == 0 ? _m.brush_size : i == 1 ? _m.brush_soft : *numbers[i].value);
    g_string_append_c(json, ',');
    // the slowest one since the last look
    if(i > 3) *numbers[i].value = 0.0;
  }
  g_string_append_printf(json, "\"finding\":%s,\"model\":%d,\"model_asked\":%s,",
                         dt_app_finding() ? "true" : "false", dt_app_model_state(),
                         _m.model_for != _NO_TOOL ? "true" : "false");
  const dt_app_mask_t *m = _find(_m.chosen);
  g_string_append(json, "\"share\":");
  dt_app_probe_number(json, m ? dt_app_zone_look_share(dt_app_mask_module(m->id)) : -1.0);
  g_string_append_c(json, ',');
  dt_app_masques_describe(json);
}

void dt_app_masques_register(void)
{
  static const dt_app_key_t keys[] =
  {
    { "masques/objet", "s", "Objet", "Masques", _press_object },
    { "masques/pinceau", "b", "Pinceau", "Masques", _press_brush },
    { "masques/degrade-droit", "l", "Dégradé droit", "Masques", _press_linear },
    { "masques/degrade-rond", "r", "Dégradé rond", "Masques", _press_radial },
    { "masques/supprimer", "BackSpace", "Supprimer le masque", "Masques", _press_remove },
    { "masques/taille", NULL, "Taille du pinceau", "Masques", .shown = "[ ]" },
    { "masques/taille-molette", NULL, "Taille du pinceau", "Masques", .shown = "Option + molette" },
    { "masques/reperes", "h", NULL, NULL, _press_hide },
    { NULL }
  };
  static const dt_app_canvas_t canvas =
  {
    .pressed = _pressed,
    .moved = _moved,
    .released = _released,
    .scrolled = _scrolled,
    .key = _key,
    .entered = _crossed,
    .left = _crossed,
    .draw = _draw,
    .cursor = _cursor,
    .settle = _finish,
  };
  static const dt_app_tool_t tool =
  {
    .id = "masques",
    .title = "Masques",
    .tooltip = "Masques (M)",
    .icon = DT_APP_ICON_MASKS,
    .place = DT_APP_RIGHT,
    .build = _build,
    .opened = _opened,
    .closed = _closed,
    .photo_changed = _photo_changed,
    .history_changed = _history_changed,
    .used = _used,
    .escape = _escape,
    .describe = _describe,
    .keys = keys,
    .canvas = &canvas,
  };
  _m.stroke = g_array_new(FALSE, FALSE, sizeof(float));
  dt_app_register_tool(&tool);
  dt_app_masques_probe_register();
  dt_app_peau_register();
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
