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
/* The probe of the masks (app_probe.h), for the tests. Masks are given by their
   place in the list, from 0.

     masques list
     masques add <kind> <number>...              a new mask
     masques then <mask> <how> <kind> <number>...  how: 0 add, 1 subtract, 2 cross
     masques invert <mask>
     masques set <mask> <setting> <value>
     masques off <mask> 0|1
     masques name <mask> <text>
     masques remove <mask>

   kind is that of dt_app_area_kind_t, the numbers those of masques_zone.h. For a
   brush: radius, soft, 1 to erase, then the points; "then" with how 3 paints in
   the last brush. */

#include "gui/app/masques/masques_probe.h"

#include "gui/app/app_probe.h"
#include "gui/app/masques/masques_modules.h"

#include <stdlib.h>
#include <string.h>

static void _numbers(GString *json,
                     const char *name,
                     const float *n,
                     const int count)
{
  g_string_append_printf(json, ",\"%s\":[", name);
  for(int i = 0; i < count; i++)
  {
    if(i) g_string_append_c(json, ',');
    dt_app_probe_number(json, n[i]);
  }
  g_string_append_c(json, ']');
}

void dt_app_masques_describe(GString *json)
{
  float size[2] = { 1.0f, 1.0f };
  dt_app_mask_photo_size(size);
  g_string_append(json, "\"masks\":[");
  GList *masks = dt_app_masks_list();
  for(const GList *l = masks; l; l = g_list_next(l))
  {
    const dt_app_mask_t *m = l->data;
    g_string_append_printf(json, "%s{\"id\":%d,\"name\":", l == masks ? "" : ",", m->id);
    dt_app_probe_string(json, m->name);
    g_string_append_printf(json, ",\"off\":%s,\"ours\":%s,\"inverted\":%s",
                           m->off ? "true" : "false", m->zone ? "true" : "false",
                           m->zone && m->zone->inverted ? "true" : "false");
    float v[DT_APP_LOCALS], elsewhere[DT_APP_LOCALS];
    for(int i = 0; i < DT_APP_LOCALS; i++)
    {
      v[i] = m->v[i];
      elsewhere[i] = m->elsewhere[i];
    }
    _numbers(json, "values", v, DT_APP_LOCALS);
    _numbers(json, "elsewhere", elsewhere, DT_APP_LOCALS);
    g_string_append(json, ",\"areas\":[");
    for(guint i = 0; m->zone && i < m->zone->areas->len; i++)
    {
      const dt_app_area_t *a = g_ptr_array_index(m->zone->areas, i);
      float n[DT_APP_AREA_NUMBERS];
      dt_app_area_get(a, size, n);
      g_string_append_printf(json, "%s{\"kind\":%d,\"factor\":%s,\"inverse\":%s,\"strokes\":%d",
                             i ? "," : "", a->kind, a->factor ? "true" : "false",
                             a->inverse ? "true" : "false", a->strokes ? a->strokes->len : 0);
      _numbers(json, "numbers", n, DT_APP_AREA_NUMBERS);
      g_string_append_c(json, '}');
    }
    g_string_append(json, "]}");
  }
  dt_app_masks_free(masks);
  g_string_append_c(json, ']');
}

static void _add(dt_app_zone_t *zone,
                 const int how,
                 const int kind,
                 char **words)
{
  float n[256] = { 0.0f };
  int count = 0;
  for(; words[count] && count < G_N_ELEMENTS(n); count++)
    n[count] = g_ascii_strtod(words[count], NULL);
  float size[2];
  if(!dt_app_mask_photo_size(size)) return;
  if(kind != DT_APP_AREA_BRUSH)
  {
    dt_app_zone_add(zone, kind, how, n, size);
    return;
  }
  dt_app_area_t *brush = how < 3 ? dt_app_zone_add_brush(zone, how)
    : g_ptr_array_index(zone->areas, zone->areas->len - 1);
  dt_app_area_add_stroke(brush, n + 3, (count - 3) / 2, n[0], n[1], n[2] > 0.0f);
}

static void _run(const char *argument,
                 GString *answer)
{
  gchar **w = g_strsplit(argument, " ", -1);
  const int count = g_strv_length(w);
  const char *what = count ? w[0] : "";
  GList *masks = dt_app_masks_list();
  dt_app_mask_t *m = count > 1 ? g_list_nth_data(masks, atoi(w[1])) : NULL;
  if(!strcmp(what, "add") && count > 1)
  {
    dt_app_zone_t *zone = dt_app_zone_new();
    _add(zone, 0, atoi(w[1]), w + 2);
    g_string_append_printf(answer, "%d", dt_app_mask_add("Essai", zone));
    dt_app_zone_free(zone);
  }
  else if(!strcmp(what, "then") && m && m->zone && count > 3)
  {
    _add(m->zone, atoi(w[2]), atoi(w[3]), w + 4);
    dt_app_mask_set_zone(m->id, m->zone);
  }
  else if(!strcmp(what, "invert") && m && m->zone)
  {
    m->zone->inverted = !m->zone->inverted;
    dt_app_mask_set_zone(m->id, m->zone);
  }
  else if(!strcmp(what, "set") && m && count > 3)
    dt_app_mask_set(m->id, CLAMP(atoi(w[2]), 0, DT_APP_LOCALS - 1), g_ascii_strtod(w[3], NULL));
  else if(!strcmp(what, "off") && m && count > 2)
    dt_app_mask_set_off(m->id, atoi(w[2]));
  else if(!strcmp(what, "name") && m && count > 2)
  {
    gchar *name = g_strjoinv(" ", w + 2);
    dt_app_mask_rename(m->id, name);
    g_free(name);
  }
  else if(!strcmp(what, "remove") && m)
    dt_app_mask_remove(m->id);
  else if(!strcmp(what, "list"))
  {
    g_string_append_c(answer, '{');
    dt_app_masques_describe(answer);
    g_string_append_c(answer, '}');
  }
  else
    g_string_append(answer, "?");
  dt_app_masks_free(masks);
  g_strfreev(w);
}

void dt_app_masques_probe_register(void)
{
  dt_app_probe_connect("masques", _run);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
