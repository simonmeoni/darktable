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

/* finds what looks like a defect in a picture. Calculations only: they know
   neither the interface nor the photo. The port to C of
   app/essai-poussieres/detecter.py, that was tuned and measured there: any
   change here is a change of what was measured.

   Slow: call them away from the GUI thread. */

typedef struct dt_app_defect_t
{
  float x, y;       // its middle; 0, 0 is the middle of the first pixel
  float score;      // from 0 to 1: how sure it is
  float contrast;   // of a scan: levels out of 255; of a sensor: stops. Under
                    // 0 when darker than what is around
  float radius;     // of the disc of the same area
  float length;
  int box[4];       // left, top, right, bottom; the last two are outside
  /** 1: a spot. More: a hair or a scratch, count points along it. A line that
   *  forks goes along each branch and comes back. */
  int count;
  float *points;    // 2 * count, those of the middle for a spot
  /** around the points, to cover all that was found */
  float cover;
  gboolean sure;    // of the skin only: FALSE may be a scar or a beauty spot
} dt_app_defect_t;

typedef struct dt_app_defects_t
{
  int count;
  dt_app_defect_t *list; // the surest first
} dt_app_defects_t;

void dt_app_defects_free(dt_app_defects_t *defects);

typedef struct dt_app_search_watch_t
{
  /** called now and then, by the thread that searches, with what is done from
   *  0 to 1. FALSE stops the search. */
  gboolean (*step)(gpointer data,
                   const float done);
  gpointer data;
} dt_app_search_watch_t;

/* These return all that may be of use at any sensitivity: a change of it is a
   look at the scores. NULL when stopped, or without memory. watch may be NULL. */

/** a scan of film: spots, hairs and scratches, bright or dark. rgb as in a
 *  file, sRGB, 3 bytes per pixel. */
dt_app_defects_t *dt_app_search_scan(const uint8_t *rgb,
                                     const int width,
                                     const int height,
                                     const dt_app_search_watch_t *watch);

/** the picture for the next one should be about that wide */
#define DT_APP_SEARCH_SENSOR_WIDTH 2400

/** shadows of the dust of the sensor: round, soft, dark. light: linear, 0 to
 *  1, one value per pixel. across: how wide the picture is as the sensor saw
 *  it, that is its height for a photo turned a quarter. */
dt_app_defects_t *dt_app_search_sensor(const float *light,
                                       const int width,
                                       const int height,
                                       const int across,
                                       const dt_app_search_watch_t *watch);

/** spots of the skin: the same search, that proposes more. rgb: linear sRGB,
 *  3 values per pixel. What is as dark in red as in green, very dark or long
 *  is not sure: it may be a beauty spot or a scar. */
dt_app_defects_t *dt_app_search_skin(const float *rgb,
                                     const int width,
                                     const int height,
                                     const int across,
                                     const dt_app_search_watch_t *watch);

/** the smallest score that is proposed, for a sensitivity from 0 to 1 */
float dt_app_search_scan_threshold(const float sensitivity);
float dt_app_search_sensor_threshold(const float sensitivity);
float dt_app_search_skin_threshold(const float sensitivity);

/** how many are proposed at that threshold: the first ones of the list */
int dt_app_defects_above(const dt_app_defects_t *defects,
                         const float threshold);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
