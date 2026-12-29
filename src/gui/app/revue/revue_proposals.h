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

#include "gui/app/revue/revue_photo.h"

G_BEGIN_DECLS

/* what a search proposes, and what the person said of it. Calculations only.
   Nothing is ever computed again for a slider: the scores are kept. */

typedef enum dt_app_shape_t
{
  DT_APP_SHAPE_SPOT = 0,
  DT_APP_SHAPE_HAIR,
  DT_APP_SHAPE_SCRATCH, // long and straight, along the film
  DT_APP_SHAPES
} dt_app_shape_t;

typedef struct dt_app_filter_t
{
  float sensitivity;  // 0 to 1
  // the others are for a scan only
  gboolean light, dark; // as seen on screen
  gboolean shapes[DT_APP_SHAPES];
  float smallest;       // across, in pixels of the original
} dt_app_filter_t;

typedef struct dt_app_proposal_t
{
  dt_app_defect_t *defect;
  dt_app_shape_t shape;
  gboolean light;
  gboolean refused;
  gboolean done;  // a correction covers it
  gboolean shown; // kept by the filter, and not done
} dt_app_proposal_t;

typedef struct dt_app_proposals_t
{
  dt_app_search_kind_t kind;
  float width, height; // of the original
  int count;
  dt_app_proposal_t *list; // the surest first
  dt_app_defects_t *defects;
  gboolean turned;     // the photo was converted from a negative then

  int shown, refused;      // of those shown
  int done;                // kept by the filter, and corrected
  int shapes[DT_APP_SHAPES]; // with the filter, whatever shapes it keeps
} dt_app_proposals_t;

/** takes defects, whose places are those of dt_app_search_photo() */
dt_app_proposals_t *dt_app_proposals_new(dt_app_defects_t *defects,
                                         const dt_app_search_kind_t kind,
                                         const gboolean negative,
                                         const int width,
                                         const int height);
void dt_app_proposals_free(dt_app_proposals_t *p);

/** what is shown, and the numbers. corrections: dt_app_correction_t, those of
 *  the photo now. So one that was undone is proposed again. NULL: as before. */
void dt_app_proposals_update(dt_app_proposals_t *p,
                             const dt_app_filter_t *filter,
                             const GList *corrections);
void dt_app_proposals_cover(dt_app_proposals_t *p,
                            const GList *corrections);

/** the correction that would cover it: its points are those of the proposal */
dt_app_correction_t dt_app_proposal_correction(const dt_app_proposals_t *p,
                                               const int index);

/** the correction of the list that covers it, NULL if none does */
const dt_app_correction_t *dt_app_proposal_covered(const dt_app_proposals_t *p,
                                                   const int index,
                                                   const GList *corrections);

/** one of them covers that place of a photo of width x height */
gboolean dt_app_place_is_covered(const GList *corrections,
                                 const float u,
                                 const float v,
                                 const int width,
                                 const int height);

/** those shown, to go from one to the next without crossing the photo: count
 *  of them in number. To free. */
int *dt_app_proposals_walk(const dt_app_proposals_t *p,
                           int *number);

/** the photo was converted from a negative since, or is one again: what was
 *  light is dark. TRUE if that is new */
gboolean dt_app_proposals_turn(dt_app_proposals_t *p,
                               const gboolean turned);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
