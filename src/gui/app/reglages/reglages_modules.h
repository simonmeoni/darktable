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

#include "develop/imageop.h"
#include "gui/app/reglages/negatif_modules.h"
#include "gui/app/reglages/reglages_calc.h"

G_BEGIN_DECLS

/* the settings of reglages_calc.h on the photo shown: reads them from the
   modules of the photo view, writes them in its history. Any panel may use it;
   GUI thread, photo view only.

     dt_app_photo_settings_t p;
     if(!dt_app_photo_settings_read(&p)) return;
     dt_app_edit_begin();
     p.s.v[DT_APP_SET_EXPOSURE] = 1.0;
     dt_app_photo_settings_write(&p, DT_APP_PART_BIT(DT_APP_PART_EXPOSURE));
     dt_app_edit_end();

   Everything written between begin and end is one undo step. */

#define DT_APP_PART_BIT(part) (1u << (part))
#define DT_APP_ALL_PARTS ((1u << DT_APP_PARTS) - 1)
/** with the parts: the conversion of a negative. It is no part, for it changes
 *  what temperature and tint are: read the settings again after it */
#define DT_APP_NEGATIVE_BIT (1u << DT_APP_PARTS)

typedef struct dt_app_photo_settings_t
{
  dt_imgid_t imgid; // the photo they are from: they are not written on another
  dt_app_settings_t s;
  dt_app_camera_t camera;
  /** the eye of the section is closed: the values are kept, the photo is shown
   *  and exported without them */
  gboolean off[DT_APP_GROUPS];
  /** "Réglé dans darktable": the module holds what our sliders cannot show, or
   *  another instance of it is at work */
  gboolean elsewhere[DT_APP_PARTS];
  dt_app_negative_state_t negative;
} dt_app_photo_settings_t;

/** FALSE when there is no photo open, p is not touched */
gboolean dt_app_photo_settings_read(dt_app_photo_settings_t *p);

/** writes the parts given by their bits, if they are not so already. The
 *  modules are made when they are first needed. FALSE: nothing to change. */
gboolean dt_app_photo_settings_write(const dt_app_photo_settings_t *p,
                                     guint32 parts);

/** the parts of a section */
guint32 dt_app_group_parts(const dt_app_group_t group);

void dt_app_edit_begin(void);
void dt_app_edit_end(void);
gboolean dt_app_editing(void);

/** the instance of a part on this photo, or NULL */
dt_iop_module_t *dt_app_part_module(const dt_app_part_t part);

/** the parameters alone, in any instance of the module of that part (that of a
 *  mask); neither the history nor the screen are told */
void dt_app_part_to_params(const dt_app_part_t part,
                           const dt_app_settings_t *s,
                           const dt_app_camera_t *camera,
                           const dt_iop_module_so_t *so,
                           dt_iop_params_t *params);

/** and back; FALSE: see dt_app_part_decode() */
gboolean dt_app_part_from_params(const dt_app_part_t part,
                                 const dt_iop_module_so_t *so,
                                 const dt_iop_params_t *params,
                                 const dt_app_camera_t *camera,
                                 dt_app_settings_t *s);

/** under a hand that moves, after a write: only the image on screen is computed.
 *  The preview, that gives the histogram, would take half of the processor.
 *  dt_app_preview_release() computes it for the last values. */
void dt_app_preview_hold(void);
void dt_app_preview_release(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
