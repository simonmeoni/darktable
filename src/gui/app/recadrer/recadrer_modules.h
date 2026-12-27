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

#include "common/darktable.h"
#include "gui/app/recadrer/recadrer_calc.h"

G_BEGIN_DECLS

/* the geometry of the open photo, in darktable's modules ashift
   (straightening, perspective), flip (mirror) and crop (frame).
   For the GUI thread, in the photo view. */

typedef struct dt_app_geometry_t
{
  dt_imgid_t imgid;
  dt_app_tilt_t tilt;
  int orientation;   // bits of dt_image_orientation_t, as the photo is shown
  int straight;      // the one of the file
  dt_app_frame_t frame;
  dt_app_format_t format;
  gboolean turned;
  double aspect;     // width over height, of what the frame is cut in
  gboolean warped;    // ashift was at work: what this tool does not know of it is kept
  gboolean elsewhere; // and there is something of that
} dt_app_geometry_t;

enum
{
  DT_APP_GEOMETRY_TILT = 1 << 0,
  DT_APP_GEOMETRY_MIRROR = 1 << 1,
  DT_APP_GEOMETRY_FRAME = 1 << 2,
  DT_APP_GEOMETRY_ALL = 7,
};

gboolean dt_app_geometry_read(dt_app_geometry_t *g);

/** the aspect again, once the pipe knows the size of the photo */
void dt_app_geometry_measure(dt_app_geometry_t *g);

/** seen in a mirror or not? */
gboolean dt_app_geometry_is_mirrored(const dt_app_geometry_t *g);

/** as the file is */
void dt_app_geometry_reset(dt_app_geometry_t *g);

/** what is neutral switches its module off. A tilt may change the proportions
 *  of the photo: aspect follows, and a frame that has a format with it.
 *  FALSE: nothing had to change. */
gboolean dt_app_geometry_write(dt_app_geometry_t *g,
                               guint32 what);

/** all that is written before the end is one undo step */
void dt_app_geometry_end(void);

/** the whole photo is shown, without darktable's own frame, until FALSE */
void dt_app_geometry_show_whole(const gboolean whole);

/** where the photo before its crop is in the view, in pixels: also what the
 *  crop hides. FALSE when it is not known yet. */
gboolean dt_app_geometry_place(double *x,
                               double *y,
                               double *width,
                               double *height);

/** is the whole of it on screen now? */
gboolean dt_app_geometry_whole_is_shown(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
