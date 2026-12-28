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

/* finds things in a picture by calculation. Nothing here knows darktable's
   history nor the interface: rgb is 8-bit sRGB, 3 bytes a pixel, a mask is one
   float a pixel, 0 to 1. Any thread. */

typedef struct dt_app_cut_point_t
{
  float x, y; // in pixels
  int label;  // as dt_seg_point_t: 1 in it, 0 out of it, 2 and 3 the corners of a box
} dt_app_cut_point_t;

/** what is shown of the picture. A thing is looked for in it, but the mask covers
 *  the whole picture, with what goes on beyond the frame. NULL: all is shown. */
typedef struct dt_app_cut_frame_t
{
  const float *at; // x, y of each pixel in the frame, 0 to 1; beyond, it is cropped out
  float width, height; // of the frame, in pixels of the picture
} dt_app_cut_frame_t;

/** the border of a scan: around the picture, of one color, straight and cropped
 *  out. One byte a pixel, NULL if there is none. Free with g_free(). */
uint8_t *dt_app_cut_border(const uint8_t *rgb,
                           const int width,
                           const int height,
                           const dt_app_cut_frame_t *frame);

/** the picture goes on in its place: a border is taken for a sky, or hides it */
void dt_app_cut_fill(uint8_t *rgb,
                     const int width,
                     const int height,
                     const uint8_t *border);

/** the sky: what is smooth or bright and holds to the top of the frame. NULL
 *  if there is none. Free with g_free(). */
float *dt_app_cut_sky(const uint8_t *rgb,
                      const int width,
                      const int height,
                      const dt_app_cut_frame_t *frame);

/** the skin, light or dark: by its hue, which light does not change much, and
 *  without what is much darker than the skin around it (eyes, brows, nostrils),
 *  redder (the mouth) or rough (hair). Wood or sand may be taken for it. NULL if
 *  there is none. */
float *dt_app_cut_skin(const uint8_t *rgb,
                       const int width,
                       const int height,
                       const dt_app_cut_frame_t *frame);

/** what a model answers to points; NULL if it could not. Free with g_free() */
typedef float *(*dt_app_cut_ask_t)(const dt_app_cut_point_t *points,
                                   const int count,
                                   gpointer data);

/** what stands out of the frame, cut out by the model: it is asked about
 *  several places, and the best answer is kept. NULL if nothing stands out. */
float *dt_app_cut_subject(const uint8_t *rgb,
                          const int width,
                          const int height,
                          const dt_app_cut_frame_t *frame,
                          dt_app_cut_ask_t ask,
                          gpointer data);

/** what is at x, y, cut out by the model. NULL if there is nothing clear. */
float *dt_app_cut_object(const uint8_t *rgb,
                         const int width,
                         const int height,
                         const float x,
                         const float y,
                         dt_app_cut_ask_t ask,
                         gpointer data);

/** brings the edge of a mask on that of the picture. reach: how far, in pixels */
void dt_app_cut_refine(float *mask,
                       const uint8_t *rgb,
                       const int width,
                       const int height,
                       const int reach);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
