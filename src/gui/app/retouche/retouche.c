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

/* darktable's own retouch module, as it is: its controls in our panel, its
   shapes on the photo. */

static GtkWidget *_slot = NULL;

static GtkWidget *_build(void)
{
  GtkWidget *pad = dt_app_pad_new();
  _slot = dt_app_module_slot_new("retouch");
  dt_gui_box_add(pad, _slot);
  return pad;
}

static void _opened(void)
{
  dt_app_module_slot_open(_slot);
}

static void _closed(void)
{
  dt_app_module_slot_close(_slot);
}

static gboolean _used(const dt_imgid_t imgid)
{
  // choosing a shape is enough to switch the module on
  return dt_app_module_enabled("retouch") && dt_app_module_shapes("retouch") > 0;
}

void dt_app_retouche_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "retouche",
    .title = "Retouche",
    .tooltip = "Retouche (T)",
    .icon = DT_APP_ICON_RETOUCH,
    .place = DT_APP_RIGHT,
    .build = _build,
    .opened = _opened,
    .closed = _closed,
    .used = _used,
  };
  dt_app_register_tool(&tool);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
