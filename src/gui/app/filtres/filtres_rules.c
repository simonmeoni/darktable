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

#include "gui/app/filtres/filtres_rules.h"
#include "common/collection.h"

#include <string.h>

void dt_app_filters_toggle(dt_app_filters_t *f,
                           const dt_app_filter_button_t button)
{
  f->on[button] = !f->on[button];
  if(!f->on[button]) return;
  if(button == DT_APP_FILTER_KEPT) f->on[DT_APP_FILTER_REJECTED] = FALSE;
  if(button == DT_APP_FILTER_RAW) f->on[DT_APP_FILTER_SCAN] = FALSE;
  if(button == DT_APP_FILTER_SCAN) f->on[DT_APP_FILTER_RAW] = FALSE;
  if(button == DT_APP_FILTER_REJECTED)
  {
    f->on[DT_APP_FILTER_KEPT] = FALSE;
    // darktable counts a rejected photo as one without a note
    f->stars = 0;
  }
}

void dt_app_filters_star(dt_app_filters_t *f,
                         const int star)
{
  f->stars = f->stars == star ? 0 : star;
  if(f->stars) f->on[DT_APP_FILTER_REJECTED] = FALSE;
}

gboolean dt_app_filters_any(const dt_app_filters_t *f)
{
  gboolean any = f->stars > 0;
  for(int i = 0; i < DT_APP_FILTER_BUTTONS; i++) any |= f->on[i];
  return any;
}

static void _rule(dt_app_filter_rule_t *rule,
                  const char *name,
                  const int property,
                  const gboolean on,
                  const char *text)
{
  rule->name = name;
  rule->property = property;
  g_strlcpy(rule->text, on ? text : "", sizeof(rule->text));
}

void dt_app_filters_rules(const dt_app_filters_t *f,
                          dt_app_filter_rule_t rules[DT_APP_FILTER_RULES])
{
  char stars[8];
  g_snprintf(stars, sizeof(stars), ">=%d", f->stars);
  _rule(&rules[0], "note", DT_COLLECTION_PROP_RATING_RANGE, f->stars > 0, stars);
  // the green label as a mask: its name depends on the language
  _rule(&rules[1], "retenue", DT_COLLECTION_PROP_COLORLABEL, f->on[DT_APP_FILTER_KEPT], "0x4");
  _rule(&rules[2], "rejetee", DT_COLLECTION_PROP_RATING, f->on[DT_APP_FILTER_REJECTED], "-1");
  _rule(&rules[3], "modifiee", DT_COLLECTION_PROP_HISTORY, f->on[DT_APP_FILTER_CHANGED], "$ALTERED");
  const gboolean scan = f->on[DT_APP_FILTER_SCAN];
  _rule(&rules[4], "format", DT_COLLECTION_PROP_FILENAME, scan || f->on[DT_APP_FILTER_RAW],
        scan ? "/NOT RAW" : "/RAW");
  // a jpeg from a camera or a phone knows its exposure, a scanner writes none
  _rule(&rules[5], "scan", DT_COLLECTION_PROP_EXPOSURE, scan, "<=0");
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
