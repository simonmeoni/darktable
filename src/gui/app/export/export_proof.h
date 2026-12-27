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

/* "Épreuve à l'écran": darktable's own soft proof and gamut check of the open
   photo, with the profile of the paper. GUI thread. */

typedef enum dt_app_export_proof_t
{
  DT_APP_EXPORT_PROOF_NONE = 0,
  DT_APP_EXPORT_PROOF_PAPER, // as the paper will show it
  DT_APP_EXPORT_PROOF_GAMUT, // and what it cannot print is marked
} dt_app_export_proof_t;

dt_app_export_proof_t dt_app_export_proof(void);

/** icc: name of the profile, see export_icc.h; not needed for NONE */
void dt_app_export_proof_set(const dt_app_export_proof_t proof,
                             const char *icc);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
