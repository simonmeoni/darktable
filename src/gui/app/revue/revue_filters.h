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

/* the filters of the search, on pictures of one channel. The search was tuned
   with those of scipy, so these give the same values: the edges are mirrored
   (c b a | a b c), where the blurs of darktable cut the window, and nothing is
   approximated.

   They use the cores of the machine, or one inside a parallel loop. They
   return FALSE when there is no memory. */

/** mean of a square of size x size pixels, size odd. out may be in. */
gboolean dt_app_filter_mean(const float *in,
                            float *out,
                            const int width,
                            const int height,
                            const int size);

/** median of the same square, size at most 15. No NaN. */
gboolean dt_app_filter_median(const float *in,
                              float *out,
                              const int width,
                              const int height,
                              const int size);

/** gaussian, cut at 4 sigma. out may be in. */
gboolean dt_app_filter_gaussian(const float *in,
                                float *out,
                                const int width,
                                const int height,
                                const double sigma);

/** means of the blocks of k x k pixels; what does not fill a block at the
 *  right and at the bottom is left. out holds (width / k) * (height / k). */
void dt_app_filter_shrink(const float *in,
                          float *out,
                          const int width,
                          const int height,
                          const int k);

/** each pixel becomes a block of k x k; the last ones go on to the edge of
 *  out, that is width x height */
void dt_app_filter_enlarge(const float *in,
                           const int in_width,
                           const int in_height,
                           float *out,
                           const int width,
                           const int height,
                           const int k);

/** the median of count values, that are put in another order; 0 for none */
float dt_app_filter_middle(float *values,
                           const size_t count);

/** i mirrored inside 0 to size - 1 */
static inline int dt_app_filter_mirror(int i,
                                       const int size)
{
  while(i < 0 || i >= size) i = i < 0 ? -1 - i : 2 * size - 1 - i;
  return i;
}

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
