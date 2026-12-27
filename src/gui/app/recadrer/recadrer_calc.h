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

/* the geometry of the tool "Recadrer", without interface nor pipe.

   The frame is in fractions of the photo that enters darktable's crop: the
   photo straightened, without its black corners, and turned as it is seen.
   Straightening and perspective are what the person sees; darktable applies
   them before it turns or mirrors the photo, so they change sign or place with
   the orientation (dt_app_tilt_to_module()). */

typedef enum dt_app_format_t
{
  DT_APP_FORMAT_FREE = 0,
  DT_APP_FORMAT_3_2,
  DT_APP_FORMAT_4_5,
  DT_APP_FORMAT_1_1,
  DT_APP_FORMAT_16_9,
  DT_APP_FORMATS
} dt_app_format_t;

typedef struct dt_app_frame_t
{
  double x, y, w, h;
} dt_app_frame_t;

#define DT_APP_FRAME_MIN 0.08 // smallest side

typedef enum dt_app_grip_t
{
  DT_APP_GRIP_NONE = 0, // out of the frame: the photo turns
  DT_APP_GRIP_LEFT = 1 << 0,
  DT_APP_GRIP_RIGHT = 1 << 1,
  DT_APP_GRIP_TOP = 1 << 2,
  DT_APP_GRIP_BOTTOM = 1 << 3,
  DT_APP_GRIP_INSIDE = 1 << 4,
} dt_app_grip_t;

/** as they are seen: degrees, clockwise; -100 to 100, positive makes the
 *  bottom, or the right, bigger */
typedef struct dt_app_tilt_t
{
  double angle, vertical, horizontal;
} dt_app_tilt_t;

/** the two numbers of a format; FALSE for the free one */
gboolean dt_app_format_sides(const dt_app_format_t format,
                             int *width,
                             int *height);

/** width over height, in fractions of a photo of that aspect (width over
 *  height, in pixels). turned: portrait instead of landscape or the reverse. 0
 *  for the free format. */
double dt_app_format_ratio(const dt_app_format_t format,
                           const gboolean turned,
                           const double aspect);

/** the biggest frame of that ratio, in the middle */
dt_app_frame_t dt_app_frame_biggest(const double ratio);

/** the format of ratio_d and ratio_n of darktable's crop, turned or not in a
 *  photo of that aspect. FALSE: one the app does not have, format is free. */
gboolean dt_app_format_from_module(const int ratio_d,
                                   const int ratio_n,
                                   const double aspect,
                                   dt_app_format_t *format,
                                   gboolean *turned);

void dt_app_format_to_module(const dt_app_format_t format,
                             const gboolean turned,
                             const double aspect,
                             int *ratio_d,
                             int *ratio_n);

/** what is under x, y when the photo is width by height; all in pixels */
int dt_app_frame_grip(const dt_app_frame_t *f,
                      const double width,
                      const double height,
                      const double x,
                      const double y,
                      const double reach);

/** the frame once that grip has moved by dx, dy, in fractions. ratio 0: free */
dt_app_frame_t dt_app_frame_drag(const dt_app_frame_t *start,
                                 const int grip,
                                 const double dx,
                                 const double dy,
                                 const double ratio);

/** the frame once the photo has other proportions: of the new ratio, as big in
 *  the photo as it was, and as near as can be to where it was */
dt_app_frame_t dt_app_frame_fitted(const dt_app_frame_t *f,
                                   const double ratio);

dt_app_frame_t dt_app_frame_mirrored(const dt_app_frame_t *f);

gboolean dt_app_frame_is_whole(const dt_app_frame_t *f);

/* orientation: the bits of dt_image_orientation_t */

/** the same seen in a mirror, left and right exchanged */
int dt_app_orientation_mirrored(const int orientation);

/** parameters of darktable's module ashift: rotation, lensshift_v, _h */
void dt_app_tilt_to_module(const dt_app_tilt_t *t,
                           const int orientation,
                           float *rotation,
                           float *vertical,
                           float *horizontal);

void dt_app_tilt_from_module(const float rotation,
                             const float vertical,
                             const float horizontal,
                             const int orientation,
                             dt_app_tilt_t *t);

typedef enum dt_app_cut_t // as dt_iop_ashift_crop_t
{
  DT_APP_CUT_NONE = 0,     // black corners and all
  DT_APP_CUT_LARGEST,
  DT_APP_CUT_PROPORTIONS,  // the biggest one with those of the photo
} dt_app_cut_t;

/** all that ashift does. This tool changes the first three, the others are
 *  darktable's: focal is 28, compression 0 and aspect 1 without lens model. */
typedef struct dt_app_warp_t
{
  float rotation, vertical, horizontal;
  float shear;
  float focal;       // f_length by crop_factor
  float compression; // orthocorr
  float aspect;
  dt_app_cut_t cut;
} dt_app_warp_t;

gboolean dt_app_warp_is_neutral(const dt_app_warp_t *w);

/** the box without a black corner: left, top, right, bottom in fractions of
 *  what ashift gives. width and height: of the photo that enters it. Returns
 *  the proportions of what is left, width over height. */
double dt_app_warp_box(const double width,
                       const double height,
                       const dt_app_warp_t *w,
                       double box[4]);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
