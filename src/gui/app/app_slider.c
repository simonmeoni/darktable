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

#include "gui/app/app_slider.h"
#include "gui/app/app_format.h"
#include "gui/app/app_widgets.h"
#include "gui/gtk.h"

#include <math.h>

#define RAIL_HEIGHT 3.0
#define HANDLE_RADIUS 7.0
#define HANDLE_RING 2.0
#define MAX_COLORS 16

struct _DtAppSlider
{
  GtkBox parent_instance;

  GtkWidget *rail, *entry, *note;
  double min, max, step, value, default_value;
  int digits;
  gboolean signed_value;
  char *unit;

  GdkRGBA colors[MAX_COLORS];
  int n_colors;

  double gesture_start;
  double press_x;
  gboolean moved;   // the drag has left its start
  gboolean reset;   // this press was the second one: back to the default value
  gboolean in_gesture;
  guint select_id;
};

G_DEFINE_TYPE(DtAppSlider, dt_app_slider, GTK_TYPE_BOX)

enum { VALUE_CHANGED, VALUE_COMMITTED, N_SIGNALS };
static guint _signals[N_SIGNALS];

static void _text_of(const DtAppSlider *s,
                     char text[DT_APP_FORMAT_MAX])
{
  dt_app_format_value(text, DT_APP_FORMAT_MAX, s->value, s->digits, s->signed_value, s->unit);
}

static void _show_value(DtAppSlider *s)
{
  if(s->entry)
  {
    char text[DT_APP_FORMAT_MAX];
    _text_of(s, text);
    gtk_entry_set_text(GTK_ENTRY(s->entry), text);
  }
  gtk_widget_queue_draw(s->rail);
}

static void _change(DtAppSlider *s,
                    const double value)
{
  const double v = dt_app_snap_value(value, s->min, s->max, s->step);
  if(v == s->value) return;
  s->value = v;
  _show_value(s);
  g_signal_emit(s, _signals[VALUE_CHANGED], 0);
}

static void _gesture_begin(DtAppSlider *s)
{
  s->gesture_start = s->value;
  s->in_gesture = TRUE;
}

static void _gesture_end(DtAppSlider *s)
{
  if(!s->in_gesture) return;
  s->in_gesture = FALSE;
  if(s->value != s->gesture_start) g_signal_emit(s, _signals[VALUE_COMMITTED], 0);
}

static void _change_at_once(DtAppSlider *s,
                            const double value)
{
  _gesture_begin(s);
  _change(s, value);
  _gesture_end(s);
}

static double _x_of(const DtAppSlider *s,
                    const double value,
                    const int width)
{
  const double t = s->max > s->min ? (value - s->min) / (s->max - s->min) : 0.0;
  return HANDLE_RADIUS + CLAMP(t, 0.0, 1.0) * (width - 2.0 * HANDLE_RADIUS);
}

static void _change_to_x(DtAppSlider *s,
                         const double x)
{
  const double width = gtk_widget_get_allocated_width(s->rail) - 2.0 * HANDLE_RADIUS;
  if(width <= 0.0) return;
  const double t = CLAMP((x - HANDLE_RADIUS) / width, 0.0, 1.0);
  _change(s, s->min + t * (s->max - s->min));
}

static void _rounded_bar(cairo_t *cr,
                         const double x1,
                         const double x2,
                         const double y)
{
  const double r = RAIL_HEIGHT / 2.0;
  if(x2 - x1 < RAIL_HEIGHT) return;
  cairo_new_sub_path(cr);
  cairo_arc(cr, x1 + r, y, r, M_PI / 2.0, 3.0 * M_PI / 2.0);
  cairo_arc(cr, x2 - r, y, r, -M_PI / 2.0, M_PI / 2.0);
  cairo_close_path(cr);
}

static gboolean _rail_draw(GtkWidget *widget,
                           cairo_t *cr,
                           DtAppSlider *s)
{
  const int width = gtk_widget_get_allocated_width(widget);
  const double y = gtk_widget_get_allocated_height(widget) / 2.0;
  const double x = _x_of(s, s->value, width);
  const gboolean sensitive = gtk_widget_is_sensitive(widget);
  const double alpha = sensitive ? 1.0 : 0.35;

  _rounded_bar(cr, 0.0, width, y);
  if(s->n_colors > 1)
  {
    cairo_pattern_t *p = cairo_pattern_create_linear(0.0, 0.0, width, 0.0);
    for(int i = 0; i < s->n_colors; i++)
      cairo_pattern_add_color_stop_rgba(p, (double)i / (s->n_colors - 1), s->colors[i].red,
                                        s->colors[i].green, s->colors[i].blue, alpha);
    cairo_set_source(cr, p);
    cairo_fill(cr);
    cairo_pattern_destroy(p);
  }
  else
  {
    dt_app_set_source_color(cr, widget, "app_rail", alpha);
    cairo_fill(cr);
    const double x0 = _x_of(s, s->default_value, width);
    _rounded_bar(cr, MIN(x, x0), MAX(x, x0), y);
    dt_app_set_source_color(cr, widget, "app_rail_fill", alpha);
    cairo_fill(cr);
  }

  cairo_arc(cr, x, y, HANDLE_RADIUS - HANDLE_RING / 2.0, 0.0, 2.0 * M_PI);
  dt_app_set_source_color(cr, widget, "app_panel", 1.0);
  cairo_fill_preserve(cr);
  dt_app_set_source_color(cr, widget, "app_white", alpha);
  cairo_set_line_width(cr, HANDLE_RING);
  cairo_stroke(cr);

  if(gtk_widget_has_visible_focus(widget))
  {
    cairo_arc(cr, x, y, HANDLE_RADIUS + 1.0, 0.0, 2.0 * M_PI);
    dt_app_set_source_color(cr, widget, "app_white", 0.55);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);
  }
  return FALSE;
}

static void _drag_begin(GtkGestureDrag *gesture,
                        const double x,
                        const double y,
                        DtAppSlider *s)
{
  // the panel under the rail must not scroll with the same gesture
  dt_gui_claim(gesture);
  s->press_x = x;
  s->moved = FALSE;
  _gesture_begin(s);
  // the two gestures of the rail come in no given order
  if(s->reset) return;
  // a press on the handle itself must not move it: a double click would jump
  const int width = gtk_widget_get_allocated_width(s->rail);
  if(fabs(x - _x_of(s, s->value, width)) > HANDLE_RADIUS) _change_to_x(s, x);
}

static void _drag_update(GtkGestureDrag *gesture,
                         const double dx,
                         const double dy,
                         DtAppSlider *s)
{
  if(s->reset || (dx == 0.0 && !s->moved)) return;
  s->moved = TRUE;
  _change_to_x(s, s->press_x + dx);
}

static void _drag_end(GtkGestureDrag *gesture,
                      const double dx,
                      const double dy,
                      DtAppSlider *s)
{
  s->reset = FALSE;
  _gesture_end(s);
}

static void _pressed(GtkGestureSingle *gesture,
                     const int n_press,
                     const double x,
                     const double y,
                     DtAppSlider *s)
{
  if(n_press == 2 && dt_gui_current_button(gesture) == GDK_BUTTON_PRIMARY)
  {
    _gesture_end(s);
    s->reset = dt_gui_get_widget(gesture) == s->rail;
    _change_at_once(s, s->default_value);
  }
}

static gboolean _rail_key(GtkEventControllerKey *controller,
                          const guint keyval,
                          const guint keycode,
                          const GdkModifierType state,
                          DtAppSlider *s)
{
  const double base = s->step > 0.0 ? s->step : (s->max - s->min) / 100.0;
  const double step = base * (state & GDK_SHIFT_MASK ? 10.0 : 1.0);
  switch(keyval)
  {
    case GDK_KEY_Left:
    case GDK_KEY_Down:
      _change_at_once(s, s->value - step);
      return TRUE;
    case GDK_KEY_Right:
    case GDK_KEY_Up:
      _change_at_once(s, s->value + step);
      return TRUE;
    case GDK_KEY_Home:
      _change_at_once(s, s->default_value);
      return TRUE;
    default:
      return FALSE;
  }
}

static void _read_entry(DtAppSlider *s)
{
  double v;
  char text[DT_APP_FORMAT_MAX];
  _text_of(s, text);
  const char *typed = gtk_entry_get_text(GTK_ENTRY(s->entry));
  // the text is rounded: read again as it was, it would change the value
  if(g_strcmp0(typed, text) && dt_app_parse_value(typed, &v)) _change_at_once(s, v);
  // also puts back the sign and the unit, or the old value after a wrong text
  _show_value(s);
}

static void _find_values(GtkWidget *widget,
                         gpointer data)
{
  GPtrArray *values = data;
  if(!gtk_widget_get_mapped(widget)) return;
  if(DT_IS_APP_SLIDER(widget))
  {
    GtkWidget *entry = DT_APP_SLIDER(widget)->entry;
    if(entry && gtk_widget_is_sensitive(entry)) g_ptr_array_add(values, entry);
  }
  else if(GTK_IS_CONTAINER(widget))
    gtk_container_foreach(GTK_CONTAINER(widget), _find_values, values);
}

// a rail between two values would leave the digits to the photo, as ratings
static void _go_to_value(DtAppSlider *s,
                         const int way)
{
  GPtrArray *values = g_ptr_array_new();
  _find_values(gtk_widget_get_ancestor(s->entry, GTK_TYPE_WINDOW), values);
  guint i;
  if(g_ptr_array_find(values, s->entry, &i))
  {
    GtkWidget *next = g_ptr_array_index(values, (i + values->len + way) % values->len);
    if(next == s->entry) _read_entry(s);
    // selects the value whole
    gtk_widget_grab_focus(next);
  }
  g_ptr_array_free(values, TRUE);
}

static void _forget_select(DtAppSlider *s)
{
  if(s->select_id) g_source_remove(s->select_id);
  s->select_id = 0;
}

static gboolean _entry_key(GtkEventControllerKey *controller,
                           const guint keyval,
                           const guint keycode,
                           const GdkModifierType state,
                           DtAppSlider *s)
{
  // what is typed right after the focus must not be selected
  _forget_select(s);
  switch(keyval)
  {
    case GDK_KEY_Tab:
    case GDK_KEY_KP_Tab:
    case GDK_KEY_ISO_Left_Tab:
      if(state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) return FALSE;
      _go_to_value(s, keyval == GDK_KEY_ISO_Left_Tab || (state & GDK_SHIFT_MASK) ? -1 : 1);
      return TRUE;
    case GDK_KEY_Return:
    case GDK_KEY_KP_Enter:
      _read_entry(s);
      dt_app_release_focus();
      return TRUE;
    case GDK_KEY_Escape:
      _show_value(s);
      dt_app_release_focus();
      return TRUE;
    default:
      return FALSE;
  }
}

static gboolean _select_all(gpointer data)
{
  DtAppSlider *s = data;
  s->select_id = 0;
  if(gtk_widget_has_focus(s->entry)) gtk_editable_select_region(GTK_EDITABLE(s->entry), 0, -1);
  return G_SOURCE_REMOVE;
}

// a click in the value selects it whole, so that typing replaces it. Only once
// the click is over: GTK puts the caret under the pointer after the focus
static void _entry_enter(GtkEventController *controller,
                         DtAppSlider *s)
{
  _forget_select(s);
  s->select_id = g_idle_add(_select_all, s);
}

static void _entry_leave(GtkEventController *controller,
                         DtAppSlider *s)
{
  _forget_select(s);
  _read_entry(s);
  gtk_editable_select_region(GTK_EDITABLE(s->entry), 0, 0);
}

static void _finalize(GObject *object)
{
  _forget_select(DT_APP_SLIDER(object));
  g_free(DT_APP_SLIDER(object)->unit);
  G_OBJECT_CLASS(dt_app_slider_parent_class)->finalize(object);
}

static void dt_app_slider_class_init(DtAppSliderClass *class)
{
  G_OBJECT_CLASS(class)->finalize = _finalize;
  _signals[VALUE_CHANGED] = g_signal_new("value-changed", G_TYPE_FROM_CLASS(class),
                                         G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
  _signals[VALUE_COMMITTED] = g_signal_new("value-committed", G_TYPE_FROM_CLASS(class),
                                           G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void dt_app_slider_init(DtAppSlider *s)
{
  gtk_orientable_set_orientation(GTK_ORIENTABLE(s), GTK_ORIENTATION_VERTICAL);
  dt_gui_add_class(GTK_WIDGET(s), "app-slider");
}

GtkWidget *dt_app_slider_new(const char *label,
                             const double min,
                             const double max,
                             const double step,
                             const double default_value,
                             const int digits,
                             const gboolean signed_value,
                             const char *unit)
{
  DtAppSlider *s = g_object_new(DT_TYPE_APP_SLIDER, NULL);
  s->min = min;
  s->max = max;
  s->step = step;
  s->value = s->default_value = default_value;
  s->digits = digits;
  s->signed_value = signed_value;
  s->unit = g_strdup(unit);

  if(label)
  {
    GtkWidget *name = gtk_label_new(label);
    gtk_label_set_xalign(GTK_LABEL(name), 0.0);
    gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
    dt_gui_add_class(name, "app-slider-label");

    s->note = gtk_label_new(NULL);
    dt_gui_add_class(s->note, "app-muted");
    gtk_label_set_xalign(GTK_LABEL(s->note), 0.0);
    gtk_label_set_ellipsize(GTK_LABEL(s->note), PANGO_ELLIPSIZE_END);
    gtk_widget_set_no_show_all(s->note, TRUE);

    s->entry = gtk_entry_new();
    gtk_entry_set_alignment(GTK_ENTRY(s->entry), 1.0);
    gtk_entry_set_width_chars(GTK_ENTRY(s->entry), 0);
    gtk_widget_set_size_request(s->entry, 66, -1);
    dt_gui_add_class(s->entry, "app-slider-value");
    atk_object_set_name(gtk_widget_get_accessible(s->entry), label);
    dt_gui_connect_key(s->entry, _entry_key, s);
    dt_gui_connect_focus(s->entry, _entry_enter, _entry_leave, s);

    GtkWidget *head = dt_gui_hbox(dt_gui_expand(name), s->entry);
    // GTK3: a box has no window of its own to hear the double click
    GtkWidget *eb = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(eb), FALSE);
    gtk_container_add(GTK_CONTAINER(eb), head);
    gtk_widget_add_events(eb, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
    dt_gui_connect_click(eb, _pressed, NULL, s);
    // on its own line: next to the name there is no room for both
    dt_gui_box_add(s, eb, s->note);
  }

  s->rail = gtk_drawing_area_new();
  gtk_widget_set_size_request(s->rail, 40, 18);
  gtk_widget_set_can_focus(s->rail, TRUE);
  dt_gui_add_class(s->rail, "app-rail");
  if(label) atk_object_set_name(gtk_widget_get_accessible(s->rail), label);
  g_signal_connect(s->rail, "draw", G_CALLBACK(_rail_draw), s);
  // GTK3 gestures do not ask for the events themselves
  gtk_widget_add_events(s->rail, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK
                                 | GDK_BUTTON_MOTION_MASK);
  GtkGesture *drag = dt_gui_connect_drag(s->rail, _drag_begin, _drag_end, _drag_update, s);
  GtkGestureSingle *click = dt_gui_connect_click(s->rail, _pressed, NULL, s);
  // grouped: the drag claims the press, which would cancel the double click
  gtk_gesture_group(drag, GTK_GESTURE(click));
  dt_gui_connect_key(s->rail, _rail_key, s);
  dt_gui_box_add(s, s->rail);

  _show_value(s);
  gtk_widget_show_all(GTK_WIDGET(s));
  return GTK_WIDGET(s);
}

double dt_app_slider_get(GtkWidget *slider)
{
  return DT_APP_SLIDER(slider)->value;
}

void dt_app_slider_set(GtkWidget *slider,
                       const double value)
{
  DtAppSlider *s = DT_APP_SLIDER(slider);
  // a value set elsewhere is shown as it is, the step is for the hand only
  s->value = CLAMP(value, s->min, s->max);
  _show_value(s);
}

void dt_app_slider_set_default(GtkWidget *slider,
                               const double default_value)
{
  DT_APP_SLIDER(slider)->default_value = default_value;
  gtk_widget_queue_draw(DT_APP_SLIDER(slider)->rail);
}

void dt_app_slider_set_gradient(GtkWidget *slider,
                                const GdkRGBA *colors,
                                const int n)
{
  DtAppSlider *s = DT_APP_SLIDER(slider);
  s->n_colors = colors ? MIN(n, MAX_COLORS) : 0;
  for(int i = 0; i < s->n_colors; i++) s->colors[i] = colors[i];
  gtk_widget_queue_draw(s->rail);
}

void dt_app_slider_set_note(GtkWidget *slider,
                            const char *note)
{
  DtAppSlider *s = DT_APP_SLIDER(slider);
  if(!s->note) return;
  gtk_label_set_text(GTK_LABEL(s->note), note ? note : "");
  gtk_widget_set_visible(s->note, note != NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
