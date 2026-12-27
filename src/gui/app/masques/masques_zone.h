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

#include "develop/blend.h"
#include "develop/masks.h"

G_BEGIN_DECLS

/* the zone of a mask, and how darktable writes it. Nothing here knows the
   interface, the photo or the history: lists of forms in, lists of forms out.

   A zone is a list of areas (a brush, a gradient, a range...), each put
   together with what comes before it: added, subtracted, or crossed. darktable
   has no such list, it has groups in groups, each with one operator. As a
   product goes into a maximum, any list can be written as

     max( product( max(added first), what was taken from it later... ),
          product( max(added next), what was taken from it later... ), ... )

   which is never more than three groups deep. A brush is itself such a list,
   of strokes painted and erased. dt_app_zone_read() finds the list again; a
   tree that it cannot write back the same way was changed in darktable. */

typedef enum dt_app_area_kind_t
{
  DT_APP_AREA_BRUSH = 0,
  DT_APP_AREA_LINEAR,
  DT_APP_AREA_RADIAL,
  DT_APP_AREA_LIGHT,
  DT_APP_AREA_COLOR,
  DT_APP_AREA_PIXELS, // stored as an image: a subject, an object
  DT_APP_AREA_OTHER,  // another shape of darktable: kept as it is
} dt_app_area_kind_t;

typedef enum dt_app_combine_t
{
  DT_APP_COMBINE_ADD = 0,
  DT_APP_COMBINE_SUBTRACT,
  DT_APP_COMBINE_CROSS,
} dt_app_combine_t;

/** what the numbers of an area are. u, v as in app_shell.h; lengths are a
 *  fraction of the smallest side */
enum
{
  // from the full effect to none
  DT_APP_LINEAR_U0 = 0, DT_APP_LINEAR_V0, DT_APP_LINEAR_U1, DT_APP_LINEAR_V1,
  DT_APP_RADIAL_U = 0, DT_APP_RADIAL_V, DT_APP_RADIAL_RX, DT_APP_RADIAL_RY,
  DT_APP_RADIAL_SOFT, DT_APP_RADIAL_ANGLE, // 0 to 100; degrees
  DT_APP_LIGHT_FROM = 0, DT_APP_LIGHT_TO,  // 0 to 100
  DT_APP_COLOR_HUE = 0, DT_APP_COLOR_CHROMA, DT_APP_COLOR_REACH, // 0 to 1, x 100, 1 to 100
  DT_APP_AREA_NUMBERS = 6
};

/** one stroke of a brush, or one area of the zone: the same thing for
 *  darktable. The first one of a list is always added. */
typedef struct dt_app_area_t
{
  dt_app_area_kind_t kind;
  gboolean factor;  // it multiplies what is there, else the maximum is taken
  gboolean inverse;
  float opacity;
  dt_masks_form_t *form;  // its own copy; NULL for a brush
  GPtrArray *strokes;     // of dt_app_area_t, for a brush
} dt_app_area_t;

typedef struct dt_app_zone_t
{
  gboolean inverted;
  GPtrArray *areas; // of dt_app_area_t
} dt_app_zone_t;

dt_app_zone_t *dt_app_zone_new(void);
dt_app_zone_t *dt_app_zone_copy(const dt_app_zone_t *zone);
void dt_app_zone_free(dt_app_zone_t *zone);

/** size: width and height of the photo, any unit. The new area is given back,
 *  it belongs to the zone. Not for a brush, nor for pixels. In a zone that is
 *  inverted, combine is about what one sees. */
dt_app_area_t *dt_app_zone_add(dt_app_zone_t *zone,
                               const dt_app_area_kind_t kind,
                               const dt_app_combine_t combine,
                               const float numbers[DT_APP_AREA_NUMBERS],
                               const float size[2]);

/** an area without any stroke yet */
dt_app_area_t *dt_app_zone_add_brush(dt_app_zone_t *zone,
                                     const dt_app_combine_t combine);

/** a form made elsewhere; it is taken */
dt_app_area_t *dt_app_zone_add_form(dt_app_zone_t *zone,
                                    const dt_app_combine_t combine,
                                    dt_masks_form_t *form);

/** another form in its place; it is taken */
void dt_app_area_set_form(dt_app_area_t *area,
                          dt_masks_form_t *form);

/** points: count pairs of u, v. radius: of the full effect; soft: what is
 *  added around it, as a part of the radius */
void dt_app_area_add_stroke(dt_app_area_t *brush,
                            const float *points,
                            const int count,
                            const float radius,
                            const float soft,
                            const gboolean erase);

/** FALSE for a brush, pixels, another shape */
gboolean dt_app_area_get(const dt_app_area_t *area,
                         const float size[2],
                         float numbers[DT_APP_AREA_NUMBERS]);
void dt_app_area_set(dt_app_area_t *area,
                     const float numbers[DT_APP_AREA_NUMBERS],
                     const float size[2]);

/** the forms of the zone, the group root first, to be added to forms, where
 *  their ids are not taken. A form keeps its id. root: the id to use for the
 *  group, NO_MASKID for a new one. NULL if there is nothing in the zone */
GList *dt_app_zone_write(const dt_app_zone_t *zone,
                         GList *forms,
                         const dt_mask_id_t root,
                         const char *name);

/** NULL: not a zone of ours, or changed in darktable */
dt_app_zone_t *dt_app_zone_read(GList *forms,
                                const dt_masks_form_t *root);

/** a new group that holds the whole mask of another instance, and its form */
GList *dt_app_zone_write_link(GList *forms,
                              const char *op,
                              const int multi_priority,
                              const dt_mask_id_t root,
                              const char *name);

/** a new list of the ids of every form of that tree, root included */
GArray *dt_app_zone_ids(GList *forms,
                        const dt_masks_form_t *root);

/* ---- temperature of a mask ---- */

/** the light of the day for 0, 10 000 K for 100 as the end of the slider of
 *  the whole photo, and as far on the cold side for -100, in kelvin */
double dt_app_warmth_kelvin(const double warmth);

/** what the three cones of Bradford are multiplied by, and back */
void dt_app_warmth_gains(const double warmth,
                         double gains[3]);
double dt_app_warmth_from_gains(const double gains[3]);

/* ---- names ---- */

/** "Pinceau", then "Pinceau 2"...: the first one that is not in names, a list
 *  of strings. Free with g_free(). */
gchar *dt_app_mask_new_name(const char *base,
                            const GList *names);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
