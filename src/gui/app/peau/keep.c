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

#include "gui/app/peau/keep.h"

#include "develop/develop.h"
#include "develop/masks.h"
#include "gui/app/app_shell.h"
#include "gui/app/masques/masques_modules.h"

#include <math.h>
#include <string.h>

#define NAME "à garder" // darktable shows it in its list of shapes

static dt_develop_t *_dev(void)
{
  dt_develop_t *dev = darktable.develop;
  return dt_app_view() == DT_APP_PHOTO && dev && !dev->gui_leaving && dev->iop
         && dt_is_valid_imgid(dev->image_storage.id) ? dev : NULL;
}

static const dt_masks_point_circle_t *_circle(const dt_masks_form_t *form)
{
  return (form->type & DT_MASKS_CIRCLE) && form->points && g_str_has_prefix(form->name, NAME)
    ? form->points->data : NULL;
}

GArray *dt_app_kept_list(void)
{
  GArray *kept = g_array_new(FALSE, FALSE, sizeof(dt_app_kept_t));
  dt_develop_t *dev = _dev();
  if(!dev) return kept;
  dt_pthread_mutex_lock(&dev->history_mutex);
  for(const GList *l = dev->forms; l; l = g_list_next(l))
  {
    const dt_masks_point_circle_t *c = _circle(l->data);
    if(!c) continue;
    const dt_app_kept_t k = { c->center[0], c->center[1], c->radius };
    g_array_append_val(kept, k);
  }
  dt_pthread_mutex_unlock(&dev->history_mutex);
  return kept;
}

// how far apart, as a fraction of the smallest side
static float _distance(const float u0,
                       const float v0,
                       const float u1,
                       const float v1)
{
  float size[2] = { 1.0f, 1.0f };
  dt_app_mask_photo_size(size);
  const float side = MIN(size[0], size[1]);
  return hypotf((u0 - u1) * size[0], (v0 - v1) * size[1]) / side;
}

gboolean dt_app_is_kept(const GArray *kept,
                        const float u,
                        const float v,
                        const float radius)
{
  for(guint i = 0; i < kept->len; i++)
  {
    const dt_app_kept_t *k = &g_array_index(kept, dt_app_kept_t, i);
    // two searches never find the same center
    if(_distance(k->u, k->v, u, v) < MAX(k->radius, radius)) return TRUE;
  }
  return FALSE;
}

gboolean dt_app_keep(const float u,
                     const float v,
                     const float radius)
{
  dt_develop_t *dev = _dev();
  if(!dev) return FALSE;
  dt_masks_point_circle_t *point = calloc(1, sizeof(dt_masks_point_circle_t));
  if(!point) return FALSE;
  point->center[0] = u;
  point->center[1] = v;
  point->radius = radius;
  point->border = 0.1f * radius;
  dt_masks_form_t *form = dt_masks_create(DT_MASKS_CIRCLE);
  form->points = g_list_append(NULL, point);
  g_strlcpy(form->name, NAME, sizeof(form->name));

  dt_dev_undo_start_record(dev);
  dt_pthread_mutex_lock(&dev->history_mutex);
  dev->forms = g_list_append(dev->forms, form);
  // the pixels stay as they are
  dt_dev_add_masks_history_item_ext(dev, NULL, FALSE, TRUE);
  dt_pthread_mutex_unlock(&dev->history_mutex);
  dt_dev_undo_end_record(dev);
  return TRUE;
}

gboolean dt_app_keep_no_more(const float u,
                             const float v)
{
  dt_develop_t *dev = _dev();
  if(!dev) return FALSE;
  dt_masks_form_t *nearest = NULL;
  float best = 0.0f;
  dt_pthread_mutex_lock(&dev->history_mutex);
  for(const GList *l = dev->forms; l; l = g_list_next(l))
  {
    const dt_masks_point_circle_t *c = _circle(l->data);
    const float d = c ? _distance(c->center[0], c->center[1], u, v) : 0.0f;
    if(!c || d > c->radius || (nearest && d >= best)) continue;
    nearest = l->data;
    best = d;
  }
  dt_pthread_mutex_unlock(&dev->history_mutex);
  if(!nearest) return FALSE;
  dt_dev_undo_start_record(dev);
  dt_pthread_mutex_lock(&dev->history_mutex);
  dev->forms = g_list_remove(dev->forms, nearest);
  // darktable may still look at it: freed with the photo
  dev->allforms = g_list_append(dev->allforms, nearest);
  dt_dev_add_masks_history_item_ext(dev, NULL, FALSE, TRUE);
  dt_pthread_mutex_unlock(&dev->history_mutex);
  dt_dev_undo_end_record(dev);
  return TRUE;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
