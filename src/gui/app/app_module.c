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

#include "gui/app/app_module.h"
#include "gui/app/app_internal.h"
#include "develop/blend.h"
#include "develop/develop.h"
#include "develop/masks.h"
#include "gui/gtk.h"

typedef struct _slot_t
{
  char *op;
  GtkWidget *widget;     // the module's controls while they are here
  GtkWidget *home;       // where they came from
  int position;          // and their place in it
  GtkWidget *expander;
  gulong destroy_id;
} _slot_t;

dt_iop_module_t *dt_app_module(const char *op)
{
  if(!dt_app_in_darkroom()) return NULL;
  for(const GList *l = darktable.develop->iop; l; l = g_list_next(l))
  {
    dt_iop_module_t *module = l->data;
    if(dt_iop_module_is(module, op) && module->multi_priority == 0) return module;
  }
  return NULL;
}

gboolean dt_app_module_enabled(const char *op)
{
  if(!dt_app_in_darkroom()) return FALSE;
  for(const GList *l = darktable.develop->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *module = l->data;
    if(dt_iop_module_is(module, op) && module->enabled) return TRUE;
  }
  return FALSE;
}

int dt_app_module_shapes(const char *op)
{
  if(!dt_app_in_darkroom()) return 0;
  int n = 0;
  for(const GList *l = darktable.develop->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *module = l->data;
    if(!dt_iop_module_is(module, op) || !module->blend_params) continue;
    const dt_masks_form_t *group =
      dt_masks_get_from_id(darktable.develop, module->blend_params->mask_id);
    if(group && (group->type & DT_MASKS_GROUP)) n += g_list_length(group->points);
  }
  return n;
}

void dt_app_module_focus(dt_iop_module_t *module)
{
  if(dt_app_in_darkroom()) dt_iop_request_focus(module);
}

static void _slot_free(gpointer data)
{
  _slot_t *s = data;
  g_free(s->op);
  g_free(s);
}

// darktable destroys the expander of a module it lets go, and the controls
// with it: ours are elsewhere, and would be left behind without their data
static void _module_gone(GtkWidget *expander,
                         _slot_t *s)
{
  GtkWidget *widget = s->widget;
  s->widget = s->home = s->expander = NULL;
  s->destroy_id = 0;
  if(widget) gtk_widget_destroy(widget);
}

GtkWidget *dt_app_module_slot_new(const char *op)
{
  GtkWidget *slot = dt_gui_vbox();
  dt_gui_add_class(slot, "app-module");
  gchar *name = g_strdup_printf("app-module-%s", op);
  gtk_widget_set_name(slot, name);
  g_free(name);
  _slot_t *s = g_new0(_slot_t, 1);
  s->op = g_strdup(op);
  g_object_set_data_full(G_OBJECT(slot), "app-slot", s, _slot_free);
  gtk_widget_show(slot);
  return slot;
}

void dt_app_module_slot_open(GtkWidget *slot)
{
  _slot_t *s = g_object_get_data(G_OBJECT(slot), "app-slot");
  dt_iop_module_t *module = dt_app_module(s->op);
  if(!module || !module->widget || !module->expander) return;

  if(!s->widget)
  {
    s->widget = module->widget;
    s->home = gtk_widget_get_parent(s->widget);
    s->expander = module->expander;
    gtk_container_child_get(GTK_CONTAINER(s->home), s->widget, "position", &s->position, NULL);
    s->destroy_id = g_signal_connect_data(s->expander, "destroy", G_CALLBACK(_module_gone),
                                          s, NULL, 0);
    g_object_ref(s->widget);
    gtk_container_remove(GTK_CONTAINER(s->home), s->widget);
    dt_gui_box_add(slot, s->widget);
    g_object_unref(s->widget);
    gtk_widget_show(s->widget);
  }
  dt_app_module_focus(module);
}

void dt_app_module_slot_close(GtkWidget *slot)
{
  _slot_t *s = g_object_get_data(G_OBJECT(slot), "app-slot");
  const dt_iop_module_t *module = dt_app_module(s->op);
  if(module && darktable.develop->gui_module == module) dt_app_module_focus(NULL);
  if(!s->widget) return;

  GtkWidget *widget = s->widget;
  g_signal_handler_disconnect(s->expander, s->destroy_id);
  g_object_ref(widget);
  gtk_container_remove(GTK_CONTAINER(slot), widget);
  gtk_box_pack_start(GTK_BOX(s->home), widget, TRUE, TRUE, 0);
  gtk_box_reorder_child(GTK_BOX(s->home), widget, s->position);
  g_object_unref(widget);
  s->widget = s->home = s->expander = NULL;
  s->destroy_id = 0;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
