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

#include "gui/app/export/export_proof.h"
#include "gui/app/export/export_icc.h"
#include "common/colorspaces.h"
#include "control/control.h"
#include "develop/develop.h"

dt_app_export_proof_t dt_app_export_proof(void)
{
  switch(darktable.color_profiles->mode)
  {
    case DT_PROFILE_SOFTPROOF: return DT_APP_EXPORT_PROOF_PAPER;
    case DT_PROFILE_GAMUTCHECK: return DT_APP_EXPORT_PROOF_GAMUT;
    default: return DT_APP_EXPORT_PROOF_NONE;
  }
}

void dt_app_export_proof_set(const dt_app_export_proof_t proof,
                             const char *icc)
{
  dt_develop_t *dev = darktable.develop;
  dt_colorspaces_t *all = darktable.color_profiles;
  if(proof != DT_APP_EXPORT_PROOF_NONE)
  {
    const char *path = dt_app_export_icc_path(icc);
    if(!path) return;
    if(all->softproof_type != DT_COLORSPACE_FILE || g_strcmp0(all->softproof_filename, path))
    {
      // as darktable's own list of proof profiles, src/views/darkroom.c
      all->softproof_type = DT_COLORSPACE_FILE;
      g_strlcpy(all->softproof_filename, path, sizeof(all->softproof_filename));
      DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_CONTROL_PROFILE_USER_CHANGED,
                              DT_COLORSPACES_PROFILE_TYPE_SOFTPROOF);
      dt_dev_reprocess_all(dev);
    }
  }
  const dt_app_export_proof_t now = dt_app_export_proof();
  if(proof == now) return;
  // its buttons, that advanced mode shows, do the work and stay right
  const dt_app_export_proof_t click = proof != DT_APP_EXPORT_PROOF_NONE ? proof : now;
  gtk_button_clicked(GTK_BUTTON(click == DT_APP_EXPORT_PROOF_PAPER ? dev->profile.softproof_button
                                                                   : dev->profile.gamut_button));
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
