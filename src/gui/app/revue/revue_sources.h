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

#include "gui/app/revue/revue_search.h"

G_BEGIN_DECLS

/* the areas and the sources of many corrections at once, in a picture that is
   in memory. A calculation only, for any thread: the rules are those of
   gui/app/retouche/corrections.c, that reads the screen. */

typedef struct dt_app_patch_t
{
  int count;     // 1: a disc, more: along a line
  float *points; // in pixels of the picture
  float radius, soft; // asked for, then fitted. In pixels, and a part of it
  gboolean exact;     // a clone
  /** the pixel x, y is x * right + y * down + origin in the original, 0 to 1:
   *  out of it there is nothing. All 0: not looked at. */
  float origin[2], right[2], down[2];

  float source[2];  // where the first point is copied from
  gboolean doubt;   // it may be seen
  gboolean placed;  // FALSE: there is no place for its source
} dt_app_patch_t;

/** rgb: sRGB, 3 bytes per pixel. others are not to be copied from either. FALSE
 *  once stopped. */
gboolean dt_app_patches_find(const uint8_t *rgb,
                             const int width,
                             const int height,
                             dt_app_patch_t *patches,
                             const int count,
                             const dt_app_patch_t *others,
                             const int others_count,
                             const dt_app_search_watch_t *watch);

typedef struct dt_app_patches_t
{
  int count;
  dt_app_patch_t *list;
  float *points; // of all of them
} dt_app_patches_t;
void dt_app_patches_free(dt_app_patches_t *patches);

/** what is around a patch, and what it becomes: size x size pixels each, as
 *  cairo has them (RGB24). look: what each value becomes on screen. Close to
 *  what the module gives, that does it with more precision. */
void dt_app_patch_draw(const uint8_t *rgb,
                       const int width,
                       const int height,
                       const dt_app_patch_t *patch,
                       const uint8_t look[3][256],
                       const int size,
                       uint32_t *before,
                       uint32_t *after);

/** what each value of the picture becomes on screen, from count places of it, x
 *  and y in at, and what is seen there, 0 to 255 in seen. blur: how many pixels
 *  of the picture make one of the screen. TRUE when light becomes dark. */
gboolean dt_app_look_find(const uint8_t *rgb,
                          const int width,
                          const int height,
                          const float *at,
                          const float *seen,
                          const size_t count,
                          const int blur,
                          uint8_t look[3][256]);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
