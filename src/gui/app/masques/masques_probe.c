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
     masques model <state> [fail]    a model that is not one: 0 none, 1 to be
                                     downloaded, 2 there; -1 gives the real one

     masques slow <ms>               each search takes that much more

     masques locks <n>               draws the zone of the skin n times while a
                                     pipe seems to read the history: how many
                                     were drawn

     masques copy                    those that can be made again: how many, and
                                     how many are left out
     masques remake                  on the photo shown
     masques remade                  how many were made and how many were absent,
                                     -1 as long as it is not done

   kind is that of dt_app_area_kind_t, the numbers those of masques_zone.h. For a
   brush: radius, soft, 1 to erase, then the points; "then" with how 3 paints in
   the last brush. */

#include "gui/app/masques/masques_probe.h"

#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/masques/masques.h"
#include "gui/app/masques/masques_find.h"
#include "gui/app/masques/masques_look.h"
#include "gui/app/masques/masques_model.h"
#include "gui/app/masques/masques_modules.h"

#include "develop/develop.h"
#include "develop/pixelpipe_hb.h"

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
      dt_app_find_t found = DT_APP_FINDS;
      dt_app_find_kind(a->form, &found);
      g_string_append_printf(json, "%s{\"found\":%d,\"kind\":%d,\"factor\":%s,\"inverse\":%s,\"strokes\":%d",
                             i ? "," : "", found, a->kind, a->factor ? "true" : "false",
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

/* ---- a model that is not one ---- */

// it takes for one thing what has the color of the point; nothing is downloaded
static struct
{
  dt_app_model_state_t state;
  gboolean fails;
  const uint8_t *rgb;
  int width, height, looks;
} _s;

static dt_app_model_state_t _stub_state(void)
{
  return _s.state;
}

static gboolean _stub_look(const guint64 key,
                           const uint8_t *rgb,
                           const int width,
                           const int height)
{
  _s.looks += _s.rgb != rgb;
  _s.rgb = rgb;
  _s.width = width;
  _s.height = height;
  return TRUE;
}

static float *_stub_ask(const dt_app_cut_point_t *points,
                        const int count,
                        gpointer data)
{
  const gboolean box = points[0].label == 2;
  const int x = box ? (points[0].x + points[1].x) / 2 : points[0].x;
  const int y = box ? (points[0].y + points[1].y) / 2 : points[0].y;
  const uint8_t *at = _s.rgb + 3 * ((size_t)y * _s.width + x);
  float *mask = g_new(float, (size_t)_s.width * _s.height);
  for(size_t k = 0; k < (size_t)_s.width * _s.height; k++)
  {
    int gap = 0;
    for(int c = 0; c < 3; c++) gap = MAX(gap, abs(_s.rgb[3 * k + c] - at[c]));
    mask[k] = CLAMP(1.5f - gap / 40.0f, 0.02f, 0.98f);
  }
  return mask;
}

static void _stub_forget(void)
{
  _s.rgb = NULL;
}

static gint64 _stub_size(void)
{
  g_usleep(300000);
  return _s.fails ? 0 : 123456789;
}

static gchar *_stub_download(void (*fraction)(const double done, gpointer data),
                             gpointer data,
                             const gboolean *stop)
{
  for(int i = 0; i < 10 && !*stop; i++)
  {
    fraction(i / 10.0, data);
    g_usleep(100000);
  }
  if(*stop || _s.fails) return g_strdup("stub: no download");
  _s.state = DT_APP_MODEL_READY;
  return NULL;
}

static struct
{
  dt_app_masks_copy_t *copy;
  int made, absent;
} _c;

static void _remade(const int made,
                    const int absent,
                    gpointer data)
{
  _c.made = made;
  _c.absent = absent;
}

/* ---- the locks ---- */

static gint _done_with_locks;

// as a pipe that reads the history does, over and over
static gpointer _lock_as_a_pipe(gpointer data)
{
  dt_develop_t *dev = darktable.develop;
  while(!g_atomic_int_get(&_done_with_locks))
  {
    dt_pthread_mutex_lock(&dev->history_mutex);
    g_usleep(200);
    dt_pthread_mutex_lock(&dev->preview_pipe->busy_mutex);
    dt_pthread_mutex_unlock(&dev->preview_pipe->busy_mutex);
    dt_pthread_mutex_unlock(&dev->history_mutex);
    g_usleep(200);
  }
  return NULL;
}

// draws the zone of the skin that many times meanwhile. How many it could
static int _draw_with_locks(const int count)
{
  dt_iop_module_t *skin = dt_app_skin_module();
  int drawn = 0;
  g_atomic_int_set(&_done_with_locks, 0);
  GThread *thread = g_thread_new("app-locks", _lock_as_a_pipe, NULL);
  for(int i = 0; skin && i < count; i++)
  {
    dt_app_zone_look_forget();
    drawn += dt_app_zone_look_share(skin) > 0.0;
  }
  g_atomic_int_set(&_done_with_locks, 1);
  g_thread_join(thread);
  return drawn;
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
  else if(!strcmp(what, "model") && count > 1)
  {
    // none, missing or ready, as dt_app_model_state_t; -1: the real one
    static const dt_app_model_t stub =
      { _stub_state, _stub_look, _stub_ask, _stub_forget, _stub_size, _stub_download };
    _s.state = MAX(0, atoi(w[1]));
    _s.fails = count > 2;
    dt_app_model_replace(atoi(w[1]) < 0 ? NULL : &stub);
    dt_app_photo_changed();
    g_string_append_printf(answer, "%d", _s.looks);
  }
  else if(!strcmp(what, "slow") && count > 1)
    dt_app_find_slow(atoi(w[1]));
  else if(!strcmp(what, "locks") && count > 1)
    g_string_append_printf(answer, "%d", _draw_with_locks(atoi(w[1])));
  else if(!strcmp(what, "copy"))
  {
    int left = 0;
    dt_app_masks_copy_free(_c.copy);
    _c.copy = dt_app_masks_copy(&left);
    g_string_append_printf(answer, "%d %d", dt_app_masks_copy_count(_c.copy), left);
  }
  else if(!strcmp(what, "remake"))
  {
    _c.made = _c.absent = -1;
    g_string_append_printf(answer, "%d", dt_app_masks_remake(_c.copy, _remade, NULL));
  }
  else if(!strcmp(what, "remade"))
    g_string_append_printf(answer, "%d %d", _c.made, _c.absent);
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
