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

#include "gui/app/masques/masques.h"
#include "gui/app/masques/masques_zone.h"
#include "gui/app/peau/peau_calc.h"

G_BEGIN_DECLS

/* the masks of the photo shown, in its history. GUI thread, photo view only.

   A mask is a set of instances of darktable's modules, all named after it:

     exposure          the zone is here, as a mask with groups; it also does
                       "Exposition", and at 0 it changes nothing
     toneequal, colorbalancergb (twice), channelmixerrgb, diffuse, bilat
                       only once their setting is used; their mask is the one
                       of the first, read as a raster mask

   So the zone is drawn once, and a range of light or of color is looked for in
   the photo as the settings of the whole photo leave it at the exposure, not in
   what each module gets. Each instance comes after all those of its module: a
   mask adjusts what the whole photo was set to. The numbers are those of the
   sliders of the whole photo, given by the same code (reglages_modules.h).

   What makes an instance one of ours is the name of the group of its mask,
   which darktable shows and never changes, not its own name. */

typedef enum dt_app_local_t
{
  DT_APP_LOCAL_EXPOSURE = 0,
  DT_APP_LOCAL_CONTRAST,
  DT_APP_LOCAL_HIGHLIGHTS,
  DT_APP_LOCAL_SHADOWS,
  DT_APP_LOCAL_TEMPERATURE, // -100 to 100: see dt_app_warmth_kelvin()
  DT_APP_LOCAL_SATURATION,
  DT_APP_LOCAL_TEXTURE,
  DT_APP_LOCAL_CLARITY,
  DT_APP_LOCALS
} dt_app_local_t;

typedef struct dt_app_mask_t
{
  dt_mask_id_t id;      // stays the same as long as the mask is there
  char name[128];
  gboolean off;         // its eye
  dt_app_zone_t *zone;  // NULL: it was changed in darktable, only the rest is ours
  double v[DT_APP_LOCALS];
  gboolean elsewhere[DT_APP_LOCALS]; // set in darktable to what no slider gives
} dt_app_mask_t;

/** in the order they are applied; free with dt_app_masks_free() */
GList *dt_app_masks_list(void);
void dt_app_masks_free(GList *masks);
gboolean dt_app_masks_any(void);
void dt_app_mask_free(dt_app_mask_t *mask);

/** the instance that has the zone, or NULL */
dt_iop_module_t *dt_app_mask_module(const dt_mask_id_t id);

/** everything between the two is one undo step, none if nothing changed. They
 *  may be nested. */
void dt_app_masks_begin(void);
void dt_app_masks_end(void);
gboolean dt_app_masks_editing(void);

/** its new id, NO_MASKID if it could not be made */
dt_mask_id_t dt_app_mask_add(const char *name,
                             const dt_app_zone_t *zone);

gboolean dt_app_mask_set_zone(const dt_mask_id_t id,
                              const dt_app_zone_t *zone);
gboolean dt_app_mask_set(const dt_mask_id_t id,
                         const dt_app_local_t setting,
                         const double value);
gboolean dt_app_mask_set_off(const dt_mask_id_t id,
                             const gboolean off);
gboolean dt_app_mask_rename(const dt_mask_id_t id,
                            const char *name);
gboolean dt_app_mask_remove(const dt_mask_id_t id);

/* ---- the skin: one zone more, not in the list ---- */

/* its zone and its smoothing are one instance of "atrous" */

typedef struct dt_app_skin_t
{
  dt_app_zone_t *zone; // NULL: changed in darktable
  double v[DT_APP_SKIN_SETTINGS];
  gboolean elsewhere;  // set in darktable to what no slider gives
} dt_app_skin_t;

/** NULL if the skin of this photo was not looked for */
dt_app_skin_t *dt_app_skin_get(void);
void dt_app_skin_free(dt_app_skin_t *skin);

/** the instance, or NULL */
dt_iop_module_t *dt_app_skin_module(void);

/** the first time, with the settings at their start */
gboolean dt_app_skin_set_zone(const dt_app_zone_t *zone);
gboolean dt_app_skin_set(const dt_app_skin_setting_t setting,
                         const double value);
gboolean dt_app_skin_remove(void);

/** width and height of the original, for masques_zone.h */
gboolean dt_app_mask_photo_size(float size[2]);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
