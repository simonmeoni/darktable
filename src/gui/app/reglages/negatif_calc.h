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

G_BEGIN_DECLS

/* a scanned negative turned into a positive: what the film is, and from the
   sliders of the section to the parameters of darktable's negadoctor, and
   back. Numbers in, numbers out: no interface, no photo, no history here.

   The sliders speak of the positive. They are kept in the parameters
   themselves: exposure, black, gamma and soft_clip hold one slider each, and
   the fourth components of wb_high and wb_low, which no pixel uses, hold
   temperature and tint, so that the balance found automatically can always be
   told from what a person has added to it. */

typedef enum dt_app_negative_slider_t
{
  DT_APP_NEGATIVE_EXPOSURE = 0, // EV on the positive
  DT_APP_NEGATIVE_CONTRAST,
  DT_APP_NEGATIVE_BLACKS,
  DT_APP_NEGATIVE_HIGHLIGHTS,
  DT_APP_NEGATIVE_TEMPERATURE, // color film only
  DT_APP_NEGATIVE_TINT,        // color film only
  DT_APP_NEGATIVE_SLIDERS
} dt_app_negative_slider_t;

#define DT_APP_NEGATIVE_EXPOSURE_MAX 2.0 // the others go from -100 to 100

// the parameters of negadoctor, version 2, field for field
typedef struct dt_app_negative_params_t
{
  int film_stock; // 0 black and white, 1 color
  float Dmin[4];
  float wb_high[4];
  float wb_low[4];
  float D_max;
  float offset;
  float black;
  float gamma;
  float soft_clip;
  float exposure;
} dt_app_negative_params_t;

// what the film and the frame ask for, before any slider
typedef struct dt_app_negative_film_t
{
  gboolean color;
  float base[3];  // what the scanner reads through the bare film
  float slope[3]; // how fast each channel gets lighter with the density
  float foot[3];  // where each one leaves black
} dt_app_negative_film_t;

typedef struct dt_app_negative_t
{
  dt_app_negative_film_t film;
  double v[DT_APP_NEGATIVE_SLIDERS];
  // the tone mappers switched off by the conversion, one bit each
  int muted;
} dt_app_negative_t;

typedef enum dt_app_negative_doubt_t
{
  DT_APP_NEGATIVE_SURE = 0,
  DT_APP_NEGATIVE_NO_EDGE,  // no bare film to be seen, the base is a guess
  DT_APP_NEGATIVE_POSITIVE, // looks like a photo that is already a positive
  DT_APP_NEGATIVE_EMPTY     // nothing to work on: no result
} dt_app_negative_doubt_t;

typedef struct dt_app_negative_ask_t
{
  // the frame, 0 to 1, when the photo is cropped; all 0 when it is not
  float frame[4];
  int film;             // -1 to guess, 0 black and white, 1 color
  const float *base;    // the base picked by hand or taken from another photo
  const float *balance; // the slopes of another photo of the roll, for its colors
} dt_app_negative_ask_t;

// rgb: 4 floats per pixel, linear, as negadoctor receives them
dt_app_negative_doubt_t dt_app_negative_analyse(const float *rgb,
                                                int width,
                                                int height,
                                                const dt_app_negative_ask_t *ask,
                                                dt_app_negative_film_t *film);

/** what an analysis says of a photo that nobody called a negative. Better to miss
 *  one than to take a photo for one: those in black and white are missed */
gboolean dt_app_negative_is_likely(dt_app_negative_doubt_t doubt,
                                   const dt_app_negative_film_t *film);

/** the same bare film scanned lighter or darker, enough to matter */
gboolean dt_app_negative_same_film(const float a[3], const float b[3]);

void dt_app_negative_encode(const dt_app_negative_t *n, dt_app_negative_params_t *p);

/* FALSE when the parameters say something the sliders can not: they were set
   in darktable. n is then the nearest */
gboolean dt_app_negative_decode(const dt_app_negative_params_t *p, dt_app_negative_t *n);

// what negadoctor makes of a pixel: the same formula, for the pickers and the retouch
void dt_app_negative_print(const dt_app_negative_params_t *p, const float in[3], float out[3]);

// temperature and tint that make this place of the scan gray. FALSE when none does
gboolean dt_app_negative_gray(const dt_app_negative_t *n,
                              const float in[3],
                              double *temperature,
                              double *tint);

G_END_DECLS


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
