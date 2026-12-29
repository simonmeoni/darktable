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

#include "gui/app/app_widgets.h"
#include "common/darktable.h"
#include "common/utility.h"
#include "control/conf.h"
#include "gui/gtk.h"

#include <librsvg/rsvg.h>
#include <math.h>

#define ICON_SIZE 19

typedef struct _action_t
{
  dt_app_action_t action;
  gpointer data;
} _action_t;

static void _free_with_object(gpointer data,
                              GClosure *closure)
{
  g_free(data);
}

/* ---- colors and icons ---- */

void dt_app_set_source_color(cairo_t *cr,
                             GtkWidget *widget,
                             const char *name,
                             const double alpha)
{
  GdkRGBA c;
  // magenta: a color missing from the theme must be seen at once
  if(!gtk_style_context_lookup_color(gtk_widget_get_style_context(widget), name, &c))
    c = (GdkRGBA){ 1.0, 0.0, 1.0, 1.0 };
  cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha * alpha);
}

static cairo_surface_t *_icon_mask(const char *path,
                                   const int pixels,
                                   const double scale)
{
  static GHashTable *masks = NULL;
  if(!masks) masks = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

  gchar *key = g_strdup_printf("%d %s", pixels, path);
  cairo_surface_t *mask = g_hash_table_lookup(masks, key);
  if(mask)
  {
    g_free(key);
    return mask;
  }

  mask = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pixels, pixels);
  gchar *svg = g_strdup_printf("<svg xmlns='http://www.w3.org/2000/svg' width='%d' height='%d'"
                               " viewBox='0 0 24 24'><path d='%s' fill='none' stroke='#fff'"
                               " stroke-width='1.6' stroke-linecap='round'"
                               " stroke-linejoin='round'/></svg>", pixels, pixels, path);
  RsvgHandle *handle = rsvg_handle_new_from_data((const guint8 *)svg, strlen(svg), NULL);
  if(handle)
  {
    cairo_t *cr = cairo_create(mask);
    dt_render_svg(handle, cr, pixels, pixels, 0, 0);
    cairo_destroy(cr);
    g_object_unref(handle);
  }
  g_free(svg);
  cairo_surface_flush(mask);
  cairo_surface_set_device_scale(mask, scale, scale);
  g_hash_table_insert(masks, key, mask);
  return mask;
}

void dt_app_icon_paint(cairo_t *cr,
                       const char *path,
                       const double x,
                       const double y,
                       const double size)
{
  double sx = 1.0, sy = 1.0;
  cairo_surface_get_device_scale(cairo_get_target(cr), &sx, &sy);
  // drawn at the size of the screen's own pixels, for thin lines to stay sharp
  const int pixels = MAX(1, (int)round(size * sx));
  cairo_mask_surface(cr, _icon_mask(path, pixels, sx), x, y);
}

static gboolean _icon_draw(GtkWidget *widget,
                           cairo_t *cr,
                           gpointer data)
{
  const char *path = g_object_get_data(G_OBJECT(widget), "app-path");
  GtkStyleContext *context = gtk_widget_get_style_context(widget);
  GdkRGBA c;
  gtk_style_context_get_color(context, gtk_widget_get_state_flags(widget), &c);
  gdk_cairo_set_source_rgba(cr, &c);
  const int w = gtk_widget_get_allocated_width(widget);
  const int h = gtk_widget_get_allocated_height(widget);
  int size = 0;
  gtk_widget_get_size_request(widget, &size, NULL);
  dt_app_icon_paint(cr, path, (w - size) / 2, (h - size) / 2, size);
  return FALSE;
}

GtkWidget *dt_app_icon_new(const char *path,
                           const int size)
{
  GtkWidget *icon = gtk_drawing_area_new();
  gtk_widget_set_size_request(icon, size, size);
  gtk_widget_set_halign(icon, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(icon, GTK_ALIGN_CENTER);
  dt_gui_add_class(icon, "app-icon");
  g_object_set_data_full(G_OBJECT(icon), "app-path", g_strdup(path), g_free);
  g_signal_connect(icon, "draw", G_CALLBACK(_icon_draw), NULL);
  gtk_widget_show(icon);
  return icon;
}

void dt_app_icon_set(GtkWidget *icon,
                     const char *path)
{
  g_object_set_data_full(G_OBJECT(icon), "app-path", g_strdup(path), g_free);
  gtk_widget_queue_draw(icon);
}

/* ---- text ---- */

GtkWidget *dt_app_text_new(const char *text,
                           const dt_app_text_t kind)
{
  static const char *classes[] = { "app-text", "app-muted", "app-title", "app-section-title",
                                   "app-attention" };
  GtkWidget *label = gtk_label_new(text);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0);
  gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
  // without a width a wrapping label asks for its whole text on one line
  gtk_label_set_width_chars(GTK_LABEL(label), 1);
  gtk_label_set_max_width_chars(GTK_LABEL(label), 1);
  gtk_widget_set_hexpand(label, TRUE);
  gtk_widget_set_halign(label, GTK_ALIGN_FILL);
  dt_gui_add_class(label, classes[kind]);
  gtk_widget_show(label);
  return label;
}

/* ---- buttons ---- */

static void _button_clicked(GtkWidget *button,
                            _action_t *a)
{
  if(a->action) a->action(a->data);
}

static GtkWidget *_button_new(GtkWidget *content,
                              const char *class_name,
                              dt_app_action_t action,
                              gpointer data)
{
  GtkWidget *button = gtk_button_new();
  gtk_container_add(GTK_CONTAINER(button), content);
  // a click must not take the keyboard away from the photo; Tab still does
  gtk_widget_set_focus_on_click(button, FALSE);
  gtk_widget_set_valign(button, GTK_ALIGN_CENTER);
  dt_gui_add_class(button, "app-button");
  if(class_name) dt_gui_add_class(button, class_name);
  _action_t *a = g_new0(_action_t, 1);
  a->action = action;
  a->data = data;
  g_signal_connect_data(button, "clicked", G_CALLBACK(_button_clicked), a, _free_with_object, 0);
  gtk_widget_show_all(button);
  return button;
}

GtkWidget *dt_app_button_new(const char *label,
                             dt_app_action_t action,
                             gpointer data)
{
  return _button_new(gtk_label_new(label), "app-outlined", action, data);
}

GtkWidget *dt_app_primary_button_new(const char *label,
                                     dt_app_action_t action,
                                     gpointer data)
{
  return _button_new(gtk_label_new(label), "app-primary", action, data);
}

static gboolean _dot_draw(GtkWidget *widget,
                          cairo_t *cr,
                          gpointer data)
{
  GdkRGBA c;
  gtk_style_context_get_color(gtk_widget_get_style_context(widget),
                              gtk_widget_get_state_flags(widget), &c);
  gdk_cairo_set_source_rgba(cr, &c);
  cairo_arc(cr, 2.5, 2.5, 2.5, 0.0, 2.0 * M_PI);
  cairo_fill(cr);
  return FALSE;
}

GtkWidget *dt_app_icon_button_new(const char *path,
                                  const char *tooltip,
                                  dt_app_action_t action,
                                  gpointer data)
{
  GtkWidget *over = gtk_overlay_new();
  gtk_container_add(GTK_CONTAINER(over), dt_app_icon_new(path, ICON_SIZE));
  GtkWidget *dot = gtk_drawing_area_new();
  gtk_widget_set_size_request(dot, 5, 5);
  gtk_widget_set_halign(dot, GTK_ALIGN_END);
  gtk_widget_set_valign(dot, GTK_ALIGN_START);
  gtk_widget_set_margin_top(dot, 5);
  gtk_widget_set_margin_end(dot, 5);
  gtk_widget_set_no_show_all(dot, TRUE);
  dt_gui_add_class(dot, "app-dot");
  g_signal_connect(dot, "draw", G_CALLBACK(_dot_draw), NULL);
  gtk_overlay_add_overlay(GTK_OVERLAY(over), dot);

  GtkWidget *button = _button_new(over, "app-icon-button", action, data);
  g_object_set_data(G_OBJECT(button), "app-dot", dot);
  gtk_widget_set_tooltip_text(button, tooltip);
  atk_object_set_name(gtk_widget_get_accessible(button), tooltip);
  return button;
}

void dt_app_button_set_active(GtkWidget *button,
                              const gboolean active)
{
  if(active)
    dt_gui_add_class(button, "app-active");
  else
    dt_gui_remove_class(button, "app-active");
}

gboolean dt_app_button_get_active(GtkWidget *button)
{
  return gtk_style_context_has_class(gtk_widget_get_style_context(button), "app-active");
}

void dt_app_button_set_dot(GtkWidget *button,
                           const gboolean show)
{
  GtkWidget *dot = g_object_get_data(G_OBJECT(button), "app-dot");
  if(dot) gtk_widget_set_visible(dot, show);
}

GtkWidget *dt_app_row_new(GtkWidget *first, ...)
{
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 7);
  dt_gui_add_class(row, "app-row");
  va_list ap;
  va_start(ap, first);
  for(GtkWidget *w = first; w; w = va_arg(ap, GtkWidget *)) dt_gui_box_add(row, w);
  va_end(ap);
  gtk_widget_show(row);
  return row;
}

/* ---- choices ---- */

typedef struct _choice_t
{
  int n, active;
  dt_app_choice_t chosen;
  gpointer data;
  GtkWidget *buttons[]; // n of them
} _choice_t;

typedef struct _choice_button_t
{
  _choice_t *choice;
  int index;
} _choice_button_t;

static void _choice_show(_choice_t *c)
{
  for(int i = 0; i < c->n; i++) dt_app_button_set_active(c->buttons[i], i == c->active);
}

static void _choice_clicked(gpointer data)
{
  const _choice_button_t *b = data;
  _choice_t *c = b->choice;
  if(c->active == b->index) return;
  c->active = b->index;
  _choice_show(c);
  if(c->chosen) c->chosen(c->active, c->data);
}

static _choice_t *_choice_new(GtkWidget *widget,
                              const int n,
                              const int active,
                              dt_app_choice_t chosen,
                              gpointer data)
{
  _choice_t *c = g_malloc0(sizeof(_choice_t) + n * sizeof(GtkWidget *));
  c->n = n;
  c->active = active;
  c->chosen = chosen;
  c->data = data;
  g_object_set_data_full(G_OBJECT(widget), "app-choice", c, g_free);
  return c;
}

static void _choice_add(GtkWidget *widget,
                        _choice_t *c,
                        const int i,
                        GtkWidget *content,
                        const char *class_name)
{
  _choice_button_t *b = g_new0(_choice_button_t, 1);
  b->choice = c;
  b->index = i;
  c->buttons[i] = _button_new(content, class_name, _choice_clicked, b);
  g_object_set_data_full(G_OBJECT(c->buttons[i]), "app-choice-button", b, g_free);
  gtk_widget_set_hexpand(c->buttons[i], TRUE);
}

GtkWidget *dt_app_segmented_new(const char *const *labels,
                                const int n,
                                const int active,
                                dt_app_choice_t chosen,
                                gpointer data)
{
  GtkWidget *box = dt_gui_hbox();
  gtk_box_set_homogeneous(GTK_BOX(box), TRUE);
  dt_gui_add_class(box, "app-segmented");
  _choice_t *c = _choice_new(box, n, active, chosen, data);
  for(int i = 0; i < n; i++)
  {
    _choice_add(box, c, i, gtk_label_new(labels[i]), "app-segment");
    dt_gui_box_add(box, c->buttons[i]);
  }
  _choice_show(c);
  gtk_widget_show(box);
  return box;
}

GtkWidget *dt_app_tiles_new(const dt_app_tile_t *tiles,
                            const int n,
                            const int active,
                            dt_app_choice_t chosen,
                            gpointer data)
{
  GtkWidget *grid = gtk_grid_new();
  gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
  gtk_grid_set_column_spacing(GTK_GRID(grid), 6);
  gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
  dt_gui_add_class(grid, "app-tiles");
  _choice_t *c = _choice_new(grid, n, active, chosen, data);
  for(int i = 0; i < n; i++)
  {
    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    dt_gui_box_add(content, dt_app_icon_new(tiles[i].icon, ICON_SIZE),
                   gtk_label_new(tiles[i].label));
    _choice_add(grid, c, i, content, "app-tile");
    gtk_widget_set_tooltip_text(c->buttons[i], tiles[i].tooltip);
    gtk_grid_attach(GTK_GRID(grid), c->buttons[i], i % 3, i / 3, 1, 1);
  }
  _choice_show(c);
  gtk_widget_show(grid);
  return grid;
}

void dt_app_choice_set(GtkWidget *choice,
                       const int index)
{
  _choice_t *c = g_object_get_data(G_OBJECT(choice), "app-choice");
  c->active = index;
  _choice_show(c);
}

int dt_app_choice_get(GtkWidget *choice)
{
  const _choice_t *c = g_object_get_data(G_OBJECT(choice), "app-choice");
  return c->active;
}

GtkWidget *dt_app_choice_button(GtkWidget *choice,
                                const int index)
{
  const _choice_t *c = g_object_get_data(G_OBJECT(choice), "app-choice");
  return c->buttons[index];
}

typedef struct _toggle_t
{
  dt_app_choice_t chosen;
  gpointer data;
  gboolean silent;
} _toggle_t;

static _toggle_t *_toggle_new(GtkWidget *widget,
                              dt_app_choice_t chosen,
                              gpointer data)
{
  _toggle_t *t = g_new0(_toggle_t, 1);
  t->chosen = chosen;
  t->data = data;
  g_object_set_data_full(G_OBJECT(widget), "app-toggle", t, g_free);
  return t;
}

static void _list_changed(GtkComboBox *list,
                          _toggle_t *t)
{
  if(!t->silent && t->chosen) t->chosen(gtk_combo_box_get_active(list), t->data);
}

GtkWidget *dt_app_list_new(const char *const *labels,
                           const int n,
                           const int active,
                           dt_app_choice_t chosen,
                           gpointer data)
{
  GtkWidget *list = gtk_combo_box_text_new();
  for(int i = 0; i < n; i++) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(list), labels[i]);
  gtk_combo_box_set_active(GTK_COMBO_BOX(list), active);
  gtk_widget_set_focus_on_click(list, FALSE);
  gtk_widget_set_valign(list, GTK_ALIGN_CENTER);
  dt_gui_add_class(list, "app-list");
  g_signal_connect(list, "changed", G_CALLBACK(_list_changed), _toggle_new(list, chosen, data));
  gtk_widget_show_all(list);
  return list;
}

void dt_app_list_set(GtkWidget *list,
                     const int index)
{
  _toggle_t *t = g_object_get_data(G_OBJECT(list), "app-toggle");
  t->silent = TRUE;
  gtk_combo_box_set_active(GTK_COMBO_BOX(list), index);
  t->silent = FALSE;
}

static void _check_toggled(GtkToggleButton *check,
                           _toggle_t *t)
{
  if(!t->silent && t->chosen) t->chosen(gtk_toggle_button_get_active(check), t->data);
}

GtkWidget *dt_app_check_new(const char *label,
                            const gboolean checked,
                            dt_app_choice_t toggled,
                            gpointer data)
{
  GtkWidget *check = gtk_check_button_new_with_label(label);
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(check), checked);
  gtk_widget_set_focus_on_click(check, FALSE);
  gtk_widget_set_halign(check, GTK_ALIGN_START);
  dt_gui_add_class(check, "app-check");
  g_signal_connect(check, "toggled", G_CALLBACK(_check_toggled),
                   _toggle_new(check, toggled, data));
  gtk_widget_show_all(check);
  return check;
}

void dt_app_check_set(GtkWidget *check,
                      const gboolean checked)
{
  _toggle_t *t = g_object_get_data(G_OBJECT(check), "app-toggle");
  t->silent = TRUE;
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(check), checked);
  t->silent = FALSE;
}

/* ---- section ---- */

typedef struct _section_t
{
  char *conf;
  GtkWidget *header, *chevron, *eye, *eye_icon, *body, *fold;
  gboolean open;
  _action_t eye_action;
} _section_t;

static void _section_free(gpointer data)
{
  _section_t *s = data;
  g_free(s->conf);
  g_free(s);
}

static _section_t *_section(GtkWidget *section)
{
  return g_object_get_data(G_OBJECT(section), "app-section");
}

static gboolean _chevron_draw(GtkWidget *widget,
                              cairo_t *cr,
                              _section_t *s)
{
  GdkRGBA c;
  gtk_style_context_get_color(gtk_widget_get_style_context(widget),
                              gtk_widget_get_state_flags(widget), &c);
  gdk_cairo_set_source_rgba(cr, &c);
  if(s->open)
  {
    cairo_translate(cr, 14.0, 0.0);
    cairo_rotate(cr, M_PI / 2.0);
  }
  dt_app_icon_paint(cr, DT_APP_ICON_CHEVRON, 0.0, 0.0, 14.0);
  return FALSE;
}

static void _section_clicked(gpointer data)
{
  GtkWidget *section = data;
  dt_app_section_set_open(section, !_section(section)->open);
}

static void _eye_clicked(gpointer data)
{
  const _section_t *s = data;
  if(s->eye_action.action) s->eye_action.action(s->eye_action.data);
}

GtkWidget *dt_app_section_new(const char *id,
                              const char *title,
                              const gboolean open_at_first)
{
  GtkWidget *section = dt_gui_vbox();
  dt_gui_add_class(section, "app-section");
  _section_t *s = g_new0(_section_t, 1);
  g_object_set_data_full(G_OBJECT(section), "app-section", s, _section_free);
  s->conf = g_strdup_printf("app/sections/%s", id);
  s->open = dt_conf_key_exists(s->conf) ? dt_conf_get_bool(s->conf) : open_at_first;

  s->chevron = gtk_drawing_area_new();
  gtk_widget_set_size_request(s->chevron, 14, 14);
  gtk_widget_set_valign(s->chevron, GTK_ALIGN_CENTER);
  g_signal_connect(s->chevron, "draw", G_CALLBACK(_chevron_draw), s);
  GtkWidget *name = gtk_label_new(title);
  gtk_label_set_xalign(GTK_LABEL(name), 0.0);
  dt_gui_add_class(name, "app-section-title");
  GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  dt_gui_box_add(content, s->chevron, name);
  s->header = _button_new(content, "app-section-header", _section_clicked, section);
  gtk_widget_set_hexpand(s->header, TRUE);

  s->eye = dt_app_icon_button_new(DT_APP_ICON_EYE, "Voir la photo sans cette section",
                                  _eye_clicked, s);
  dt_gui_add_class(s->eye, "app-eye");
  gtk_widget_set_no_show_all(s->eye, TRUE);
  gtk_widget_hide(s->eye);

  s->body = dt_gui_vbox();
  dt_gui_add_class(s->body, "app-section-body");
  // folded without hiding the body: gtk_widget_show_all() on the panel would
  // unfold it, and what a tool adds to a hidden one would stay hidden
  s->fold = gtk_revealer_new();
  gtk_revealer_set_transition_type(GTK_REVEALER(s->fold), GTK_REVEALER_TRANSITION_TYPE_NONE);
  gtk_container_add(GTK_CONTAINER(s->fold), s->body);
  gtk_revealer_set_reveal_child(GTK_REVEALER(s->fold), s->open);

  dt_gui_box_add(section, dt_gui_hbox(s->header, s->eye), s->fold);
  gtk_widget_show_all(section);
  return section;
}

GtkWidget *dt_app_section_body(GtkWidget *section)
{
  return _section(section)->body;
}

void dt_app_section_set_open(GtkWidget *section,
                             const gboolean open)
{
  _section_t *s = _section(section);
  s->open = open;
  dt_conf_set_bool(s->conf, open);
  gtk_revealer_set_reveal_child(GTK_REVEALER(s->fold), open);
  gtk_widget_queue_draw(s->chevron);
}

gboolean dt_app_section_get_open(GtkWidget *section)
{
  return _section(section)->open;
}

void dt_app_section_connect_eye(GtkWidget *section,
                                dt_app_action_t action,
                                gpointer data)
{
  _section_t *s = _section(section);
  s->eye_action.action = action;
  s->eye_action.data = data;
}

void dt_app_section_set_eye(GtkWidget *section,
                            const dt_app_eye_t eye)
{
  _section_t *s = _section(section);
  gtk_widget_set_visible(s->eye, eye != DT_APP_EYE_NONE);
  // pale and dead when there is nothing to hide
  gtk_widget_set_sensitive(s->eye, eye > DT_APP_EYE_IDLE);
  GtkWidget *over = gtk_bin_get_child(GTK_BIN(s->eye));
  dt_app_icon_set(gtk_bin_get_child(GTK_BIN(over)),
                  eye == DT_APP_EYE_OFF ? DT_APP_ICON_EYE_OFF : DT_APP_ICON_EYE);
}

/* ---- card ---- */

GtkWidget *dt_app_card_new(void)
{
  GtkWidget *card = dt_gui_vbox();
  dt_gui_add_class(card, "app-card");
  gtk_widget_show(card);
  return card;
}

void dt_app_card_set_hot(GtkWidget *card,
                         const gboolean hot)
{
  if(hot)
    dt_gui_add_class(card, "app-hot");
  else
    dt_gui_remove_class(card, "app-hot");
}

/* ---- context menu ---- */

struct dt_app_menu_t
{
  GtkWidget *popover, *box;
};

typedef struct _menu_row_t
{
  GtkWidget *popover;
  _action_t action;
} _menu_row_t;

static gboolean _destroy_later(gpointer popover)
{
  gtk_widget_destroy(popover);
  g_object_unref(popover);
  return G_SOURCE_REMOVE;
}

static void _menu_closed(GtkWidget *popover,
                         gpointer data)
{
  // the row that was clicked is still running its handler; what the menu hangs
  // on may be gone, and the menu with it, before the idle call
  g_idle_add(_destroy_later, g_object_ref(popover));
}

static void _menu_row_clicked(gpointer data)
{
  _menu_row_t *row = data;
  const _action_t a = row->action;
  // closed first: the action may open a sheet, or another menu
  gtk_popover_popdown(GTK_POPOVER(row->popover));
  a.action(a.data);
}

dt_app_menu_t *dt_app_menu_new(const char *title)
{
  dt_app_menu_t *menu = g_new0(dt_app_menu_t, 1);
  menu->popover = gtk_popover_new(NULL);
  dt_gui_add_class(menu->popover, "app-menu");
  gtk_widget_set_name(menu->popover, "app-menu");
  menu->box = dt_gui_vbox();
  gtk_container_add(GTK_CONTAINER(menu->popover), menu->box);
  if(title)
  {
    GtkWidget *label = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    dt_gui_add_class(label, "app-menu-title");
    dt_gui_box_add(menu->box, label);
  }
  g_object_set_data_full(G_OBJECT(menu->popover), "app-menu", menu, g_free);
  return menu;
}

void dt_app_menu_add(dt_app_menu_t *menu,
                     const char *label,
                     const char *note,
                     dt_app_action_t action,
                     gpointer data)
{
  GtkWidget *name = gtk_label_new(label);
  gtk_label_set_xalign(GTK_LABEL(name), 0.0);
  GtkWidget *right = gtk_label_new(note ? note : "");
  dt_gui_add_class(right, "app-muted");
  GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 24);
  dt_gui_box_add(content, dt_gui_expand(name), right);

  _menu_row_t *row = g_new0(_menu_row_t, 1);
  row->popover = menu->popover;
  row->action.action = action;
  row->action.data = data;
  GtkWidget *button = _button_new(content, "app-menu-row", _menu_row_clicked, row);
  g_object_set_data_full(G_OBJECT(button), "app-menu-row", row, g_free);
  gtk_widget_set_sensitive(button, action != NULL);
  dt_gui_box_add(menu->box, button);
}

void dt_app_menu_add_separator(dt_app_menu_t *menu)
{
  GtkWidget *line = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
  dt_gui_add_class(line, "app-menu-line");
  dt_gui_box_add(menu->box, line);
}

void dt_app_menu_popup(dt_app_menu_t *menu,
                       GtkWidget *widget,
                       const int x,
                       const int y)
{
  gtk_popover_set_relative_to(GTK_POPOVER(menu->popover), widget);
  if(x >= 0)
  {
    const GdkRectangle at = { x, y, 1, 1 };
    gtk_popover_set_pointing_to(GTK_POPOVER(menu->popover), &at);
  }
  gtk_popover_set_position(GTK_POPOVER(menu->popover), GTK_POS_BOTTOM);
  g_signal_connect(menu->popover, "closed", G_CALLBACK(_menu_closed), NULL);
  gtk_widget_show_all(menu->box);
  gtk_popover_popup(GTK_POPOVER(menu->popover));
}

typedef struct _menu_handler_t
{
  dt_app_menu_handler_t handler;
  gpointer data;
} _menu_handler_t;

static void _menu_pressed(GtkGestureSingle *gesture,
                          const int n_press,
                          const double x,
                          const double y,
                          _menu_handler_t *h)
{
  const GdkEvent *event = gtk_get_current_event();
  // gdk knows the two finger click and the Control click of a Mac
  const gboolean asked = event ? gdk_event_triggers_context_menu(event)
                               : dt_gui_current_button(gesture) == GDK_BUTTON_SECONDARY;
  if(event) gdk_event_free((GdkEvent *)event);
  if(!asked) return;
  dt_gui_claim(gesture);
  h->handler(dt_gui_get_widget(gesture), x, y, h->data);
}

static gboolean _menu_key(GtkWidget *widget,
                          _menu_handler_t *h)
{
  h->handler(widget, -1, -1, h->data);
  return TRUE;
}

void dt_app_connect_menu(GtkWidget *widget,
                         dt_app_menu_handler_t handler,
                         gpointer data)
{
  _menu_handler_t *h = g_new0(_menu_handler_t, 1);
  h->handler = handler;
  h->data = data;
  g_object_set_data_full(G_OBJECT(widget), "app-menu-handler", h, g_free);
  gtk_widget_add_events(widget, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
  dt_gui_connect_click_all(widget, _menu_pressed, NULL, h);
  g_signal_connect_data(widget, "popup-menu", G_CALLBACK(_menu_key), h, NULL, 0);
}

/* ---- keyboard focus ---- */

void dt_app_release_focus(void)
{
  gtk_window_set_focus(GTK_WINDOW(dt_ui_main_window(darktable.gui->ui)), NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
