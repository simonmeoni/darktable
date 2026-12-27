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

/* what is lit in the bar, and the rules it makes for darktable's collection */

typedef enum dt_app_filter_button_t
{
  DT_APP_FILTER_KEPT = 0,
  DT_APP_FILTER_REJECTED,
  DT_APP_FILTER_CHANGED,
  DT_APP_FILTER_RAW,
  DT_APP_FILTER_SCAN,
  DT_APP_FILTER_BUTTONS,
} dt_app_filter_button_t;

typedef struct dt_app_filters_t
{
  int stars; // this many or more, 0: any
  gboolean on[DT_APP_FILTER_BUTTONS];
} dt_app_filters_t;

typedef struct dt_app_filter_rule_t
{
  const char *name; // for dt_app_filter_set()
  int property;     // dt_collection_properties_t
  char text[16];    // empty: no such rule
} dt_app_filter_rule_t;

#define DT_APP_FILTER_RULES 6

/** a click on a button. Two that no photo can answer together (kept and
 *  rejected, raw and scan) take the place of each other. */
void dt_app_filters_toggle(dt_app_filters_t *f,
                           const dt_app_filter_button_t button);

/** a click on a star, 1 to 5; the same one again takes the filter away */
void dt_app_filters_star(dt_app_filters_t *f,
                         const int star);

gboolean dt_app_filters_any(const dt_app_filters_t *f);

void dt_app_filters_rules(const dt_app_filters_t *f,
                          dt_app_filter_rule_t rules[DT_APP_FILTER_RULES]);

G_END_DECLS

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
