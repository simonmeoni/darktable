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

#include "gui/app/app_module.h"
#include "gui/app/app_shell.h"

static gboolean _used(const dt_imgid_t imgid)
{
  return dt_app_module_enabled("crop") || dt_app_module_enabled("ashift");
}

void dt_app_recadrer_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "recadrer",
    .title = "Recadrer",
    .tooltip = "Recadrer (C)",
    .icon = DT_APP_ICON_CROP,
    .place = DT_APP_RIGHT,
    .separator = TRUE,
    .build = dt_app_soon_new,
    .used = _used,
  };
  dt_app_register_tool(&tool);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
