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

#include "gui/app/revue/revue_proposals.h"

#include <math.h>
#include <stdlib.h>

// over its length: a film moves straight, a hair does not
#define STRAIGHT 0.985f
#define LONG 0.04f

static dt_app_shape_t _shape_of(const dt_app_proposals_t *p,
                                const dt_app_defect_t *d)
{
  if(d->count < 2) return DT_APP_SHAPE_SPOT;
  const float side = MIN(p->width, p->height);
  const float *a = d->points, *b = d->points + 2 * (d->count - 1);
  float along = 0.0f;
  for(int i = 1; i < d->count; i++)
    along += hypotf((d->points[2 * i] - d->points[2 * i - 2]) * p->width,
                    (d->points[2 * i + 1] - d->points[2 * i - 1]) * p->height);
  const float across = hypotf((b[0] - a[0]) * p->width, (b[1] - a[1]) * p->height);
  return along > LONG * side && across > STRAIGHT * along ? DT_APP_SHAPE_SCRATCH : DT_APP_SHAPE_HAIR;
}

dt_app_proposals_t *dt_app_proposals_new(dt_app_defects_t *defects,
                                         const dt_app_search_kind_t kind,
                                         const gboolean negative,
                                         const int width,
                                         const int height)
{
  dt_app_proposals_t *p = g_new0(dt_app_proposals_t, 1);
  p->kind = kind;
  p->width = MAX(1, width);
  p->height = MAX(1, height);
  p->defects = defects;
  p->count = defects->count;
  p->list = g_new0(dt_app_proposal_t, MAX(1, p->count));
  for(int i = 0; i < p->count; i++)
  {
    dt_app_proposal_t *one = p->list + i;
    one->defect = defects->list + i;
    one->shape = _shape_of(p, one->defect);
    one->light = (one->defect->contrast > 0.0f) != (negative != FALSE);
  }
  return p;
}

gboolean dt_app_proposals_turn(dt_app_proposals_t *p,
                               const gboolean turned)
{
  if(!p->turned == !turned) return FALSE;
  p->turned = turned;
  for(int i = 0; i < p->count; i++) p->list[i].light = !p->list[i].light;
  return TRUE;
}

void dt_app_proposals_free(dt_app_proposals_t *p)
{
  if(!p) return;
  dt_app_defects_free(p->defects);
  g_free(p->list);
  g_free(p);
}

static float _to_line(const float x,
                      const float y,
                      const float *a,
                      const float *b,
                      const float width,
                      const float height)
{
  const float ax = a[0] * width - x, ay = a[1] * height - y;
  const float dx = (b[0] - a[0]) * width, dy = (b[1] - a[1]) * height;
  const float size = dx * dx + dy * dy;
  const float t = size > 0.0f ? CLAMP(-(ax * dx + ay * dy) / size, 0.0f, 1.0f) : 0.0f;
  return hypotf(ax + t * dx, ay + t * dy);
}

static gboolean _covers(const dt_app_correction_t *c,
                        const float u,
                        const float v,
                        const float width,
                        const float height)
{
  const float reach = dt_app_correction_edge(c) * MIN(width, height);
  const float x = u * width, y = v * height;
  if(c->count < 2) return hypotf(c->points[0] * width - x, c->points[1] * height - y) <= reach;
  for(int i = 1; i < c->count; i++)
    if(_to_line(x, y, c->points + 2 * i - 2, c->points + 2 * i, width, height) <= reach) return TRUE;
  return FALSE;
}

gboolean dt_app_place_is_covered(const GList *corrections,
                                 const float u,
                                 const float v,
                                 const int width,
                                 const int height)
{
  for(const GList *l = corrections; l; l = g_list_next(l))
    if(_covers(l->data, u, v, width, height)) return TRUE;
  return FALSE;
}

const dt_app_correction_t *dt_app_proposal_covered(const dt_app_proposals_t *p,
                                                   const int index,
                                                   const GList *corrections)
{
  const dt_app_defect_t *d = p->list[index].defect;
  // a long one is only half covered by the correction of what crosses it
  const float ends[6] = { d->points[0], d->points[1], d->points[2 * (d->count / 2)],
                          d->points[2 * (d->count / 2) + 1], d->points[2 * d->count - 2],
                          d->points[2 * d->count - 1] };
  for(const GList *l = corrections; l; l = g_list_next(l))
  {
    const dt_app_correction_t *c = l->data;
    int in = 0;
    while(in < 3 && _covers(c, ends[2 * in], ends[2 * in + 1], p->width, p->height)) in++;
    if(in == 3) return c;
  }
  return NULL;
}

void dt_app_proposals_cover(dt_app_proposals_t *p,
                            const GList *corrections)
{
  for(int i = 0; i < p->count; i++) p->list[i].done = dt_app_proposal_covered(p, i, corrections) != NULL;
}

void dt_app_proposals_update(dt_app_proposals_t *p,
                             const dt_app_filter_t *filter,
                             const GList *corrections)
{
  if(corrections) dt_app_proposals_cover(p, corrections);
  const float threshold = dt_app_search_threshold(p->kind, filter->sensitivity);
  const float side = MIN(p->width, p->height);
  const gboolean scan = p->kind == DT_APP_SEARCH_SCAN;
  p->shown = p->refused = p->done = 0;
  for(int k = 0; k < DT_APP_SHAPES; k++) p->shapes[k] = 0;
  for(int i = 0; i < p->count; i++)
  {
    dt_app_proposal_t *one = p->list + i;
    const dt_app_defect_t *d = one->defect;
    one->shown = d->score >= threshold;
    if(one->shown && scan)
    {
      const float across = 2.0f * side * (one->shape == DT_APP_SHAPE_SPOT ? d->radius : d->cover);
      one->shown = (one->light ? filter->light : filter->dark) && across >= filter->smallest;
      if(one->shown && !one->done) p->shapes[one->shape]++;
      one->shown = one->shown && filter->shapes[one->shape];
    }
    if(!one->shown) continue;
    if(one->done)
    {
      one->shown = FALSE;
      p->done++;
      continue;
    }
    p->shown++;
    p->refused += one->refused;
  }
}

dt_app_correction_t dt_app_proposal_correction(const dt_app_proposals_t *p,
                                               const int index)
{
  const dt_app_defect_t *d = p->list[index].defect;
  // the shadow of a dust goes on where the search has it at half its depth
  const float radius = p->kind == DT_APP_SEARCH_SCAN ? d->cover + 1.0f / MIN(p->width, p->height)
                                                     : 1.55f * d->cover;
  return (dt_app_correction_t){ .tool = DT_APP_HEAL, .count = d->count, .points = d->points,
                                .radius = radius, .soft = 0.3f, .asked_radius = radius,
                                .asked_soft = 0.3f, .opacity = 1.0f, .auto_source = TRUE };
}

#define ROWS 7

typedef struct _place_t
{
  int index, row;
  float x;
} _place_t;

static int _by_place(const void *a,
                     const void *b)
{
  const _place_t *p = a, *q = b;
  if(p->row != q->row) return p->row - q->row;
  return p->x < q->x ? -1 : p->x > q->x;
}

int *dt_app_proposals_walk(const dt_app_proposals_t *p,
                           int *number)
{
  _place_t *places = g_new(_place_t, MAX(1, p->shown));
  int n = 0;
  for(int i = 0; i < p->count; i++)
    if(p->list[i].shown)
    {
      const dt_app_defect_t *d = p->list[i].defect;
      const int row = CLAMP((int)(d->y * ROWS), 0, ROWS - 1);
      places[n++] = (_place_t){ i, row, row % 2 ? -d->x : d->x };
    }
  qsort(places, n, sizeof(_place_t), _by_place);
  int *walk = g_new(int, MAX(1, n));
  for(int i = 0; i < n; i++) walk[i] = places[i].index;
  g_free(places);
  *number = n;
  return walk;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
