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

G_BEGIN_DECLS

/* the sheet "Imprimer", for one photo */

typedef enum dt_app_print_state_t
{
  DT_APP_PRINT_IMPOSSIBLE = 0, // not in this build
  DT_APP_PRINT_SEARCHING,
  DT_APP_PRINT_NO_PRINTER,
  DT_APP_PRINT_READY,
} dt_app_print_state_t;

/** looks for printers again; changed() is called once the answer is known */
void dt_app_print_look(void (*changed)(void));
dt_app_print_state_t dt_app_print_state(void);

void dt_app_print_open(const dt_imgid_t imgid);

void dt_app_print_register(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
