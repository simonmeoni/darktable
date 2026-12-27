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

#include "gui/app/peau/peau.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/app_widgets.h"
#include "gui/app/masques/masques_find.h"
#include "gui/app/masques/masques_look.h"
#include "gui/app/masques/masques_modules.h"
#include "gui/app/masques/masques_stroke.h"
#include "gui/app/peau/keep.h"
#include "gui/app/retouche/brush.h"
#include "gui/app/retouche/retouche.h"
#include "gui/gtk.h"

#include "control/control.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "develop/pixelpipe_hb.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef enum _mode_t
{
  _NO_MODE = 0,
  _PICK,  // a click on a spot chooses it
  _PAINT, // the zone
  _ERASE,
} _mode_t;

typedef struct _mark_t
{
  float u, v, radius;
  gboolean checked;
} _mark_t;

static dt_app_spots_search_t _search;

static struct
{
  GtkWidget *section, *look, *pick, *found, *correct, *kept;
  GtkWidget *sliders[DT_APP_SKIN_SETTINGS], *elsewhere, *none, *lost, *show;
  GtkWidget *paint, *erase, *redo, *size;

  dt_imgid_t imgid;
  gboolean searching;  // the spots of imgid
  GArray *marks;       // _mark_t, chosen and not yet corrected
  GArray *kept_marks;  // dt_app_kept_t
  dt_app_skin_t *skin; // as in the history
  gboolean no_skin;    // it was looked for, and there is none
  gboolean is_lost;    // the file of the zone
  gboolean asked;      // it is being looked for
  gboolean show_found; // and shown then
  gboolean shown;      // the zone
  _mode_t mode;
  float brush[2];      // sizes for a spot and for the zone

  // a slider being moved
  gboolean live;
  double v[DT_APP_SKIN_SETTINGS];
  unsigned pending;    // bits of dt_app_skin_setting_t
  gint64 touched;
  guint timer;

  GArray *stroke;      // u, v
  gboolean pressed;
  gboolean menu;       // to be opened
  float menu_at[3];    // u, v, radius of the mark that has the menu
} _s = { .brush = { 14.0f, 45.0f } };

static void _reload(void);

/* ---- the panel follows ---- */

static int _checked(void)
{
  int count = 0;
  for(guint i = 0; i < _s.marks->len; i++) count += g_array_index(_s.marks, _mark_t, i).checked;
  return count;
}

static void _show_panel(void)
{
  if(!_s.section) return;
  gtk_widget_set_visible(_s.look, _search != NULL);
  gtk_widget_set_sensitive(_s.look, !_s.searching);
  dt_app_button_set_active(_s.pick, _s.mode == _PICK);
  const int checked = _checked();
  gtk_widget_set_visible(_s.found, _s.marks->len > 0);
  gchar *text = checked > 1 ? g_strdup_printf("Corriger les %d boutons", checked)
                            : g_strdup("Corriger le bouton");
  gtk_label_set_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(_s.correct))), text);
  g_free(text);
  gtk_widget_set_sensitive(_s.correct, checked > 0);
  text = _s.kept_marks->len > 1 ? g_strdup_printf("%d marques à toujours garder", _s.kept_marks->len)
                                : g_strdup("1 marque à toujours garder");
  gtk_label_set_text(GTK_LABEL(_s.kept), text);
  g_free(text);
  gtk_widget_set_visible(_s.kept, _s.kept_marks->len > 0);

  const gboolean zone = _s.skin && _s.skin->zone;
  static const double start[DT_APP_SKIN_SETTINGS] = DT_APP_SKIN_START;
  for(int i = 0; i < DT_APP_SKIN_SETTINGS; i++)
  {
    // what waits for the skin is still what is wanted
    if(!_s.live)
      dt_app_slider_set(_s.sliders[i], _s.pending & (1u << i) ? _s.v[i] : _s.skin ? _s.skin->v[i] : start[i]);
    gtk_widget_set_sensitive(_s.sliders[i], _s.skin || !_s.no_skin);
  }
  gtk_widget_set_visible(_s.elsewhere, _s.skin && (_s.skin->elsewhere || !_s.skin->zone));
  gtk_widget_set_visible(_s.none, _s.no_skin && !_s.skin);
  gtk_widget_set_visible(_s.lost, _s.is_lost);
  dt_app_check_set(_s.show, _s.shown);
  gtk_widget_set_sensitive(_s.show, _s.skin || !_s.no_skin);
  dt_app_button_set_active(_s.paint, _s.mode == _PAINT);
  dt_app_button_set_active(_s.erase, _s.mode == _ERASE);
  gtk_widget_set_sensitive(_s.paint, !_s.skin || zone);
  gtk_widget_set_sensitive(_s.erase, zone);
  gtk_widget_set_visible(_s.redo, _s.skin != NULL);
  gtk_widget_set_visible(_s.size, _s.mode != _NO_MODE);
  if(_s.mode != _NO_MODE) dt_app_slider_set(_s.size, _s.brush[_s.mode != _PICK]);
}

static const dt_app_canvas_t _canvas;

// above the retouch tool only while there is something to see or to do
static void _follow_canvas(void)
{
  const gboolean wanted = _s.section && gtk_widget_get_mapped(_s.section)
    && (_s.mode != _NO_MODE || _s.shown || _s.marks->len || _s.kept_marks->len);
  if(wanted) dt_app_canvas_push(&_canvas);
  else dt_app_canvas_pop(&_canvas);
  dt_app_canvas_redraw();
}

// darktable only has the zone of a module that is on if it is asked for it
static void _show_zone(const gboolean show)
{
  _s.shown = show && _s.skin;
  const dt_iop_module_t *module = _s.shown ? dt_app_skin_module() : NULL;
  if(module && dt_app_zone_look_keep())
    dt_dev_reprocess_center(darktable.develop, module->iop_order);
}

static void _found_skin(const dt_app_find_request_t *request,
                        const dt_app_find_end_t end,
                        dt_masks_form_t *form);

static gboolean _stop_looking(void)
{
  _s.pending = 0;
  _s.asked = _s.show_found = FALSE;
  return dt_app_find_cancel(_found_skin, NULL);
}

static void _forget_photo(void)
{
  _stop_looking();
  if(_s.timer) g_source_remove(_s.timer);
  if(_s.live) dt_app_masks_end();
  _s.timer = 0;
  _s.live = _s.menu = _s.pressed = _s.no_skin = _s.shown = _s.searching = FALSE;
  _s.mode = _NO_MODE;
  g_array_set_size(_s.marks, 0);
  g_array_set_size(_s.stroke, 0);
}

static void _reload(void)
{
  if(_s.imgid != dt_app_photo())
  {
    _forget_photo();
    _s.imgid = dt_app_photo();
  }
  dt_app_skin_free(_s.skin);
  _s.skin = dt_app_skin_get();
  if(!_s.skin) _s.shown = FALSE;
  _s.is_lost = FALSE;
  for(guint i = 0; _s.skin && _s.skin->zone && i < _s.skin->zone->areas->len; i++)
    if(dt_app_find_is_lost(((dt_app_area_t *)g_ptr_array_index(_s.skin->zone->areas, i))->form))
      _s.is_lost = TRUE;
  g_array_free(_s.kept_marks, TRUE);
  _s.kept_marks = dt_app_kept_list();
  _show_panel();
  _follow_canvas();
}

static void _changed(gpointer instance,
                     gpointer data)
{
  if(_s.section && gtk_widget_get_mapped(_s.section) && !_s.live) _reload();
}

/* ---- a slider: the photo follows it ---- */

static void _apply(void)
{
  // without a zone, it waits for what is being looked for
  if(!_s.pending || !_s.skin) return;
  for(int i = 0; i < DT_APP_SKIN_SETTINGS; i++)
    if(_s.pending & (1u << i)) dt_app_skin_set(i, _s.v[i]);
  _s.pending = 0;
}

static void _finish(void)
{
  if(!_s.live) return;
  if(_s.timer) g_source_remove(_s.timer);
  _s.timer = 0;
  _apply();
  dt_app_masks_end();
  _s.live = FALSE;
  if(!_s.asked) _s.pending = 0;
  _reload();
}

static gboolean _follow(gpointer data)
{
  const dt_develop_t *dev = darktable.develop;
  const gint64 idle = g_get_monotonic_time() - _s.touched;
  const gboolean ready = dev->full.pipe && dev->full.pipe->status == DT_DEV_PIXELPIPE_VALID;
  if(ready || idle > 150000) _apply();
  if(idle > 700000 && !darktable.control->button_down)
  {
    _s.timer = 0;
    _finish();
    return G_SOURCE_REMOVE;
  }
  return G_SOURCE_CONTINUE;
}

static void _look_for_skin(void);

static void _slid(GtkWidget *slider,
                  gpointer data)
{
  const int i = GPOINTER_TO_INT(data);
  if(!_s.live)
  {
    _s.live = TRUE;
    dt_app_masks_begin();
    _s.timer = g_timeout_add(30, _follow, NULL);
  }
  _s.v[i] = dt_app_slider_get(slider);
  _s.pending |= 1u << i;
  _s.touched = g_get_monotonic_time();
  // one looks at the skin, not at the zone
  if(_s.shown)
  {
    _s.shown = FALSE;
    dt_app_check_set(_s.show, FALSE);
    dt_app_canvas_redraw();
  }
  if(!_s.skin) _look_for_skin();
}

static void _slid_end(GtkWidget *slider,
                      gpointer data)
{
  _finish();
}

/* ---- the zone ---- */

// what was found, in place of what was found before; the brush strokes stay
static void _put_skin(dt_masks_form_t *form)
{
  dt_app_zone_t *zone = _s.skin && _s.skin->zone ? dt_app_zone_copy(_s.skin->zone) : dt_app_zone_new();
  for(int i = (int)zone->areas->len - 1; i >= 0; i--)
    if(((dt_app_area_t *)g_ptr_array_index(zone->areas, i))->kind != DT_APP_AREA_BRUSH)
      g_ptr_array_remove_index(zone->areas, i);
  // first, for the strokes to be made on it
  gpointer found = dt_app_zone_add_form(zone, DT_APP_COMBINE_ADD, form);
  memmove(zone->areas->pdata + 1, zone->areas->pdata, (zone->areas->len - 1) * sizeof(gpointer));
  zone->areas->pdata[0] = found;
  if(!dt_app_skin_set_zone(zone)) dt_app_error("La zone n’a pas pu être créée", NULL, NULL, NULL);
  dt_app_zone_free(zone);
}

static void _found_skin(const dt_app_find_request_t *request,
                        const dt_app_find_end_t end,
                        dt_masks_form_t *form)
{
  const gboolean show = _s.show_found, lost = _s.is_lost;
  const unsigned waiting = _s.pending;
  _s.asked = _s.show_found = FALSE;
  if(form || end == DT_APP_FIND_NOTHING) _s.no_skin = !form;
  if(!form)
  {
    _s.pending = 0;
    if(_s.skin && _s.no_skin) dt_app_toast("Pas de peau repérée sur cette photo");
    _finish();
    _reload();
    return;
  }
  dt_app_masks_begin();
  _put_skin(form);
  for(int i = 0; i < DT_APP_SKIN_SETTINGS; i++)
    if(waiting & (1u << i)) dt_app_skin_set(i, _s.v[i]);
  dt_app_masks_end();
  // the same shape as before for darktable, that keeps the photo without it
  if(lost)
  {
    dt_dev_reprocess_center(darktable.develop, 0);
    dt_dev_reprocess_preview(darktable.develop, 0);
  }
  _s.pending = 0;
  _reload();
  _show_zone(show);
  _show_panel();
  _follow_canvas();
}

static void _find_skin(const gboolean show)
{
  const dt_app_find_request_t request = { .what = DT_APP_FIND_SKIN };
  _s.show_found |= show;
  if(!_s.asked) _s.asked = dt_app_find(&request, _found_skin);
  if(!_s.asked) _s.show_found = FALSE;
}

static void _look_for_skin(void)
{
  _find_skin(FALSE);
}

static void _show_toggled(const int on,
                          gpointer data)
{
  _finish();
  if(on && !_s.skin)
  {
    dt_app_check_set(_s.show, FALSE);
    _find_skin(TRUE);
    return;
  }
  _show_zone(on);
  _follow_canvas();
}

static void _again_clicked(gpointer data)
{
  _finish();
  _find_skin(_s.shown);
}

static void _redo_clicked(gpointer data)
{
  _finish();
  dt_app_skin_remove();
  _s.mode = _NO_MODE;
  _reload();
}

static void _painted(void)
{
  if(!_s.stroke->len) return;
  const float radius = dt_app_brush_radius(_s.brush[1]);
  const gboolean erase = _s.mode == _ERASE;
  float points[2 * DT_APP_STROKE_POINTS];
  const int count = dt_app_stroke_thin((const float *)_s.stroke->data, _s.stroke->len / 2, radius,
                                       points);
  g_array_set_size(_s.stroke, 0);
  if(_s.skin && !_s.skin->zone) return;
  dt_app_zone_t *zone = _s.skin ? dt_app_zone_copy(_s.skin->zone) : dt_app_zone_new();
  dt_app_combine_t how = erase ? DT_APP_COMBINE_SUBTRACT : DT_APP_COMBINE_ADD;
  dt_app_area_t *last = zone->areas->len ? g_ptr_array_index(zone->areas, zone->areas->len - 1) : NULL;
  // strokes of one kind go together, in one brush
  const gboolean same = last && last->kind == DT_APP_AREA_BRUSH && last->inverse == erase;
  dt_app_area_add_stroke(same ? last : dt_app_zone_add_brush(zone, how), points, count, radius, 0.5f,
                         FALSE);
  dt_app_skin_set_zone(zone);
  dt_app_zone_free(zone);
  _reload();
  _show_zone(TRUE);
  _show_panel();
}

/* ---- the spots ---- */

static float _photo_distance(const float u0,
                             const float v0,
                             const float u1,
                             const float v1)
{
  float size[2] = { 1.0f, 1.0f };
  dt_app_mask_photo_size(size);
  return hypotf((u0 - u1) * size[0], (v0 - v1) * size[1]) / MIN(size[0], size[1]);
}

static int _mark_at(const float u,
                    const float v)
{
  int nearest = -1;
  float best = 0.0f;
  for(guint i = 0; i < _s.marks->len; i++)
  {
    const _mark_t *m = &g_array_index(_s.marks, _mark_t, i);
    const float d = _photo_distance(m->u, m->v, u, v);
    if(d > 1.3f * m->radius || (nearest >= 0 && d >= best)) continue;
    nearest = i;
    best = d;
  }
  return nearest;
}

static void _spots_found(const dt_app_spot_t *spots,
                         const int count,
                         const char *message)
{
  // the photo may have changed since
  if(!_s.searching || _s.imgid != dt_app_photo()) return;
  _s.searching = FALSE;
  GArray *kept = dt_app_kept_list();
  int found = 0;
  for(int i = 0; i < count; i++)
  {
    const _mark_t m = { spots[i].u, spots[i].v, spots[i].radius, spots[i].sure };
    if(m.u < 0.0f || m.u > 1.0f || m.v < 0.0f || m.v > 1.0f || m.radius <= 0.0f
       || dt_app_is_kept(kept, m.u, m.v, m.radius) || _mark_at(m.u, m.v) >= 0)
      continue;
    g_array_append_val(_s.marks, m);
    found++;
  }
  g_array_free(kept, TRUE);
  if(message) dt_app_error("La recherche n’a pas pu se faire", message, NULL, NULL);
  else if(!found) dt_app_toast("Aucun bouton repéré");
  _reload();
}

static void _search_clicked(gpointer data)
{
  if(_s.searching || !_search) return;
  _s.searching = TRUE;
  if(!_search(_spots_found)) _s.searching = FALSE;
  _show_panel();
}

static void _correct_clicked(gpointer data)
{
  const int count = _checked();
  if(!count) return;
  dt_app_correction_t *list = g_new0(dt_app_correction_t, count);
  float *places = g_new(float, 2 * count);
  int made = 0;
  for(guint i = 0; i < _s.marks->len; i++)
  {
    const _mark_t *m = &g_array_index(_s.marks, _mark_t, i);
    if(!m->checked) continue;
    places[2 * made] = m->u;
    places[2 * made + 1] = m->v;
    list[made] = (dt_app_correction_t){ .tool = DT_APP_HEAL, .count = 1,
                                        .points = places + 2 * made, .radius = m->radius,
                                        .soft = 0.5f, .opacity = 1.0f, .auto_source = TRUE };
    made++;
  }
  const int added = dt_app_corrections_add(list, made, NULL);
  g_free(list);
  g_free(places);
  if(!added)
  {
    dt_app_error("Les boutons n’ont pas pu être corrigés", NULL, NULL, NULL);
    return;
  }
  gchar *text = added > 1 ? g_strdup_printf("%d boutons corrigés", added)
                          : g_strdup("1 bouton corrigé");
  dt_app_toast(text);
  g_free(text);
  // the others were not wanted
  g_array_set_size(_s.marks, 0);
  _s.mode = _NO_MODE;
  _reload();
}

static void _cancel_clicked(gpointer data)
{
  g_array_set_size(_s.marks, 0);
  _reload();
}

static void _keep_clicked(gpointer data)
{
  const int i = _mark_at(_s.menu_at[0], _s.menu_at[1]);
  if(i >= 0) g_array_remove_index(_s.marks, i);
  dt_app_keep(_s.menu_at[0], _s.menu_at[1], _s.menu_at[2]);
  _reload();
}

static void _keep_no_more_clicked(gpointer data)
{
  dt_app_keep_no_more(_s.menu_at[0], _s.menu_at[1]);
  _reload();
}

static void _take_off_clicked(gpointer data)
{
  const int i = _mark_at(_s.menu_at[0], _s.menu_at[1]);
  if(i >= 0) g_array_remove_index(_s.marks, i);
  _reload();
}

// FALSE: nothing to say about that place
static gboolean _menu_for(const dt_app_pointer_t *p)
{
  const int i = _mark_at(p->u, p->v);
  const float radius = dt_app_brush_radius(_s.brush[0]);
  const gboolean kept = dt_app_is_kept(_s.kept_marks, p->u, p->v, 0.0f);
  if(i < 0 && !kept && _s.mode != _PICK) return FALSE;
  const _mark_t here = { p->u, p->v, radius, FALSE };
  const _mark_t *m = i >= 0 ? &g_array_index(_s.marks, _mark_t, i) : &here;
  _s.menu_at[0] = m->u;
  _s.menu_at[1] = m->v;
  _s.menu_at[2] = m->radius;
  _s.menu = TRUE;
  return TRUE;
}

// once the button is up: its release would close the menu
static void _open_menu(const dt_app_pointer_t *p)
{
  _s.menu = FALSE;
  const gboolean marked = _mark_at(_s.menu_at[0], _s.menu_at[1]) >= 0;
  dt_app_menu_t *menu = dt_app_menu_new(NULL);
  if(dt_app_is_kept(_s.kept_marks, _s.menu_at[0], _s.menu_at[1], 0.0f))
    dt_app_menu_add(menu, "Ne plus garder", NULL, _keep_no_more_clicked, NULL);
  else
    dt_app_menu_add(menu, "Toujours garder", NULL, _keep_clicked, NULL);
  if(marked) dt_app_menu_add(menu, "Enlever ce repère", NULL, _take_off_clicked, NULL);
  dt_app_menu_popup(menu, dt_ui_center(darktable.gui->ui), p->x, p->y);
}

/* ---- on the photo ---- */

static gboolean _pressed(const dt_app_pointer_t *p)
{
  _finish();
  if(!p->on_photo) return FALSE;
  if(p->button == GDK_BUTTON_SECONDARY) return _menu_for(p);
  if(p->button != GDK_BUTTON_PRIMARY) return FALSE;
  if(_s.mode == _PAINT || _s.mode == _ERASE)
  {
    const float at[2] = { p->u, p->v };
    g_array_set_size(_s.stroke, 0);
    g_array_append_vals(_s.stroke, at, 2);
    _s.pressed = TRUE;
    dt_app_canvas_redraw();
    return TRUE;
  }
  const int i = _mark_at(p->u, p->v);
  if(i < 0 && _s.mode != _PICK) return FALSE;
  if(i >= 0)
  {
    _mark_t *m = &g_array_index(_s.marks, _mark_t, i);
    m->checked = !m->checked;
  }
  else if(dt_app_is_kept(_s.kept_marks, p->u, p->v, 0.0f))
    dt_app_toast("À toujours garder : clic droit pour changer");
  else
  {
    const _mark_t m = { p->u, p->v, dt_app_brush_radius(_s.brush[0]), TRUE };
    g_array_append_val(_s.marks, m);
  }
  _show_panel();
  _follow_canvas();
  return TRUE;
}

static gboolean _moved(const dt_app_pointer_t *p)
{
  if(_s.pressed)
  {
    const float at[2] = { p->u, p->v };
    g_array_append_vals(_s.stroke, at, 2);
  }
  if(_s.mode != _NO_MODE) dt_app_canvas_redraw();
  // else the tool below would show its own brush
  return _s.mode != _NO_MODE;
}

static void _released(const dt_app_pointer_t *p)
{
  if(_s.menu) _open_menu(p);
  if(!_s.pressed) return;
  _s.pressed = FALSE;
  if(_s.imgid == dt_app_photo()) _painted();
}

static void _step(const double by)
{
  float *size = &_s.brush[_s.mode != _PICK];
  *size = CLAMP(*size + by, 1.0f, DT_APP_BRUSH_MAX);
  _show_panel();
  dt_app_canvas_redraw();
}

static gboolean _scrolled(const dt_app_pointer_t *p)
{
  if(!p->alt || _s.mode == _NO_MODE) return FALSE;
  _step(2.0 * p->scroll);
  return TRUE;
}

static void _set_mode(const _mode_t mode);

static gboolean _key(const guint keyval,
                     const dt_app_key_state_t state,
                     const dt_app_pointer_t *p)
{
  if(_s.mode == _NO_MODE || p->command) return FALSE;
  const gboolean escape = keyval == GDK_KEY_Escape;
  if(!escape && keyval != GDK_KEY_bracketleft && keyval != GDK_KEY_bracketright) return FALSE;
  if(state == DT_APP_KEY_RELEASED) return TRUE;
  if(!escape)
    _step(keyval == GDK_KEY_bracketleft ? -2.0 : 2.0);
  else if(_s.pressed)
  {
    _s.pressed = FALSE;
    g_array_set_size(_s.stroke, 0);
    dt_app_canvas_redraw();
  }
  else
    _set_mode(_NO_MODE);
  return TRUE;
}

static void _crossed(void)
{
  dt_app_canvas_redraw();
}

static const char *_cursor(const dt_app_pointer_t *p)
{
  if(!p->on_photo) return NULL;
  if(_mark_at(p->u, p->v) >= 0) return "pointer";
  return _s.mode == _NO_MODE ? NULL
         : dt_app_length_to_view(p->u, p->v, dt_app_brush_radius(_s.brush[_s.mode != _PICK])) > 3.0f
         ? "none" : "crosshair";
}

static gboolean _ring(cairo_t *cr,
                      const float u,
                      const float v,
                      const float radius)
{
  float at[2] = { u, v };
  if(!dt_app_photo_to_view(at, 1)) return FALSE;
  cairo_new_path(cr);
  cairo_arc(cr, at[0], at[1], MAX(5.0f, dt_app_length_to_view(u, v, radius)), 0.0, 2.0 * G_PI);
  return TRUE;
}

static void _draw(cairo_t *cr,
                  const int width,
                  const int height,
                  const dt_app_pointer_t *p)
{
  dt_iop_module_t *module = _s.shown ? dt_app_skin_module() : NULL;
  if(module) dt_app_zone_look_draw(cr, width, height, module, dt_app_zone_color());
  const double dashes[] = { 4.0, 4.0 };
  for(guint i = 0; i < _s.marks->len; i++)
  {
    const _mark_t *m = &g_array_index(_s.marks, _mark_t, i);
    if(!_ring(cr, m->u, m->v, 1.3f * m->radius)) continue;
    cairo_save(cr);
    if(!m->checked) cairo_set_dash(cr, dashes, 2, 0.0);
    dt_app_white_on_black(cr, m->checked ? 2.0 : 1.2);
    cairo_restore(cr);
  }
  for(guint i = 0; i < _s.kept_marks->len && _s.mode != _PAINT && _s.mode != _ERASE; i++)
  {
    const dt_app_kept_t *k = &g_array_index(_s.kept_marks, dt_app_kept_t, i);
    if(!_ring(cr, k->u, k->v, 1.3f * k->radius)) continue;
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.45);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);
  }
  const float brush = dt_app_brush_radius(_s.brush[_s.mode != _PICK]);
  if(_s.pressed)
    dt_app_stroke_draw(cr, (const float *)_s.stroke->data, _s.stroke->len / 2, brush, 0.5f,
                       _s.mode == _ERASE, dt_app_zone_color());
  if(p && p->on_photo && _s.mode != _NO_MODE)
    dt_app_stroke_draw_brush(cr, p, brush, _s.mode == _PICK ? 0.0f : 0.5f, _s.mode == _ERASE);
}

static const dt_app_canvas_t _canvas =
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

/* ---- the section ---- */

static void _set_mode(const _mode_t mode)
{
  _finish();
  _s.mode = _s.mode == mode ? _NO_MODE : mode;
  _s.pressed = FALSE;
  g_array_set_size(_s.stroke, 0);
  if(_s.mode == _PICK) dt_app_toast("Clique les boutons à corriger");
  if(_s.mode == _PAINT || _s.mode == _ERASE)
  {
    _show_zone(TRUE);
    dt_app_toast(_s.mode == _PAINT ? "Peins la peau oubliée" : "Peins ce qui n’est pas de la peau");
  }
  _show_panel();
  _follow_canvas();
}

static void _mode_clicked(gpointer data)
{
  _set_mode(GPOINTER_TO_INT(data));
}

static void _size_slid(GtkWidget *slider,
                       gpointer data)
{
  _s.brush[_s.mode != _PICK] = dt_app_slider_get(slider);
  dt_app_canvas_redraw();
}

static void _mapped(GtkWidget *widget,
                    gpointer data)
{
  _reload();
}

static void _unmapped(GtkWidget *widget,
                      gpointer data)
{
  _finish();
  // it would change a photo that nobody looks at that way any more
  if(_stop_looking())
    dt_app_toast(dt_app_tool_is_open("retouche")
                 ? "Recherche de la peau arrêtée : la photo n’est plus affichée"
                 : "Recherche de la peau arrêtée : l’outil Retouche est fermé");
  _s.mode = _NO_MODE;
  _s.shown = _s.pressed = FALSE;
  dt_app_canvas_pop(&_canvas);
  dt_app_zone_look_forget();
  dt_app_find_forget();
}

static GtkWidget *_named(GtkWidget *widget,
                         const char *name)
{
  gchar *text = g_strdup_printf("app-peau-%s", name);
  gtk_widget_set_name(widget, text);
  g_free(text);
  return widget;
}

static GtkWidget *_text(const char *text,
                        const char *name)
{
  return _named(dt_app_text_new(text, DT_APP_TEXT_MUTED), name);
}

static GtkWidget *_build(void)
{
  _s.section = _named(dt_app_section_new("retouche/peau", "Peau", TRUE), "section");
  _s.look = _named(dt_app_button_new("Chercher les boutons", _search_clicked, NULL), "chercher");
  _s.pick = _named(dt_app_button_new("Choisir les boutons", _mode_clicked, GINT_TO_POINTER(_PICK)),
                   "choisir");
  GtkWidget *note = _text("Les grains de beauté possibles ne sont pas cochés d’office. Clic droit sur "
                          "une marque : « Toujours garder ».", "note");
  _s.correct = _named(dt_app_button_new("Corriger", _correct_clicked, NULL), "corriger");
  GtkWidget *cancel = _named(dt_app_button_new("Annuler", _cancel_clicked, NULL), "annuler");
  _s.found = dt_app_row_new(_s.correct, cancel, NULL);
  _s.kept = _text("", "gardes");

  static const struct { const char *name, *label; double min; } sliders[DT_APP_SKIN_SETTINGS] =
  {
    [DT_APP_SKIN_SMOOTH] = { "lisser", "Lisser", 0.0 },
    [DT_APP_SKIN_SIZE] = { "taches", "Taille des taches adoucies", 5.0 },
    [DT_APP_SKIN_TEXTURE] = { "texture", "Garder la texture", 0.0 },
  };
  static const double start[DT_APP_SKIN_SETTINGS] = DT_APP_SKIN_START;
  for(int i = 0; i < DT_APP_SKIN_SETTINGS; i++)
  {
    _s.sliders[i] = _named(dt_app_slider_new(sliders[i].label, sliders[i].min, 100.0, 1.0, start[i],
                                             0, FALSE, NULL), sliders[i].name);
    g_signal_connect_data(_s.sliders[i], "value-changed", G_CALLBACK(_slid), GINT_TO_POINTER(i),
                          NULL, 0);
    g_signal_connect(G_OBJECT(_s.sliders[i]), "value-committed", G_CALLBACK(_slid_end), NULL);
  }
  _s.elsewhere = _text("Réglé dans darktable", "ailleurs");
  _s.none = _text("Pas de peau repérée sur cette photo. Tu peux la peindre avec « Ajouter ».", "aucune");
  _s.lost = dt_gui_vbox(_text("Le fichier de cette zone n’est plus à côté de la photo : le lissage n’a pas "
                              "d’effet.", "perdue"),
                        _named(dt_app_button_new("Refaire", _again_clicked, NULL), "refaire"));
  gtk_box_set_spacing(GTK_BOX(_s.lost), 7);
  _s.show = _named(dt_app_check_new("Afficher la zone de peau", FALSE, _show_toggled, NULL), "zone");
  _s.paint = _named(dt_app_button_new("Ajouter", _mode_clicked, GINT_TO_POINTER(_PAINT)), "ajouter");
  _s.erase = _named(dt_app_button_new("Enlever", _mode_clicked, GINT_TO_POINTER(_ERASE)), "enlever");
  _s.redo = _named(dt_app_button_new("Effacer", _redo_clicked, NULL), "effacer");
  gtk_widget_set_tooltip_text(_s.paint, "Ajouter à la zone, au pinceau");
  gtk_widget_set_tooltip_text(_s.erase, "Enlever de la zone, au pinceau");
  gtk_widget_set_tooltip_text(_s.redo, "Effacer la zone et son lissage");
  _s.size = _named(dt_app_slider_new("Taille du pinceau", 1.0, DT_APP_BRUSH_MAX, 1.0, _s.brush[0], 0,
                                     FALSE, NULL), "taille");
  g_signal_connect(G_OBJECT(_s.size), "value-changed", G_CALLBACK(_size_slid), NULL);

  GtkWidget *body = dt_app_section_body(_s.section);
  dt_gui_add_class(body, "app-peau");
  dt_gui_box_add(body, _s.look, _s.pick, note, _s.found, _s.kept, _s.sliders[0], _s.sliders[1],
                 _s.sliders[2], _s.elsewhere, _s.none, _s.lost, _s.show,
                 dt_app_row_new(_s.paint, _s.erase, _s.redo, NULL), _s.size);
  gtk_widget_show_all(_s.section);
  // shown by _show_panel() only
  GtkWidget *alone[] = { _s.look, _s.found, _s.kept, _s.elsewhere, _s.none, _s.lost, _s.redo, _s.size };
  for(int i = 0; i < G_N_ELEMENTS(alone); i++) gtk_widget_set_no_show_all(alone[i], TRUE);
  g_signal_connect(G_OBJECT(_s.section), "map", G_CALLBACK(_mapped), NULL);
  g_signal_connect(G_OBJECT(_s.section), "unmap", G_CALLBACK(_unmapped), NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_IMAGE_CHANGED, _changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_HISTORY_CHANGE, _changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_MODULE_REMOVE, _changed, NULL);
  _show_panel();
  return _s.section;
}

void dt_app_peau_set_search(dt_app_spots_search_t search)
{
  _search = search;
  _show_panel();
}

/* ---- for the tests ----

     peau                    what there is
     peau search <u> <v> <radius> <sure> ...   a search that finds that
     peau search             none */

static GArray *_stub;

static gboolean _stub_answers(gpointer done)
{
  ((dt_app_spots_found_t)done)((const dt_app_spot_t *)_stub->data, _stub->len, NULL);
  return G_SOURCE_REMOVE;
}

static gboolean _stub_search(dt_app_spots_found_t done)
{
  g_timeout_add(200, _stub_answers, done);
  return TRUE;
}

static void _probe(const char *argument,
                   GString *answer)
{
  gchar **words = g_strsplit(argument ? argument : "", " ", -1);
  const int count = g_strv_length(words);
  if(count && !strcmp(words[0], "search"))
  {
    if(!_stub) _stub = g_array_new(FALSE, FALSE, sizeof(dt_app_spot_t));
    g_array_set_size(_stub, 0);
    for(int i = 1; i + 3 < count; i += 4)
    {
      const dt_app_spot_t spot = { g_ascii_strtod(words[i], NULL), g_ascii_strtod(words[i + 1], NULL),
                                   g_ascii_strtod(words[i + 2], NULL), atoi(words[i + 3]) };
      g_array_append_val(_stub, spot);
    }
    dt_app_peau_set_search(count > 1 ? _stub_search : NULL);
  }
  g_strfreev(words);
  dt_app_skin_t *skin = dt_app_skin_get();
  GArray *kept = dt_app_kept_list();
  g_string_append_printf(answer, "{\"skin\":%s,\"ours\":%s,\"values\":[", skin ? "true" : "false",
                         skin && skin->zone && !skin->elsewhere ? "true" : "false");
  for(int i = 0; i < DT_APP_SKIN_SETTINGS; i++)
  {
    if(i) g_string_append_c(answer, ',');
    dt_app_probe_number(answer, skin ? skin->v[i] : -1.0);
  }
  g_string_append_printf(answer, "],\"areas\":%d,\"none\":%s,\"shown\":%s,\"mode\":%d,"
                         "\"finding\":%s,\"checked\":%d,\"marks\":%d,\"kept\":%d,\"share\":",
                         skin && skin->zone ? (int)skin->zone->areas->len : 0,
                         _s.no_skin ? "true" : "false", _s.shown ? "true" : "false", _s.mode,
                         dt_app_finding() ? "true" : "false", _checked(), (int)_s.marks->len,
                         (int)kept->len);
  dt_app_probe_number(answer, skin ? dt_app_zone_look_share(dt_app_skin_module()) : -1.0);
  g_string_append_c(answer, '}');
  g_array_free(kept, TRUE);
  dt_app_skin_free(skin);
}

void dt_app_peau_register(void)
{
  _s.marks = g_array_new(FALSE, FALSE, sizeof(_mark_t));
  _s.kept_marks = g_array_new(FALSE, FALSE, sizeof(dt_app_kept_t));
  _s.stroke = g_array_new(FALSE, FALSE, sizeof(float));
  dt_app_retouche_add_section(_build);
  dt_app_probe_connect("peau", _probe);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
