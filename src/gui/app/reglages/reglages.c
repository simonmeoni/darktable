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

#include "gui/app/app_shell.h"
#include "gui/app/reglages/reglages_panel.h"

#include "develop/blend.h"
#include "develop/imageop.h"
#include "gui/presets.h"

#define OPTICS_PRESET "Optique corrigée au départ"

// also before another photo
static void _closed(void)
{
  dt_app_reglages_pick(FALSE);
  dt_app_negative_pick_end();
  dt_app_reglages_end();
}

// raw files start with their optics corrected, as cameras do for their JPEG. a
// preset of darktable does it when a photo is opened for the first time, so the
// photos already edited stay as they are
static void _correct_optics(void)
{
  for(const GList *l = darktable.iop; l; l = g_list_next(l))
  {
    const dt_iop_module_so_t *so = l->data;
    if(strcmp(so->op, "lens")) continue;
    const int version = so->version();
    (dt_gui_presets_add_generic)(OPTICS_PRESET, so->op, version, NULL, 0, TRUE, DEVELOP_BLEND_CS_NONE);
    dt_gui_presets_update_format(BUILTIN_PRESET(OPTICS_PRESET), so->op, version, FOR_RAW);
    dt_gui_presets_update_autoapply(BUILTIN_PRESET(OPTICS_PRESET), so->op, version, TRUE);
  }
}

void dt_app_reglages_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "reglages",
    .title = "Réglages",
    .tooltip = "Réglages (E)",
    .icon = DT_APP_ICON_ADJUST,
    .place = DT_APP_RIGHT,
    .build = dt_app_reglages_build,
    .closed = _closed,
    .photo_changed = dt_app_reglages_photo_changed,
    .history_changed = dt_app_reglages_history_changed,
    .describe = dt_app_reglages_describe,
  };
  dt_app_register_tool(&tool);
  dt_app_reglages_connect_probe();
  _correct_optics();
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
