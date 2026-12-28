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

#include "gui/app/revue/revue_calc.h"

#include <stdlib.h>

void dt_app_defects_clear(GArray *found)
{
  for(guint i = 0; i < found->len; i++) g_free(g_array_index(found, dt_app_defect_t, i).points);
  g_array_free(found, TRUE);
}

static int _surest(const void *a,
                   const void *b)
{
  const dt_app_defect_t *p = a, *q = b;
  if(p->score != q->score) return p->score < q->score ? 1 : -1;
  if(p->y != q->y) return p->y > q->y ? 1 : -1;
  return (p->x > q->x) - (p->x < q->x);
}

dt_app_defects_t *dt_app_defects_new(GArray *found)
{
  dt_app_defects_t *defects = g_new0(dt_app_defects_t, 1);
  defects->count = found->len;
  defects->list = (dt_app_defect_t *)g_array_free(found, FALSE);
  if(defects->count)
    qsort(defects->list, defects->count, sizeof(dt_app_defect_t), _surest);
  return defects;
}

void dt_app_defects_free(dt_app_defects_t *defects)
{
  if(!defects) return;
  for(int i = 0; i < defects->count; i++) g_free(defects->list[i].points);
  g_free(defects->list);
  g_free(defects);
}

// a sensitivity of 0 and one of 1 are 6 apart, on the scale of the sums
static float _threshold(const double limit,
                        const float sensitivity)
{
  const double base = log(limit / (1.0 - limit));
  return 1.0 / (1.0 + exp(-(base + (0.5 - sensitivity) * 6.0)));
}

float dt_app_search_scan_threshold(const float sensitivity)
{
  return _threshold(DT_APP_SCAN_LIMIT, sensitivity);
}

float dt_app_search_sensor_threshold(const float sensitivity)
{
  return _threshold(DT_APP_SENSOR_LIMIT, sensitivity);
}

float dt_app_search_skin_threshold(const float sensitivity)
{
  return _threshold(DT_APP_SENSOR_LIMIT, sensitivity + 0.25f);
}

int dt_app_defects_above(const dt_app_defects_t *defects,
                         const float threshold)
{
  int low = 0, high = defects ? defects->count : 0;
  while(low < high)
  {
    const int middle = (low + high) / 2;
    if(defects->list[middle].score >= threshold)
      low = middle + 1;
    else
      high = middle;
  }
  return low;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
