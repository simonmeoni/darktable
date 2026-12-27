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


#include "gui/app/selection/selection_hdr.h"
#include "gui/app/app_shell.h"

static gint _refused = 0; // the message of the last merge that failed

guint dt_app_hdr_begin(void)
{
  dt_app_message_end(g_atomic_int_get(&_refused));
  g_atomic_int_set(&_refused, 0);
  return dt_app_progress_start("Fusion HDR…", NULL, NULL);
}

void dt_app_hdr_progress(const guint id,
                         const double fraction)
{
  dt_app_progress_set(id, fraction);
}

void dt_app_hdr_end(const guint id,
                    const char *name,
                    const char *why)
{
  dt_app_progress_end(id);
  char *text = name ? g_strdup_printf("Fusion HDR terminée : %s", name)
    : why ? g_strdup_printf("Fusion HDR impossible : %s", why) : NULL;
  if(name) dt_app_toast(text);
  else if(why) g_atomic_int_set(&_refused, dt_app_error(text, NULL, NULL, NULL));
  g_free(text);
}

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
