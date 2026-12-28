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

#include "gui/app/prereglages/prereglages.h"
#include "common/file_location.h"
#include "gui/app/app_shell.h"
#include "gui/app/prereglages/prereglages_panel.h"
#include "gui/app/prereglages/prereglages_photo.h"

static void _draw(cairo_t *cr,
                  const int width,
                  const int height,
                  const dt_app_pointer_t *p)
{
  dt_app_photo_preset_draw(cr, width, height);
}

void dt_app_prereglages_register(void)
{
  static const dt_app_canvas_t canvas = { .draw = _draw };
  static const dt_app_tool_t tool =
  {
    .id = "prereglages",
    .title = "Préréglages",
    .tooltip = "Préréglages",
    .icon = DT_APP_ICON_PRESETS,
    .place = DT_APP_RIGHT,
    .build = dt_app_presets_panel_build,
    .opened = dt_app_presets_panel_opened,
    .closed = dt_app_presets_panel_closed,
    .photo_changed = dt_app_presets_panel_photo_changed,
    .history_changed = dt_app_presets_panel_history_changed,
    .used = dt_app_presets_panel_used,
    .describe = dt_app_presets_panel_describe,
    .canvas = &canvas,
  };
  char config[PATH_MAX] = { 0 };
  dt_loc_get_user_config_dir(config, sizeof(config));
  char *folder = g_build_filename(config, "prereglages", NULL);
  dt_app_presets_open(folder);
  g_free(folder);
  dt_app_photo_preset_init();
  dt_app_register_tool(&tool);
  dt_app_presets_sheet_register();
  dt_app_resume_register();
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
