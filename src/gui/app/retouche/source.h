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

#pragma once

#include <glib.h>
#include <stdint.h>

G_BEGIN_DECLS

/* where to copy from to hide a defect. A calculation only: it knows neither
   the interface nor darktable.

   A good source is near, whole, clean, of the same light and grain, and what
   surrounds it looks like what surrounds the defect, so that a line or a
   horizon that goes through goes on. */

typedef enum dt_app_source_state_t
{
  DT_APP_SOURCE_GOOD = 0,
  DT_APP_SOURCE_OUTSIDE = 1, // not in the photo, or not known
  DT_APP_SOURCE_DIRTY = 2,   // another defect: never copied
} dt_app_source_state_t;

/** a part of the photo around the defect, 0 to 1 as the eye sees it (gamma
 *  encoded). The size of its pixels does not matter, but the defect should
 *  be a few of them wide. */
typedef struct dt_app_source_map_t
{
  int width, height;
  const float *rgb;     // 3 per pixel
  const uint8_t *state; // dt_app_source_state_t, 1 per pixel
} dt_app_source_map_t;

typedef struct dt_app_source_t
{
  float dx, dy;    // from the defect to its source, in pixels of the map
  float cost;      // the lower, the better
  gboolean doubt;  // it may be seen: "À vérifier"
} dt_app_source_t;

#define DT_APP_SOURCE_MAX 12

/** the sources for a defect: a disc (count 1) or the discs along a line, in
 *  pixels of the map. exact: the light is copied too, for a clone. Writes at
 *  most max sources, the best first, each of them clearly somewhere else than
 *  those before it: the next ones are what "Autre source" proposes. Returns
 *  how many, 0 when nothing fits in the map. */
int dt_app_source_find(const dt_app_source_map_t *map,
                       const float *points,
                       const int count,
                       const float radius,
                       const gboolean exact,
                       dt_app_source_t *sources,
                       const int max);

/** room for the points that dt_app_source_fit() adds */
#define DT_APP_SOURCE_DETOURS 24

/** the area of a click (count 1) or of a stroke, as near as possible to the one
 *  asked for, that has every defect wholly inside or wholly outside: what is on
 *  its edge is spread all over it by the heal. The one that was clicked is
 *  inside, and so are those that a stroke touches. Places and lengths in pixels
 *  of the map, that goes three times as far as the edge, and so is margin: how
 *  far from the edge the defects should be, less if they cannot. On clean
 *  ground only what the edge is on matters.
 *  Where there is no room between two defects, points are added: the area goes
 *  along a line, from one to the other. max: the room in points.
 *  done: x, y and radius of the areas that are corrected before this one. Such a
 *  point is then exactly x and y. A radius under 0: what is there must stay.
 *  FALSE when they are fine as they are, or when no other one is better. */
gboolean dt_app_source_fit(const dt_app_source_map_t *map,
                           float *points,
                           int *count,
                           const int max,
                           const float margin,
                           const float *done,
                           const int done_count,
                           float *radius,
                           float *soft);

/** the strongest pixel of a defect, smaller than radius, that is at most that
 *  near to x, y. FALSE: there is none. */
gboolean dt_app_source_spot(const dt_app_source_map_t *map,
                            const float x,
                            const float y,
                            const float radius,
                            const float near,
                            float *at);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
