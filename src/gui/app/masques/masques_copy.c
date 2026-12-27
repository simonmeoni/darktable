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
#include "gui/app/masques/masques.h"
#include "gui/app/masques/masques_find.h"
#include "gui/app/masques/masques_model.h"
#include "gui/app/masques/masques_modules.h"

#include <string.h>

typedef struct _area_t
{
  dt_app_find_t what;
  gboolean factor, inverse; // as in dt_app_area_t
} _area_t;

typedef struct _mask_t
{
  char name[128];
  double v[DT_APP_LOCALS];
  gboolean off, inverted;
  GArray *areas; // _area_t
} _mask_t;

struct dt_app_masks_copy_t
{
  GPtrArray *masks; // _mask_t
};

// one at a time, as dt_app_find()
static struct
{
  dt_app_masks_copy_t *copy;
  dt_masks_form_t *forms[DT_APP_FINDS][2]; // what was found, and for the rest: once for all the masks
  gboolean looked[DT_APP_FINDS][2];
  dt_app_masks_remade_t done;
  gpointer data;
} _r;

static void _free_mask(gpointer data)
{
  _mask_t *m = data;
  g_array_free(m->areas, TRUE);
  g_free(m);
}

static dt_app_masks_copy_t *_copy_new(void)
{
  dt_app_masks_copy_t *copy = g_new(dt_app_masks_copy_t, 1);
  copy->masks = g_ptr_array_new_with_free_func(_free_mask);
  return copy;
}

void dt_app_masks_copy_free(dt_app_masks_copy_t *copy)
{
  if(!copy) return;
  g_ptr_array_free(copy->masks, TRUE);
  g_free(copy);
}

int dt_app_masks_copy_count(const dt_app_masks_copy_t *copy)
{
  return copy ? copy->masks->len : 0;
}

// NULL if something in it cannot be found again
static _mask_t *_read(const dt_app_mask_t *from)
{
  if(!from->zone || !from->zone->areas->len) return NULL;
  _mask_t *m = g_new0(_mask_t, 1);
  m->areas = g_array_new(FALSE, FALSE, sizeof(_area_t));
  for(guint i = 0; i < from->zone->areas->len; i++)
  {
    const dt_app_area_t *a = g_ptr_array_index(from->zone->areas, i);
    _area_t area = { .factor = a->factor, .inverse = a->inverse };
    if(!dt_app_find_kind(a->form, &area.what)
       || (area.what != DT_APP_FIND_SUBJECT && area.what != DT_APP_FIND_SKY))
    {
      _free_mask(m);
      return NULL;
    }
    g_array_append_val(m->areas, area);
  }
  g_strlcpy(m->name, from->name, sizeof(m->name));
  memcpy(m->v, from->v, sizeof(m->v));
  m->off = from->off;
  m->inverted = from->zone->inverted;
  return m;
}

dt_app_masks_copy_t *dt_app_masks_copy(int *left_out)
{
  dt_app_masks_copy_t *copy = _copy_new();
  GList *masks = dt_app_masks_list();
  int others = 0;
  for(const GList *l = masks; l; l = g_list_next(l))
  {
    _mask_t *m = _read(l->data);
    if(m) g_ptr_array_add(copy->masks, m);
    else others++;
  }
  dt_app_masks_free(masks);
  if(left_out) *left_out = others;
  if(copy->masks->len) return copy;
  dt_app_masks_copy_free(copy);
  return NULL;
}

/* ---- on the other photo ---- */

static void _forget(void)
{
  dt_app_masks_copy_free(_r.copy);
  for(int i = 0; i < 2 * DT_APP_FINDS; i++)
    if(_r.forms[i / 2][i % 2]) dt_masks_free_form(_r.forms[i / 2][i % 2]);
  memset(&_r, 0, sizeof(_r));
}

static gboolean _make(const _mask_t *m)
{
  for(guint i = 0; i < m->areas->len; i++)
  {
    const _area_t *a = &g_array_index(m->areas, _area_t, i);
    if(!_r.forms[a->what][a->inverse]) return FALSE;
  }
  dt_app_zone_t *zone = dt_app_zone_new();
  for(guint i = 0; i < m->areas->len; i++)
  {
    const _area_t *a = &g_array_index(m->areas, _area_t, i);
    dt_app_area_t *made = dt_app_zone_add_form(zone, DT_APP_COMBINE_ADD,
                                               dt_masks_dup_masks_form(_r.forms[a->what][a->inverse]));
    made->factor = a->factor;
    made->inverse = a->inverse;
  }
  zone->inverted = m->inverted;

  GList *there = dt_app_masks_list(), *names = NULL;
  for(const GList *l = there; l; l = g_list_next(l))
    names = g_list_prepend(names, ((dt_app_mask_t *)l->data)->name);
  gboolean taken = FALSE;
  for(const GList *l = names; l && !taken; l = g_list_next(l)) taken = !strcmp(l->data, m->name);
  gchar *name = taken ? dt_app_mask_new_name(m->name, names) : g_strdup(m->name);
  const dt_mask_id_t id = dt_app_mask_add(name, zone);
  g_free(name);
  g_list_free(names);
  dt_app_masks_free(there);
  dt_app_zone_free(zone);
  if(!dt_is_valid_maskid(id)) return FALSE;
  for(int i = 0; i < DT_APP_LOCALS; i++)
    if(m->v[i] != 0.0) dt_app_mask_set(id, i, m->v[i]);
  if(m->off) dt_app_mask_set_off(id, TRUE);
  return TRUE;
}

static gboolean _next(void);

static void _found(const dt_app_find_request_t *request,
                   const dt_app_find_end_t end,
                   dt_masks_form_t *form)
{
  _r.forms[request->what][request->rest] = form;
  if(end == DT_APP_FIND_FAILED || end == DT_APP_FIND_DROPPED || !_next()) _forget();
}

// looks for what is still to be found, then makes them all
static gboolean _next(void)
{
  for(guint i = 0; i < _r.copy->masks->len; i++)
  {
    const _mask_t *m = g_ptr_array_index(_r.copy->masks, i);
    for(guint k = 0; k < m->areas->len; k++)
    {
      const _area_t *a = &g_array_index(m->areas, _area_t, k);
      const dt_app_find_request_t request = { .what = a->what, .rest = a->inverse };
      if(_r.looked[a->what][a->inverse]) continue;
      _r.looked[a->what][a->inverse] = TRUE;
      if(request.what == DT_APP_FIND_SUBJECT && dt_app_model_state() != DT_APP_MODEL_READY) continue;
      return dt_app_find(&request, _found);
    }
  }
  int made = 0;
  const int count = _r.copy->masks->len;
  dt_app_masks_begin();
  for(int i = 0; i < count; i++) made += _make(g_ptr_array_index(_r.copy->masks, i));
  dt_app_masks_end();
  const dt_app_masks_remade_t done = _r.done;
  gpointer data = _r.data;
  _forget();
  if(done) done(made, count - made, data);
  return TRUE;
}

gboolean dt_app_masks_remake(const dt_app_masks_copy_t *copy,
                             dt_app_masks_remade_t done,
                             gpointer data)
{
  if(!dt_app_masks_copy_count(copy) || _r.copy || dt_app_view() != DT_APP_PHOTO) return FALSE;
  _r.copy = _copy_new();
  for(guint i = 0; i < copy->masks->len; i++)
  {
    const _mask_t *from = g_ptr_array_index(copy->masks, i);
    _mask_t *m = g_new(_mask_t, 1);
    *m = *from;
    m->areas = g_array_new(FALSE, FALSE, sizeof(_area_t));
    g_array_append_vals(m->areas, from->areas->data, from->areas->len);
    g_ptr_array_add(_r.copy->masks, m);
  }
  _r.done = done;
  _r.data = data;
  if(_next()) return TRUE;
  _forget();
  return FALSE;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
