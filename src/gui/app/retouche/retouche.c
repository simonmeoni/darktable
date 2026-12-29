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

#include "gui/app/retouche/retouche.h"
#include "common/undo.h"
#include "control/control.h"
#include "develop/develop.h"
#include "develop/pixelpipe_hb.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_module.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/retouche/brush.h"
#include "gui/app/retouche/looks.h"
#include "gui/app/retouche/screen.h"

#define SOFTNESS_MAX ((int)(100.0f * DT_APP_CORRECTION_SOFT_MAX + 0.5f))
#define STROKE_MAX 160 // points of a stroke, once thinned
#define ERASE_SOFT 0.35f
// a mark never gets smaller: what it is about would be hidden under its line
#define RING 6.5f
#define NEAR 60.0f
// and the smallest one is still taken by the hand
#define TOUCH 4.0f
// smaller than that the brush is a cross
#define BRUSH_SEEN 3.0f

typedef enum _gesture_t
{
  _NONE = 0,
  _PAINT,
  _WAIT,   // painted before the photo is ready
  _MOVE,   // the correction
  _SOURCE, // where it is copied from
  _SLIDER, // of the chosen correction
  _REMOVE, // Option: those of a rectangle
} _gesture_t;

typedef struct _seen_t
{
  float x, y, width, height; // 0 to 1, over the photo as it is cropped
} _seen_t;

static struct
{
  // the panel
  GtkWidget *tiles, *size, *soft, *opacity, *reveal, *threshold;
  GtkWidget *place, *help, *row, *off, *doubt, *reset, *elsewhere, *elsewhere_text;
  guint reset_message; // what "Tout réinitialiser" says, 0 without it
  uint64_t reset_hash; // the history it left
  int reset_steps; // the steps that could be undone then
  GSList *sections;

  dt_app_correction_tool_t tool;
  dt_imgid_t imgid;
  GList *corrections; // as they are in the history
  int loads;          // how many times they were read
  dt_mask_id_t chosen;
  gboolean marks_hidden, without;
  gboolean is_off;          // turned off in darktable: nothing is corrected
  float brush[3];           // size, softness, opacity: the sliders show those of
                            // the chosen correction while there is one
  gboolean away;            // the pointer is not over the photo
  gboolean fresh;           // nor did it move since a correction was made

  // the gesture under way
  _gesture_t gesture;
  GArray *stroke;           // u, v: the view may move while it is painted
  GArray *early;            // x, y, as long as the photo cannot tell u, v
  gboolean early_done;      // its button is up
  guint loading;            // looks when the photo is there
  dt_app_correction_t *live;// the chosen one, as the gesture makes it
  float from[2];            // u, v where the gesture began
  float to[2];              // x, y where the rectangle ends
  float start[4];           // its first point and its source, then
  double pressed_x, pressed_y;
  gboolean moving, pending, grown;
  gint64 touched;
  guint timer;

  // the sweep
  int step;
  GArray *seen;
} _r = { .tool = DT_APP_HEAL, .brush = { 30.0f, 35.0f, 100.0f } };

/* ---- what is chosen ---- */

static const dt_app_correction_t *_find(const dt_mask_id_t id)
{
  if(!dt_is_valid_maskid(id)) return NULL;
  for(const GList *l = _r.corrections; l; l = g_list_next(l))
    if(((dt_app_correction_t *)l->data)->id == id) return l->data;
  return NULL;
}

// the one drawn: during a gesture the photo follows a little later
static const dt_app_correction_t *_chosen(void)
{
  return _r.live ? _r.live : _find(_r.chosen);
}

static void _show_panel(void)
{
  if(!_r.tiles) return;
  const dt_app_correction_t *c = _chosen();
  if(_r.gesture != _SLIDER)
  {
    dt_app_slider_set(_r.size, c ? dt_app_brush_size(c->asked_radius) : _r.brush[0]);
    dt_app_slider_set(_r.soft, c ? 100.0f * c->asked_soft : _r.brush[1]);
    dt_app_slider_set(_r.opacity, c ? 100.0f * c->opacity : _r.brush[2]);
  }
  const dt_app_correction_tool_t tool = c ? c->tool : _r.tool;
  gtk_widget_set_visible(_r.size, tool != DT_APP_OTHER);
  gtk_widget_set_visible(_r.soft, tool == DT_APP_HEAL || tool == DT_APP_CLONE);
  // one place for both: nothing under it moves
  gtk_stack_set_visible_child(GTK_STACK(_r.place), _r.is_off ? _r.off : c ? _r.row : _r.help);
  gtk_widget_set_opacity(_r.doubt, c && c->doubt ? 1.0 : 0.0);

  int passes = 0;
  const int count = dt_app_corrections_count(&passes);
  gchar *text = !count ? g_strdup("Clique un défaut, ou peins par-dessus.")
    : passes > 1 ? g_strdup_printf("%d taches, %d passes", count, passes)
    : g_strdup_printf("%d correction%s", count, count > 1 ? "s" : "");
  gtk_label_set_text(GTK_LABEL(_r.help), text);
  g_free(text);
  gtk_widget_set_sensitive(_r.reset, count > 0);

  const int elsewhere = dt_app_corrections_elsewhere();
  gtk_widget_set_visible(_r.elsewhere, elsewhere > 0);
  text = g_strdup_printf(elsewhere > 1 ? "%d retouches faites dans darktable"
                         : "%d retouche faite dans darktable", elsewhere);
  gtk_label_set_text(GTK_LABEL(_r.elsewhere_text), text);
  g_free(text);
}

static void _reload(void)
{
  _r.loads++;
  dt_app_corrections_free(_r.corrections);
  _r.corrections = dt_app_corrections_list();
  _r.is_off = dt_app_corrections_off();
  if(_r.is_off) _r.chosen = NO_MASKID;
  const dt_app_correction_t *c = _find(_r.chosen);
  if(!c)
    _r.chosen = NO_MASKID;
  else if(c->tool != DT_APP_OTHER)
  {
    _r.tool = c->tool;
    if(_r.tiles) dt_app_choice_set(_r.tiles, c->tool);
  }
  _show_panel();
  dt_app_canvas_redraw();
}

void dt_app_retouche_select(const dt_mask_id_t id)
{
  _r.chosen = id;
  _reload();
}

dt_mask_id_t dt_app_retouche_selected(void)
{
  return _r.chosen;
}

/* ---- a gesture on the chosen correction: the photo follows it ---- */

static void _apply(void)
{
  if(!_r.pending || !_r.live) return;
  _r.pending = FALSE;
  dt_app_correction_change(_r.live);
}

static void _finish(void)
{
  if(_r.timer) g_source_remove(_r.timer);
  _r.timer = 0;
  if(!_r.live) return;
  dt_app_correction_t *c = _r.live;
  // the same rule as for a click: no dust stays on the edge
  if(_r.gesture == _MOVE && _r.moving)
  {
    const float radius = c->radius;
    dt_app_correction_fit(c, NULL);
    _r.grown = _r.grown || c->radius > radius;
    _r.pending = TRUE;
  }
  // a larger one may now cover its own source. Which ones were chosen here is not
  // known in another session
  const dt_app_correction_t *was = _find(c->id);
  const gboolean on_it = was && !c->by_hand && dt_app_correction_on_its_source(c) && !dt_app_correction_on_its_source(was);
  if(_r.grown && (c->auto_source || on_it) && c->tool != DT_APP_OTHER)
  {
    dt_app_correction_find_source(c, NULL);
    _r.pending = TRUE;
  }
  _apply();
  dt_app_corrections_end();
  _r.live = NULL;
  _r.grown = FALSE;
  _r.gesture = _NONE;
  dt_app_correction_free(c);
  _reload();
}

static gboolean _follow(gpointer data)
{
  const dt_develop_t *dev = darktable.develop;
  const gint64 idle = g_get_monotonic_time() - _r.touched;
  // a computation that is started again at each move never ends
  const gboolean ready = dev->full.pipe && dev->full.pipe->status == DT_DEV_PIXELPIPE_VALID;
  if(_r.pending && (ready || idle > 150000)) _apply();
  // a slider brought back to its first value says nothing at its end
  if(_r.gesture == _SLIDER && idle > 700000 && !darktable.control->button_down)
  {
    _r.timer = 0;
    _finish();
    return G_SOURCE_REMOVE;
  }
  return G_SOURCE_CONTINUE;
}

static gboolean _begin(const _gesture_t gesture)
{
  if(_r.gesture == gesture && _r.live) return TRUE;
  _finish();
  const dt_app_correction_t *c = _find(_r.chosen);
  if(!c) return FALSE;
  _r.live = dt_app_correction_copy(c);
  _r.gesture = gesture;
  _r.pending = FALSE;
  dt_app_corrections_begin();
  _r.timer = g_timeout_add(30, _follow, NULL);
  return TRUE;
}

static void _changed(void)
{
  _r.pending = TRUE;
  _r.touched = g_get_monotonic_time();
  dt_app_canvas_redraw();
}

/* ---- the panel ---- */

static float _radius(void)
{
  return dt_app_brush_radius(_r.brush[0]);
}

static float _softness(void)
{
  // it has no slider for it
  return _r.tool == DT_APP_ERASE ? ERASE_SOFT : _r.brush[1] / 100.0f;
}

static void _tool_chosen(const int index,
                         gpointer data)
{
  _finish();
  _r.tool = index;
  const dt_app_correction_t *c = _find(_r.chosen);
  if(c && c->tool != DT_APP_OTHER && c->tool != _r.tool)
  {
    dt_app_correction_t *changed = dt_app_correction_copy(c);
    changed->tool = _r.tool;
    dt_app_correction_fit(changed, NULL);
    dt_app_correction_change(changed);
    dt_app_correction_free(changed);
    _reload();
  }
  _show_panel();
  dt_app_canvas_redraw();
}

// the chosen correction, else the brush. The size is kept for the next one, but
// not the rest: a faded brush would leave half of the dust, and nobody sees why
static void _slid(GtkWidget *slider,
                  gpointer data)
{
  const float value = dt_app_slider_get(slider);
  if(slider == _r.size) _r.brush[0] = value;
  if(!_begin(_SLIDER))
  {
    _r.brush[slider == _r.size ? 0 : slider == _r.soft ? 1 : 2] = value;
    dt_app_canvas_redraw();
    return;
  }
  dt_app_correction_t *c = _r.live;
  if(slider == _r.opacity)
    c->opacity = value / 100.0f;
  else if(slider == _r.soft)
    c->asked_soft = value / 100.0f;
  else
    c->asked_radius = dt_app_brush_radius(value);
  if(slider != _r.opacity)
  {
    const float radius = c->radius;
    dt_app_correction_fit(c, NULL);
    _r.grown = _r.grown || c->radius > radius;
  }
  _changed();
}

static void _slid_end(GtkWidget *slider,
                      gpointer data)
{
  _finish();
}

static void _set_reveal(const gboolean on)
{
  if(_r.reveal)
  {
    dt_app_check_set(_r.reveal, on);
    gtk_widget_set_visible(_r.threshold, on);
  }
  dt_app_looks_reveal(on && _r.threshold ? dt_app_slider_get(_r.threshold) : 0.0f);
}

static void _reveal_toggled(const int on,
                            gpointer data)
{
  _set_reveal(on);
}

static void _threshold_changed(GtkWidget *slider,
                               gpointer data)
{
  if(dt_app_looks_revealing()) dt_app_looks_reveal(dt_app_slider_get(slider));
}

static gboolean _other_source(void)
{
  _finish();
  if(!_find(_r.chosen)) return FALSE;
  if(!dt_app_correction_other_source(_r.chosen, NULL)) dt_app_toast("Pas d’autre source autour");
  _reload();
  return TRUE;
}

static gboolean _remove(void)
{
  _finish();
  if(!_find(_r.chosen)) return FALSE;
  dt_app_corrections_remove(&_r.chosen, 1);
  _r.chosen = NO_MASKID;
  _reload();
  return TRUE;
}

static void _other_source_clicked(gpointer data)
{
  _other_source();
}

static void _remove_clicked(gpointer data)
{
  _remove();
}

static void _count_step(gpointer data,
                        const dt_undo_type_t type,
                        const dt_undo_data_t item)
{
  (*(int *)data)++;
}

static int _undo_steps(void)
{
  int count = 0;
  dt_undo_iterate(darktable.undo, DT_UNDO_ALL, &count, _count_step);
  return count;
}

static void _reset_undone(gpointer data)
{
  _r.reset_message = 0;
  // a rating or a flag is a step too, and the history does not show it
  if(_undo_steps() == _r.reset_steps)
    dt_app_undo();
  else
    dt_app_toast("Autre chose a changé depuis : annule pas à pas");
}

// "Annuler" takes the last step back: once there is another one, or another
// photo, it would not be that one
static void _check_reset(void)
{
  if(!_r.reset_message || dt_app_history_hash() == _r.reset_hash) return;
  dt_app_message_end(_r.reset_message);
  _r.reset_message = 0;
}

static void _reset_clicked(gpointer data)
{
  _finish();
  const int count = dt_app_corrections_count(NULL);
  if(!count) return;
  _r.chosen = NO_MASKID;
  dt_app_corrections_remove_all(FALSE);
  _reload();
  dt_app_message_end(_r.reset_message);
  gchar *text = count > 1 ? g_strdup_printf("%d corrections supprimées", count)
                          : g_strdup("Correction supprimée");
  _r.reset_hash = dt_app_history_hash();
  _r.reset_steps = _undo_steps();
  _r.reset_message = dt_app_message(text, FALSE, "Annuler", _reset_undone, NULL);
  g_free(text);
}

static void _elsewhere_clicked(gpointer data)
{
  _finish();
  dt_app_corrections_remove_all(TRUE);
  _reload();
}

static void _on_clicked(gpointer data)
{
  _finish();
  dt_app_corrections_turn_on();
  _reload();
}

static GtkWidget *_slider(const char *name,
                          const char *label,
                          const double min,
                          const double max,
                          const double value,
                          const char *unit,
                          GCallback changed)
{
  GtkWidget *slider = dt_app_slider_new(label, min, max, 1.0, value, 0, FALSE, unit);
  gtk_widget_set_name(slider, name);
  g_signal_connect_data(slider, "value-changed", changed, NULL, NULL, 0);
  return slider;
}

static GtkWidget *_build(void)
{
  static const dt_app_tile_t tiles[] =
  {
    { DT_APP_ICON_ERASE, "Effacer", "Peins un objet : l’app reconstruit le fond" },
    { DT_APP_ICON_HEAL, "Corriger", "Copie la texture et raccorde la lumière" },
    { DT_APP_ICON_CLONE, "Cloner", "Copie à l’identique" },
  };
  _r.tiles = dt_app_tiles_new(tiles, G_N_ELEMENTS(tiles), _r.tool, _tool_chosen, NULL);
  gtk_widget_set_name(_r.tiles, "app-retouche-tiles");
  _r.size = _slider("app-retouche-size", "Taille", 1, DT_APP_BRUSH_MAX, _r.brush[0], NULL,
                    G_CALLBACK(_slid));
  _r.soft = _slider("app-retouche-soft", "Douceur du bord", 0, SOFTNESS_MAX, _r.brush[1], NULL,
                    G_CALLBACK(_slid));
  _r.opacity = _slider("app-retouche-opacity", "Opacité", 0, 100, _r.brush[2], NULL,
                       G_CALLBACK(_slid));
  GtkWidget *sliders[] = { _r.size, _r.soft, _r.opacity };
  for(int i = 0; i < G_N_ELEMENTS(sliders); i++)
    g_signal_connect(G_OBJECT(sliders[i]), "value-committed", G_CALLBACK(_slid_end), NULL);
  _r.reveal = dt_app_check_new("Visualiser les taches", FALSE, _reveal_toggled, NULL);
  gtk_widget_set_name(_r.reveal, "app-retouche-reveal");
  _r.threshold = _slider("app-retouche-threshold", "Seuil", 1, 25, 5, NULL,
                         G_CALLBACK(_threshold_changed));

  GtkWidget *other = dt_app_button_new("Autre source", _other_source_clicked, NULL);
  gtk_widget_set_name(other, "app-retouche-other");
  GtkWidget *remove = dt_app_button_new("Supprimer", _remove_clicked, NULL);
  gtk_widget_set_name(remove, "app-retouche-remove");
  _r.doubt = dt_app_text_new("À vérifier", DT_APP_TEXT_MUTED);
  gtk_widget_set_name(_r.doubt, "app-retouche-doubt");
  gtk_label_set_line_wrap(GTK_LABEL(_r.doubt), FALSE);
  _r.row = dt_app_row_new(other, remove, _r.doubt, NULL);
  _r.help = dt_app_text_new("", DT_APP_TEXT_MUTED);
  gtk_widget_set_name(_r.help, "app-retouche-help");
  GtkWidget *off = dt_app_text_new("Retouche désactivée", DT_APP_TEXT_MUTED);
  gtk_widget_set_name(off, "app-retouche-off");
  GtkWidget *on = dt_app_button_new("Activer", _on_clicked, NULL);
  gtk_widget_set_name(on, "app-retouche-on");
  _r.off = dt_app_row_new(off, on, NULL);
  _r.place = gtk_stack_new();
  gtk_container_add(GTK_CONTAINER(_r.place), _r.help);
  gtk_container_add(GTK_CONTAINER(_r.place), _r.row);
  gtk_container_add(GTK_CONTAINER(_r.place), _r.off);

  _r.reset = dt_app_button_new("Tout réinitialiser", _reset_clicked, NULL);
  gtk_widget_set_name(_r.reset, "app-retouche-reset");
  _r.elsewhere_text = dt_app_text_new("", DT_APP_TEXT_MUTED);
  gtk_widget_set_name(_r.elsewhere_text, "app-retouche-elsewhere");
  GtkWidget *elsewhere_remove = dt_app_button_new("Supprimer", _elsewhere_clicked, NULL);
  gtk_widget_set_name(elsewhere_remove, "app-retouche-elsewhere-remove");
  _r.elsewhere = dt_app_row_new(_r.elsewhere_text, elsewhere_remove, NULL);

  GtkWidget *pad = dt_app_pad_new();
  dt_gui_add_class(pad, "app-retouche");
  dt_gui_box_add(pad, _r.tiles, _r.size, _r.soft, _r.opacity, _r.reveal, _r.threshold, _r.place,
                 _r.elsewhere);
  GtkWidget *panel = dt_gui_vbox(pad);
  for(const GSList *l = _r.sections; l; l = g_slist_next(l))
    dt_gui_box_add(panel, ((GtkWidget *(*)(void))l->data)());
  GtkWidget *bottom = dt_app_pad_new();
  dt_gui_box_add(bottom, _r.reset);
  dt_gui_box_add(panel, bottom);
  gtk_widget_show_all(panel);

  // shown by _show_panel() and _set_reveal() only
  GtkWidget *alone[] = { _r.threshold, _r.size, _r.soft, _r.elsewhere };
  for(int i = 0; i < G_N_ELEMENTS(alone); i++) gtk_widget_set_no_show_all(alone[i], TRUE);
  gtk_widget_set_visible(_r.threshold, FALSE);
  _show_panel();
  return panel;
}

void dt_app_retouche_add_section(GtkWidget *(*build)(void))
{
  _r.sections = g_slist_append(_r.sections, build);
}

/* ---- places on screen ---- */

typedef enum _part_t
{
  _NOTHING = 0,
  _ON_CORRECTION,
  _ON_SOURCE,
} _part_t;

static float _distance(const float *points,
                       const int count,
                       const float x,
                       const float y)
{
  float best = hypotf(points[0] - x, points[1] - y);
  for(int i = 1; i < count; i++)
  {
    const float *a = points + 2 * i - 2, *b = points + 2 * i;
    const float dx = b[0] - a[0], dy = b[1] - a[1];
    const float length = dx * dx + dy * dy;
    const float t =
      length > 0.0f ? CLAMPS(((x - a[0]) * dx + (y - a[1]) * dy) / length, 0.0f, 1.0f) : 0.0f;
    best = MIN(best, hypotf(a[0] + t * dx - x, a[1] + t * dy - y));
  }
  return best;
}

// the points of c in the view, moved to its source if asked. Free with g_free()
static float *_on_screen(const dt_app_correction_t *c,
                         const gboolean source)
{
  float *points = g_new(float, 2 * c->count);
  for(int i = 0; i < c->count; i++)
    for(int k = 0; k < 2; k++)
      points[2 * i + k] = c->points[2 * i + k] + (source ? c->source[k] - c->points[k] : 0.0f);
  if(dt_app_photo_to_screen(points, c->count)) return points;
  g_free(points);
  return NULL;
}

static float _length(const float *at,
                     const float length)
{
  return dt_app_length_to_view(at[0], at[1], length);
}

// the marks are only there for the pointer: they never cover the photo when it
// is only looked at
static gboolean _marks_visible(void)
{
  return !_r.marks_hidden && !_r.without && !_r.is_off;
}

static gboolean _marks_shown(const dt_app_pointer_t *p)
{
  return _marks_visible() && !_r.away && p && p->on_photo;
}

// how far the pointer is from the chosen correction, or from its source
static float _from_chosen(const dt_app_pointer_t *p)
{
  const dt_app_correction_t *c = _chosen();
  float *here = c ? _on_screen(c, FALSE) : NULL, *there = c ? _on_screen(c, TRUE) : NULL;
  float best = FLT_MAX;
  if(here && there)
  {
    const float radius = MAX(9.0f, _length(c->points, dt_app_correction_edge(c)));
    const float to_here = _distance(here, c->count, p->x, p->y);
    const float to_there = _distance(there, c->count, p->x, p->y);
    best = MAX(0.0f, MIN(to_here, to_there) - radius);
  }
  g_free(here);
  g_free(there);
  return best;
}

// how far a hand is from it, or FLT_MAX when it is not on it. A click has its own
// place: the rest of its area is only its own where no other one is
static float _under_hand(const dt_app_correction_t *c,
                         const float *points,
                         const float radius,
                         const dt_app_pointer_t *p)
{
  const float d = _distance(points, c->clicked ? 1 : c->count, p->x, p->y);
  if(d <= radius) return d;
  return c->clicked && _distance(points, c->count, p->x, p->y) <= radius ? 1e6f + d : FLT_MAX;
}

// a dust is there that is still to be removed. The pointer asks for each frame
static gboolean _on_a_dust(const dt_app_pointer_t *p)
{
  static float at[2];
  static dt_hash_t hash;
  static gboolean found;
  const float place[2] = { p->u, p->v };
  const dt_hash_t now = dt_hash(DT_INITHASH, &_r.loads, sizeof(_r.loads));
  if(now == hash && !memcmp(at, place, sizeof(at))) return found;
  memcpy(at, place, sizeof(at));
  hash = now;
  found = dt_app_corrections_leave_a_dust(place[0], place[1]);
  return found;
}

// what a press at that place takes; id is the correction. Only what a correction
// really covers is its own, not all of its ring: another dust may be under it
static _part_t _part_at(const dt_app_pointer_t *p,
                        dt_mask_id_t *id)
{
  *id = NO_MASKID;
  if(!_marks_shown(p)) return _NOTHING;
  const dt_app_correction_t *chosen = _chosen();
  int count = 0;
  for(const GList *l = _r.corrections; l; l = g_list_next(l))
    count += ((dt_app_correction_t *)l->data)->count;
  if(!count) return _NOTHING;
  // all at once: there may be hundreds
  float *points = g_new(float, 2 * count), *next = points;
  for(const GList *l = _r.corrections; l; l = g_list_next(l))
  {
    const dt_app_correction_t *c = l->data;
    memcpy(next, c->points, 2 * c->count * sizeof(float));
    next += 2 * c->count;
  }
  const float at[2] = { p->u, p->v };
  const float unit = _length(at, 1.0f);
  _part_t part = _NOTHING;
  float best = FLT_MAX;
  if(dt_app_photo_to_screen(points, count))
  {
    next = points;
    for(const GList *l = _r.corrections; l; l = g_list_next(l))
    {
      const dt_app_correction_t *c = l->data;
      const float d = _under_hand(c, next, MAX(TOUCH, unit * c->radius), p);
      next += 2 * c->count;
      if(d >= best) continue;
      best = d;
      *id = c->id;
      part = _ON_CORRECTION;
    }
  }
  g_free(points);
  float *source = chosen ? _on_screen(chosen, TRUE) : NULL;
  if(source)
  {
    if(_under_hand(chosen, source, MAX(TOUCH, unit * chosen->radius), p) < best)
    {
      *id = chosen->id;
      part = _ON_SOURCE;
    }
    g_free(source);
  }
  if(part && !p->alt && _on_a_dust(p))
  {
    *id = NO_MASKID;
    return _NOTHING;
  }
  return part;
}

/* ---- the mouse ---- */

static void _add_stroke_point(const dt_app_pointer_t *p)
{
  float point[2] = { p->x, p->y };
  if(dt_app_screen_to_photo(point, 1)) g_array_append_vals(_r.stroke, point, 2);
}

static void _painted_end(void);

// the photo that loads ends by being there: the pointer changes without moving,
// and what was painted on the first look at it is made
static gboolean _loaded(gpointer data)
{
  if(dt_app_photo() == _r.imgid && dt_app_tool_is_open("retouche")
     && dt_app_screen_state() != DT_APP_SCREEN_READY)
    return G_SOURCE_CONTINUE;
  _r.loading = 0;
  if(_r.gesture == _WAIT)
  {
    _r.gesture = _PAINT;
    g_array_set_size(_r.stroke, 0);
    if(dt_app_screen_to_photo((float *)_r.early->data, _r.early->len / 2))
      g_array_append_vals(_r.stroke, _r.early->data, _r.early->len);
    if(_r.early_done) _painted_end();
  }
  dt_app_canvas_redraw();
  return G_SOURCE_REMOVE;
}

static gboolean _is_loading(void)
{
  if(!_r.loading && dt_app_screen_scale() == 0.0f && dt_app_view() == DT_APP_PHOTO)
    _r.loading = g_timeout_add(30, _loaded, NULL);
  return _r.loading != 0;
}

static void _add_early_point(const dt_app_pointer_t *p)
{
  const float point[2] = { p->x, p->y };
  g_array_append_vals(_r.early, point, 2);
}

static gboolean _pressed(const dt_app_pointer_t *p)
{
  if(p->button != GDK_BUTTON_PRIMARY) return FALSE;
  _finish();
  if(_is_loading())
  {
    // on an empty screen nobody sees what the click is for
    if(_r.gesture == _WAIT || dt_app_screen_state() == DT_APP_SCREEN_EMPTY) return TRUE;
    _r.gesture = _WAIT;
    _r.early_done = FALSE;
    g_array_set_size(_r.early, 0);
    _add_early_point(p);
    return TRUE;
  }
  _r.pressed_x = p->x;
  _r.pressed_y = p->y;
  _r.from[0] = p->u;
  _r.from[1] = p->v;
  _r.moving = FALSE;
  _r.fresh = FALSE;

  if(p->alt)
  {
    // what is not seen is not removed. Beside the photo they come with the
    // rectangle
    if(!_marks_visible()) return p->on_photo;
    _r.gesture = _REMOVE;
    _r.to[0] = p->x;
    _r.to[1] = p->y;
    return TRUE;
  }

  dt_mask_id_t id;
  const _part_t part = _part_at(p, &id);
  if(part)
  {
    if(id != _r.chosen) dt_app_retouche_select(id);
    const dt_app_correction_t *c = _find(id);
    if(!c || !_begin(part == _ON_SOURCE ? _SOURCE : _MOVE)) return TRUE;
    memcpy(_r.start, c->points, 2 * sizeof(float));
    memcpy(_r.start + 2, c->source, 2 * sizeof(float));
    return TRUE;
  }
  if(!p->on_photo) return FALSE;
  _r.gesture = _PAINT;
  g_array_set_size(_r.stroke, 0);
  _add_stroke_point(p);
  dt_app_canvas_redraw();
  return TRUE;
}

static gboolean _moved(const dt_app_pointer_t *p)
{
  _r.away = FALSE;
  if(!p->button)
  {
    if(_r.fresh && hypot(p->x - _r.pressed_x, p->y - _r.pressed_y) > 4.0) _r.fresh = FALSE;
    // the circles of the brush follow the pointer
    dt_app_canvas_redraw();
    return FALSE;
  }
  if(_r.gesture == _WAIT)
  {
    _add_early_point(p);
    return TRUE;
  }
  // a click is never perfectly still
  if(!_r.moving && hypot(p->x - _r.pressed_x, p->y - _r.pressed_y) < 3.0) return TRUE;
  _r.moving = TRUE;
  if(_r.gesture == _PAINT)
  {
    _add_stroke_point(p);
    dt_app_canvas_redraw();
  }
  else if(_r.gesture == _REMOVE)
  {
    _r.to[0] = p->x;
    _r.to[1] = p->y;
    dt_app_canvas_redraw();
  }
  else if((_r.gesture == _MOVE || _r.gesture == _SOURCE) && _r.live)
  {
    dt_app_correction_t *c = _r.live;
    const float d[2] = { p->u - _r.from[0], p->v - _r.from[1] };
    if(_r.gesture == _MOVE)
      for(int k = 0; k < 2; k++)
      {
        const float step = _r.start[k] + d[k] - c->points[k];
        for(int i = 0; i < c->count; i++) c->points[2 * i + k] += step;
        c->source[k] = _r.start[2 + k] + d[k];
      }
    else
    {
      for(int k = 0; k < 2; k++) c->source[k] = _r.start[2 + k] + d[k];
      c->auto_source = c->doubt = FALSE;
      c->by_hand = TRUE;
    }
    _changed();
  }
  return TRUE;
}

// fewer points: the curve passes through them, and each one costs
static dt_app_correction_t *_painted(void)
{
  const int count = _r.stroke->len / 2;
  int width = 1, height = 1;
  dt_app_photo_size(&width, &height);
  const float side = MIN(width, height);
  const float unit[2] = { width / side, height / side };
  dt_app_correction_t *c = g_new0(dt_app_correction_t, 1);
  c->tool = _r.tool;
  c->radius = _radius();
  c->soft = _softness();
  c->opacity = _r.brush[2] / 100.0f;
  c->auto_source = TRUE;
  c->points = g_new(float, 2 * (STROKE_MAX + 2));
  memcpy(c->points, _r.stroke->data, 2 * sizeof(float));
  c->count = 1;
  const float pixel = 1.0f / MAX(1.0f, _length(c->points, 1.0f));

  // as lengths, the same both ways
  float *raw = g_new(float, 2 * count);
  memcpy(raw, _r.stroke->data, 2 * count * sizeof(float));
  float length = 0.0f;
  for(int i = 0; i < count; i++)
  {
    for(int k = 0; k < 2; k++) raw[2 * i + k] *= unit[k];
    if(i) length += hypotf(raw[2 * i] - raw[2 * i - 2], raw[2 * i + 1] - raw[2 * i - 1]);
  }
  if(length >= MAX(3.0f * pixel, 0.25f * c->radius))
  {
    const float step = MAX(MAX(5.0f * pixel, 0.4f * c->radius), length / (STROKE_MAX - 2));
    float since = 0.0f;
    for(int i = 1; i < count && c->count < STROKE_MAX; i++)
    {
      const float dx = raw[2 * i] - raw[2 * i - 2], dy = raw[2 * i + 1] - raw[2 * i - 1];
      const float d = hypotf(dx, dy);
      // a fast hand leaves long gaps: they are lines
      float t = step - since;
      for(; t <= d && c->count < STROKE_MAX; t += step)
      {
        c->points[2 * c->count] = (raw[2 * i - 2] + dx * t / d) / unit[0];
        c->points[2 * c->count + 1] = (raw[2 * i - 1] + dy * t / d) / unit[1];
        c->count++;
      }
      since = d - (t - step);
    }
    // it ends where the hand stopped
    if(c->count > 2 && since < 0.5f * step) c->count--;
    if(c->count > 1 || since > 0.0f)
    {
      memcpy(c->points + 2 * c->count, (float *)_r.stroke->data + 2 * (count - 1),
             2 * sizeof(float));
      c->count++;
    }
  }
  g_free(raw);
  return c;
}

// turned off, the correction of a dust is not seen: a click there wants it back
static gboolean _is_there(const dt_app_correction_t *c)
{
  int width = 0, height = 0;
  dt_app_photo_size(&width, &height);
  const float side = MIN(width, height);
  if(c->count > 1 || side < 1.0f) return FALSE;
  for(const GList *l = _r.corrections; l; l = g_list_next(l))
  {
    const dt_app_correction_t *old = l->data;
    if(old->count == 1 && old->tool != DT_APP_OTHER
       && hypotf((old->points[0] - c->points[0]) * width / side,
                 (old->points[1] - c->points[1]) * height / side) <= old->radius)
      return TRUE;
  }
  return FALSE;
}

static void _painted_end(void)
{
  _r.gesture = _NONE;
  if(_r.imgid != dt_app_photo() || _r.stroke->len < 2) return;
  dt_app_correction_t *c = _painted();
  g_array_set_size(_r.stroke, 0);
  if(_r.is_off && _is_there(c))
  {
    dt_app_corrections_turn_on();
    _reload();
  }
  else if(dt_app_corrections_add(c, 1, NULL))
  {
    dt_app_retouche_select(c->id);
    _r.fresh = TRUE;
  }
  else
    dt_app_error("La retouche n’a pas abouti", NULL, NULL, NULL);
  dt_app_correction_free(c);
}

static void _removed(const dt_app_pointer_t *p)
{
  _r.gesture = _NONE;
  if(_r.imgid != dt_app_photo()) return;
  GArray *ids = g_array_new(FALSE, FALSE, sizeof(dt_mask_id_t));
  dt_mask_id_t id;
  if(!_r.moving)
  {
    if(_part_at(p, &id)) g_array_append_val(ids, id);
  }
  else
  {
    const float x0 = MIN(_r.pressed_x, _r.to[0]), x1 = MAX(_r.pressed_x, _r.to[0]);
    const float y0 = MIN(_r.pressed_y, _r.to[1]), y1 = MAX(_r.pressed_y, _r.to[1]);
    for(const GList *l = _r.corrections; l; l = g_list_next(l))
    {
      const dt_app_correction_t *c = l->data;
      float at[2] = { c->points[0], c->points[1] };
      // where its ring is
      if(dt_app_photo_to_screen(at, 1) && at[0] >= x0 && at[0] <= x1 && at[1] >= y0 && at[1] <= y1)
        g_array_append_val(ids, c->id);
    }
  }
  if(ids->len) dt_app_corrections_remove((const dt_mask_id_t *)ids->data, ids->len);
  g_array_free(ids, TRUE);
  _reload();
}

static void _released(const dt_app_pointer_t *p)
{
  // where the hand stopped
  _r.pressed_x = _r.gesture == _PAINT ? p->x : _r.pressed_x;
  _r.pressed_y = _r.gesture == _PAINT ? p->y : _r.pressed_y;
  if(_r.gesture == _REMOVE)
    _removed(p);
  else if(_r.gesture == _WAIT)
    _r.early_done = TRUE;
  else if(_r.gesture == _PAINT)
    _painted_end();
  else
  {
    _finish();
    dt_app_canvas_redraw();
  }
}

// by the wheel or a key. Away from the chosen correction the hand is about to
// make another one: what is made stays as it is
static void _step(GtkWidget *slider,
                  const double by,
                  const dt_app_pointer_t *p)
{
  if(!slider || !gtk_widget_get_visible(slider)) return;
  // hidden marks change nothing to that
  if(p->on_photo && !_r.away && dt_is_valid_maskid(_r.chosen) && _from_chosen(p) > 0.0f)
  {
    _finish();
    _r.chosen = NO_MASKID;
    _reload();
  }
  dt_app_slider_set(slider, dt_app_slider_get(slider) + by);
  _slid(slider, NULL);
}

static gboolean _scrolled(const dt_app_pointer_t *p)
{
  if(!p->alt && !p->shift) return FALSE;
  _step(p->alt ? _r.size : _r.soft, (p->alt ? 2.0 : 5.0) * p->scroll, p);
  return TRUE;
}

// not in the table of the keys: Option and Shift may be needed to write them,
// as on a French Mac
static gboolean _key(const guint keyval,
                     const dt_app_key_state_t state,
                     const dt_app_pointer_t *p)
{
  const gboolean less = keyval == GDK_KEY_bracketleft || keyval == GDK_KEY_braceleft;
  const gboolean soft = keyval == GDK_KEY_braceleft || keyval == GDK_KEY_braceright;
  if(!less && keyval != GDK_KEY_bracketright && keyval != GDK_KEY_braceright) return FALSE;
  if(p->command) return FALSE;
  if(state != DT_APP_KEY_RELEASED && (_r.gesture == _NONE || _r.gesture == _SLIDER))
    _step(soft ? _r.soft : _r.size, (soft ? 5.0 : 2.0) * (less ? -1.0 : 1.0), p);
  return TRUE;
}

static void _entered(void)
{
  _r.away = FALSE;
  dt_app_canvas_redraw();
}

static void _left(void)
{
  _r.away = TRUE;
  dt_app_canvas_redraw();
}

static const char *_cursor(const dt_app_pointer_t *p)
{
  if(_r.gesture == _MOVE || _r.gesture == _SOURCE) return "grabbing";
  if(_is_loading()) return "progress";
  // a hand would hide what has just been corrected
  if(_r.fresh) return "none";
  if(_r.gesture == _REMOVE || (p->alt && p->on_photo)) return "crosshair";
  dt_mask_id_t id;
  if(_r.gesture == _NONE && _part_at(p, &id)) return id == _r.chosen ? "grab" : "pointer";
  if(!p->on_photo && _r.gesture == _NONE) return NULL;
  const float at[2] = { p->u, p->v };
  return _length(at, _radius()) * (1.0f + _softness()) > BRUSH_SEEN ? "none" : "crosshair";
}

/* ---- the drawing ---- */

static void _white_on_black(cairo_t *cr,
                            const double width)
{
  cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.55);
  cairo_set_line_width(cr, width + 1.6);
  cairo_stroke_preserve(cr);
  cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
  cairo_set_line_width(cr, width);
  cairo_stroke(cr);
}

static void _path(cairo_t *cr,
                  const float *points,
                  const int count)
{
  cairo_new_path(cr);
  cairo_move_to(cr, points[0], points[1]);
  if(count < 2) cairo_line_to(cr, points[0], points[1]);
  // the curve of corrections.c
  for(int i = 1; i < count; i++)
  {
    const float *a = points + 2 * i - 2, *b = points + 2 * i;
    const float *before = i > 1 ? a - 2 : NULL, *after = i < count - 1 ? b + 2 : NULL;
    double h[4];
    for(int k = 0; k < 2; k++)
    {
      h[k] = a[k] + (b[k] - (before ? before[k] : 2.0f * a[k] - b[k])) / 6.0;
      h[2 + k] = b[k] - ((after ? after[k] : 2.0f * b[k] - a[k]) - a[k]) / 6.0;
    }
    cairo_curve_to(cr, h[0], h[1], h[2], h[3], b[0], b[1]);
  }
}

// the outline of what a line or a point covers: nothing is drawn inside
static void _zone(cairo_t *cr,
                  const float *points,
                  const int count,
                  const float radius)
{
  if(count < 2)
  {
    // many times lighter than the group below
    cairo_new_path(cr);
    cairo_arc(cr, points[0], points[1], radius, 0.0, 2.0 * G_PI);
    _white_on_black(cr, 1.2);
    return;
  }
  cairo_save(cr);
  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
  cairo_push_group(cr);
  _path(cr, points, count);
  // each one replaces the middle of the one before: dark, white, dark, nothing
  const struct { double wider, light, alpha; } lines[] =
    { { 2.8, 0.0, 0.55 }, { 1.2, 1.0, 1.0 }, { -1.2, 0.0, 0.55 }, { -2.8, 0.0, 0.0 } };
  cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
  for(int i = 0; i < G_N_ELEMENTS(lines); i++)
  {
    const double light = lines[i].light;
    cairo_set_source_rgba(cr, light, light, light, lines[i].alpha);
    cairo_set_line_width(cr, 2.0 * radius + lines[i].wider);
    cairo_stroke_preserve(cr);
  }
  cairo_new_path(cr);
  cairo_pop_group_to_source(cr);
  cairo_paint(cr);
  cairo_restore(cr);
}

static void _draw_marks(cairo_t *cr,
                        const int width,
                        const int height,
                        const gboolean chosen_too)
{
  const int count = g_list_length(_r.corrections);
  if(!count) return;
  float *marks = g_new(float, 2 * count);
  int i = 0;
  for(const GList *l = _r.corrections; l; l = g_list_next(l), i++)
    memcpy(marks + 2 * i, ((dt_app_correction_t *)l->data)->points, 2 * sizeof(float));
  if(dt_app_photo_to_screen(marks, count))
  {
    // all in one path: there may be hundreds
    cairo_new_path(cr);
    i = 0;
    for(const GList *l = _r.corrections; l; l = g_list_next(l), i++)
      if((chosen_too || ((dt_app_correction_t *)l->data)->id != _r.chosen) && marks[2 * i] > -10.0f
         && marks[2 * i + 1] > -10.0f && marks[2 * i] < width + 10.0f
         && marks[2 * i + 1] < height + 10.0f)
      {
        cairo_new_sub_path(cr);
        cairo_arc(cr, marks[2 * i], marks[2 * i + 1], RING, 0.0, 2.0 * G_PI);
      }
    _white_on_black(cr, 1.2);
  }
  g_free(marks);
}

static void _draw_chosen(cairo_t *cr)
{
  const dt_app_correction_t *c = _chosen();
  float *here = c ? _on_screen(c, FALSE) : NULL, *there = c ? _on_screen(c, TRUE) : NULL;
  if(here && there)
  {
    const float radius = MAX(RING, _length(c->points, dt_app_correction_edge(c)));
    const float dx = there[0] - here[0], dy = there[1] - here[1], far = hypotf(dx, dy);
    if(_r.gesture == _NONE && far > 2.0f * radius)
    {
      // from edge to edge: it covers neither of them
      const float x = dx * radius / far, y = dy * radius / far;
      cairo_new_path(cr);
      cairo_move_to(cr, here[0] + x, here[1] + y);
      cairo_line_to(cr, there[0] - x, there[1] - y);
      _white_on_black(cr, 0.8);
    }
    _zone(cr, there, c->count, radius);
    _zone(cr, here, c->count, radius);
  }
  g_free(here);
  g_free(there);
}

static void _draw_painted(cairo_t *cr)
{
  // while the photo loads, only the places in the view are known
  const GArray *painted = _r.gesture == _WAIT ? _r.early : _r.stroke;
  const int count = painted->len / 2;
  if(!count) return;
  float *points = g_new(float, 2 * count);
  memcpy(points, painted->data, 2 * count * sizeof(float));
  const float radius = _r.gesture == _WAIT ? 6.0f : _length(points, _radius());
  if(_r.gesture != _WAIT && !dt_app_photo_to_screen(points, count))
  {
    g_free(points);
    return;
  }
  cairo_save(cr);
  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
  cairo_push_group(cr);
  cairo_new_path(cr);
  cairo_move_to(cr, points[0], points[1]);
  cairo_line_to(cr, points[0], points[1]);
  for(int i = 1; i < count; i++) cairo_line_to(cr, points[2 * i], points[2 * i + 1]);
  // its dark edge is for a white photo
  cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
  cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.5);
  cairo_set_line_width(cr, 2.0 * radius + 1.5);
  cairo_stroke_preserve(cr);
  cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.45);
  cairo_set_line_width(cr, 2.0 * radius);
  cairo_stroke(cr);
  cairo_pop_group_to_source(cr);
  cairo_paint(cr);
  cairo_restore(cr);
  g_free(points);
}

static void _draw_rectangle(cairo_t *cr)
{
  if(!_r.moving) return;
  const double dashes[] = { 4.0, 3.0 };
  cairo_save(cr);
  cairo_new_path(cr);
  cairo_rectangle(cr, _r.pressed_x, _r.pressed_y, _r.to[0] - _r.pressed_x, _r.to[1] - _r.pressed_y);
  cairo_set_dash(cr, dashes, 2, 0.0);
  _white_on_black(cr, 1.0);
  cairo_restore(cr);
}

static void _draw_brush(cairo_t *cr,
                        const dt_app_pointer_t *p)
{
  const float at[2] = { p->u, p->v };
  const float full = _length(at, _radius());
  const float edge = full * (1.0f + _softness());
  if(edge <= BRUSH_SEEN) return;
  cairo_new_path(cr);
  cairo_arc(cr, p->x, p->y, edge, 0.0, 2.0 * G_PI);
  _white_on_black(cr, 1.2);
  if(full < 5.0f || edge - full < 1.5f) return;
  const double dashes[] = { 3.0, 3.0 };
  cairo_save(cr);
  cairo_arc(cr, p->x, p->y, full, 0.0, 2.0 * G_PI);
  cairo_set_dash(cr, dashes, 2, 0.0);
  _white_on_black(cr, 0.8);
  cairo_restore(cr);
}

static gboolean _screen(_seen_t *s);
static void _forget_sweep(void);

// what was seen of the photo, at the bottom right
static void _draw_map(cairo_t *cr,
                      const int width,
                      const int height)
{
  if(!_r.seen->len) return;
  if(darktable.develop->full.zoom == DT_ZOOM_FIT)
  {
    // all of it is on screen: the sweep is over
    _forget_sweep();
    return;
  }
  int w = 0, h = 0;
  _seen_t now;
  if(!dt_dev_get_processed_size(&darktable.develop->full, &w, &h) || w < 1 || h < 1 || !_screen(&now))
    return;
  const double scale = MIN(96.0 / w, 96.0 / h);
  cairo_save(cr);
  cairo_translate(cr, width - w * scale - 14.0, height - h * scale - 14.0);
  cairo_rectangle(cr, -1.0, -1.0, w * scale + 2.0, h * scale + 2.0);
  cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.75);
  cairo_fill(cr);
  cairo_scale(cr, w * scale, h * scale);
  cairo_new_path(cr);
  for(guint i = 0; i < _r.seen->len; i++)
  {
    const _seen_t *s = &g_array_index(_r.seen, _seen_t, i);
    cairo_rectangle(cr, s->x, s->y, s->width, s->height);
  }
  // one path: they overlap, and stay one tone
  cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.45);
  cairo_fill(cr);
  cairo_restore(cr);
  cairo_save(cr);
  cairo_translate(cr, width - w * scale - 14.0, height - h * scale - 14.0);
  cairo_new_path(cr);
  cairo_rectangle(cr, now.x * w * scale, now.y * h * scale, now.width * w * scale,
                  now.height * h * scale);
  _white_on_black(cr, 1.5);
  cairo_restore(cr);
}

static void _draw(cairo_t *cr,
                  const int width,
                  const int height,
                  const dt_app_pointer_t *p)
{
  dt_app_looks_draw(cr, width, height);
  if(_r.gesture == _PAINT || (_r.gesture == _WAIT && !_r.early_done))
    _draw_painted(cr);
  else if((_r.gesture == _MOVE || _r.gesture == _SOURCE) && !_r.marks_hidden && !_r.without)
    _draw_chosen(cr);
  else if(_r.gesture == _REMOVE)
  {
    _draw_marks(cr, width, height, TRUE);
    _draw_rectangle(cr);
  }
  else if(_marks_shown(p))
  {
    const gboolean near = _from_chosen(p) < NEAR;
    _draw_marks(cr, width, height, !near);
    if(near) _draw_chosen(cr);
  }
  _draw_map(cr, width, height);
  dt_mask_id_t id;
  if(p && (_r.gesture == _PAINT
           || ((_r.gesture == _NONE || _r.gesture == _SLIDER) && p->on_photo && !_r.away
               && !_r.fresh && !_part_at(p, &id))))
    _draw_brush(cr, p);
}

/* ---- keys ---- */

static gboolean _leave_out(void)
{
  _finish();
  if(!_find(_r.chosen)) return FALSE;
  _r.without = TRUE;
  dt_app_correction_leave_out(_r.chosen);
  dt_app_canvas_redraw();
  return TRUE;
}

static void _put_back(void)
{
  _r.without = FALSE;
  dt_app_correction_leave_out(NO_MASKID);
  dt_app_canvas_redraw();
}

static gboolean _original(void)
{
  dt_app_looks_original(TRUE);
  return TRUE;
}

static void _original_end(void)
{
  dt_app_looks_original(FALSE);
}

static gboolean _reveal(void)
{
  _set_reveal(!dt_app_looks_revealing());
  return TRUE;
}

static gboolean _hide_marks(void)
{
  _r.marks_hidden = !_r.marks_hidden;
  dt_app_toast(_r.marks_hidden ? "Repères cachés (H)" : "Repères affichés");
  dt_app_canvas_redraw();
  return TRUE;
}

/* ---- the sweep ---- */

// the part of the cropped photo that is on screen
static gboolean _screen(_seen_t *s)
{
  dt_dev_viewport_t *port = &darktable.develop->full;
  int w = 0, h = 0;
  const float scale = dt_app_screen_scale();
  if(!(scale > 0.0f) || !dt_dev_get_processed_size(port, &w, &h) || w < 1 || h < 1) return FALSE;
  float center[2] = { port->zoom_x, port->zoom_y };
  dt_dev_distort_transform_plus(darktable.develop, port->pipe, 0, DT_DEV_TRANSFORM_DIR_ALL_GEOMETRY,
                                center, 1);
  const float width = port->width / (scale * w), height = port->height / (scale * h);
  const float x0 = MAX(0.0f, center[0] / w - 0.5f * width);
  const float y0 = MAX(0.0f, center[1] / h - 0.5f * height);
  const float x1 = MIN(1.0f, center[0] / w + 0.5f * width);
  const float y1 = MIN(1.0f, center[1] / h + 0.5f * height);
  *s = (_seen_t){ x0, y0, x1 - x0, y1 - y0 };
  return x1 > x0 && y1 > y0;
}

static void _forget_sweep(void)
{
  _r.step = 0;
  g_array_set_size(_r.seen, 0);
}

static gboolean _sweep(void)
{
  _finish();
  dt_dev_viewport_t *port = &darktable.develop->full;
  int w = 0, h = 0;
  if(port->zoom == DT_ZOOM_FIT)
  {
    _forget_sweep();
    dt_app_set_detail(TRUE);
  }
  const float scale = dt_app_screen_scale();
  if(!(scale > 0.0f) || !dt_dev_get_processed_size(port, &w, &h) || w < 1 || h < 1) return FALSE;
  float x, y;
  const int count = dt_app_sweep(port->width / (scale * w), port->height / (scale * h), _r.step, &x, &y);
  if(_r.step >= count)
  {
    // all of it was seen: once more would only confuse the map
    _forget_sweep();
    dt_app_set_detail(FALSE);
    dt_app_toast("Balayage terminé");
    return TRUE;
  }
  dt_dev_zoom_move(port, DT_ZOOM_POSITION, 0.0f, 0, x - 0.5f, y - 0.5f, TRUE);
  _r.step++;
  _seen_t now;
  if(_screen(&now)) g_array_append_val(_r.seen, now);
  gchar *text = g_strdup_printf("Balayage %d / %d", _r.step, count);
  dt_app_toast(text);
  g_free(text);
  dt_app_canvas_redraw();
  return TRUE;
}

/* ---- the tool ---- */

static void _opened(void)
{
  // darktable's own module would show its shapes, and undo the crop
  dt_app_module_focus(NULL);
  _r.imgid = dt_app_photo();
  _reload();
  if(gtk_widget_get_visible(_r.threshold)) _set_reveal(TRUE);
}

static void _stop(void)
{
  _finish();
  _r.gesture = _NONE;
  if(_r.without) _put_back();
  g_array_set_size(_r.stroke, 0);
  dt_app_looks_stop();
}

static void _closed(void)
{
  _stop();
}

static void _photo_changed(const dt_imgid_t imgid)
{
  if(imgid != _r.imgid)
  {
    // the gesture was for the other photo
    if(_r.live) dt_app_corrections_end();
    dt_app_correction_free(_r.live);
    _r.live = NULL;
    _r.grown = _r.pending = FALSE;
    _stop();
    dt_app_corrections_forget();
    _forget_sweep();
    _r.chosen = NO_MASKID;
    _r.imgid = imgid;
    if(dt_app_tool_is_open("retouche") && gtk_widget_get_visible(_r.threshold)) _set_reveal(TRUE);
  }
  _reload();
  _check_reset();
}

static void _history_changed(void)
{
  _check_reset();
  if(!_r.live) _reload();
}

static gboolean _escape(void)
{
  if(_r.gesture == _PAINT || _r.gesture == _WAIT || _r.gesture == _REMOVE)
  {
    // the button is still down: what follows until it is released is nothing
    _r.gesture = _NONE;
    g_array_set_size(_r.stroke, 0);
    dt_app_canvas_redraw();
    return TRUE;
  }
  if(dt_is_valid_maskid(_r.chosen))
  {
    _finish();
    _r.chosen = NO_MASKID;
    _reload();
    return TRUE;
  }
  return FALSE;
}

static gboolean _used(const dt_imgid_t imgid)
{
  return dt_app_corrections_count(NULL) > 0 || dt_app_corrections_elsewhere() > 0;
}

/* ---- for the tests ---- */

static void _numbers(GString *json,
                     const float *values,
                     const int count)
{
  for(int i = 0; i < count; i++)
  {
    if(i) g_string_append_c(json, ',');
    dt_app_probe_number(json, values[i]);
  }
}

static void _describe(GString *json)
{
  int passes = 0;
  const int count = dt_app_corrections_count(&passes);
  g_string_append_printf(json, "\"tool\":%d,\"count\":%d,\"passes\":%d,\"chosen\":%d,"
                         "\"marks_hidden\":%s,\"reveal\":%s,\"original\":%s,\"step\":%d,"
                         "\"size\":", _r.tool, count, passes, _r.chosen,
                         _r.marks_hidden ? "true" : "false",
                         dt_app_looks_revealing() ? "true" : "false",
                         dt_app_looks_original_ready() ? "true" : "false", _r.step);
  dt_app_probe_number(json, _r.brush[0]);
  g_string_append(json, ",\"soft\":");
  dt_app_probe_number(json, _r.brush[1]);
  g_string_append(json, ",\"opacity\":");
  dt_app_probe_number(json, _r.brush[2]);
  g_string_append_printf(json, ",\"elsewhere\":%d", dt_app_corrections_elsewhere());
  g_string_append(json, ",\"corrections\":[");
  GList *list = dt_app_corrections_list();
  // enough for the tests; there may be hundreds
  int shown = 0;
  for(const GList *l = list; l && shown < 40; l = g_list_next(l), shown++)
  {
    const dt_app_correction_t *c = l->data;
    if(shown) g_string_append_c(json, ',');
    g_string_append_printf(json, "{\"id\":%d,\"tool\":%d,\"points\":[", c->id, c->tool);
    _numbers(json, c->points, 2 * c->count);
    g_string_append(json, "],\"source\":[");
    _numbers(json, c->source, 2);
    g_string_append(json, "],\"values\":[");
    const float values[] = { c->radius, c->soft, c->opacity };
    _numbers(json, values, 3);
    g_string_append_printf(json, "],\"disabled\":%s,\"auto\":%s,\"doubt\":%s,\"pass\":%d}",
                           c->disabled ? "true" : "false", c->auto_source ? "true" : "false",
                           c->doubt ? "true" : "false", c->pass);
  }
  dt_app_corrections_free(list);
  static const char *const states[] = { "empty", "shown", "ready" };
  g_string_append_printf(json, "],\"screen\":\"%s\"", states[dt_app_screen_state()]);
}

/* retouche view <u> <v>: where it is in the view, and a tenth of the smallest side
   retouche photo <x> <y>: the other way
   retouche add <n>: n discs on a regular net, in one step
   retouche enable|disable|remove <id> ... */
static void _probe(const char *argument,
                   GString *answer)
{
  gchar **words = g_strsplit(argument, " ", -1);
  const int count = g_strv_length(words);
  const gint64 start = g_get_monotonic_time();
  if(count == 3 && (!strcmp(words[0], "view") || !strcmp(words[0], "photo")))
  {
    float point[3] = { g_ascii_strtod(words[1], NULL), g_ascii_strtod(words[2], NULL) };
    point[2] = _length(point, 0.1f);
    if(!strcmp(words[0], "view"))
      dt_app_photo_to_screen(point, 1);
    else
      dt_app_screen_to_photo(point, 1);
    g_string_append_c(answer, '[');
    _numbers(answer, point, 3);
    g_string_append_c(answer, ']');
  }
  else if(count == 2 && !strcmp(words[0], "add"))
  {
    const int n = CLAMP(atoi(words[1]), 1, 2000);
    const int across = (int)ceil(sqrt(n));
    dt_app_correction_t *list = g_new0(dt_app_correction_t, n);
    float *points = g_new(float, 2 * n);
    for(int i = 0; i < n; i++)
    {
      points[2 * i] = 0.1f + 0.8f * (i % across + 0.5f) / across;
      points[2 * i + 1] = 0.1f + 0.8f * (i / across + 0.5f) / across;
      list[i] = (dt_app_correction_t){ .tool = DT_APP_HEAL, .count = 1, .points = points + 2 * i,
                                       .radius = 0.004f, .soft = 0.3f, .opacity = 1.0f,
                                       .auto_source = TRUE };
    }
    const int added = dt_app_corrections_add(list, n, NULL);
    g_string_append_printf(answer, "[%d,%d]", added, (int)((g_get_monotonic_time() - start) / 1000));
    g_free(points);
    g_free(list);
    _reload();
  }
  else if(count >= 2)
  {
    dt_mask_id_t *ids = g_new(dt_mask_id_t, count - 1);
    for(int i = 1; i < count; i++) ids[i - 1] = atoi(words[i]);
    const int done = !strcmp(words[0], "remove")
      ? dt_app_corrections_remove(ids, count - 1)
      : dt_app_corrections_enable(ids, count - 1, !strcmp(words[0], "enable"));
    g_string_append_printf(answer, "%d", done);
    g_free(ids);
    _reload();
  }
  g_strfreev(words);
}

void dt_app_retouche_register(void)
{
  static const dt_app_key_t keys[] =
  {
    { "retouche/balayer", "space", "Balayer la photo zoomée", "Retouche", _sweep },
    { "retouche/autre-source", "slash", "Autre source", "Retouche", _other_source },
    { "retouche/supprimer", "BackSpace", "Supprimer la correction", "Retouche", _remove },
    { "retouche/supprimer-2", "Delete", NULL, NULL, _remove },
    { "retouche/sans", "v", "Voir sans cette correction", "Retouche", _leave_out, _put_back },
    { "retouche/original", "o", "Voir l’original", "Retouche", _original, _original_end },
    { "retouche/taches", "a", "Visualiser les taches", "Retouche", _reveal },
    // listed by the frame, that has it for the other tools
    { "retouche/reperes", "h", NULL, NULL, _hide_marks },
    { "retouche/taille", "", "Taille", "Retouche", .shown = "[ ]" },
    { "retouche/taille-2", "", "Taille", "Retouche", .shown = "Option + molette" },
    { "retouche/douceur", "", "Douceur du bord", "Retouche", .shown = "Maj + [ ]" },
    { "retouche/douceur-2", "", "Douceur du bord", "Retouche", .shown = "Maj + molette" },
    { "retouche/supprimer-3", "", "Supprimer une ou plusieurs corrections", "Retouche",
      .shown = "Option + clic ou glisser" },
    { NULL }
  };
  static const dt_app_canvas_t canvas =
  {
    .pressed = _pressed,
    .moved = _moved,
    .released = _released,
    .scrolled = _scrolled,
    .key = _key,
    .entered = _entered,
    .left = _left,
    .draw = _draw,
    .cursor = _cursor,
    .settle = _finish,
  };
  static const dt_app_tool_t tool =
  {
    .id = "retouche",
    .title = "Retouche",
    .tooltip = "Retouche (T)",
    .icon = DT_APP_ICON_RETOUCH,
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
  dt_app_screen_init();
  _r.stroke = g_array_new(FALSE, FALSE, sizeof(float));
  _r.early = g_array_new(FALSE, FALSE, sizeof(float));
  _r.seen = g_array_new(FALSE, FALSE, sizeof(_seen_t));
  dt_app_register_tool(&tool);
  dt_app_probe_connect("retouche", _probe);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
