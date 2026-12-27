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

#include "gui/app/export/print_names.h"

#include <math.h>
#include <string.h>

char *dt_app_print_cm_text(const double mm)
{
  // tenths of cm; not printf("%f"), that follows the language
  const int tenths = (int)round(mm);
  return tenths % 10 ? g_strdup_printf("%d,%d", tenths / 10, tenths % 10)
                     : g_strdup_printf("%d", tenths / 10);
}

// "A4", "B5" at the start of a name, in capitals; NULL for another one
static char *_iso(const char *name)
{
  if(g_str_has_prefix(name, "iso_") || g_str_has_prefix(name, "jis_")) name += 4;
  const char letter = g_ascii_toupper(name[0]);
  if((letter != 'A' && letter != 'B' && letter != 'C') || !g_ascii_isdigit(name[1])) return NULL;
  const int digits = g_ascii_isdigit(name[2]) ? 2 : 1;
  // "A4Plus" is not A4
  if(g_ascii_isalnum(name[1 + digits])) return NULL;
  return g_strdup_printf("%c%.*s", letter, digits, name + 1);
}

gboolean dt_app_print_is_borderless(const char *name)
{
  char *lower = g_ascii_strdown(name, -1);
  const gboolean borderless = strstr(lower, "borderless") || strstr(lower, "fullbleed");
  g_free(lower);
  return borderless;
}

char *dt_app_print_paper_text(const char *name,
                              const double width,
                              const double height)
{
  static const struct { const char *start, *text; } known[] =
    { { "Letter", "Lettre US" }, { "na_letter", "Lettre US" }, { "Legal", "Légal US" },
      { "na_legal", "Légal US" }, { "Tabloid", "Tabloïd US" }, { "Postcard", "Carte postale" },
      { "Env", "Enveloppe" }, { "Custom", "Sur mesure" }, { "custom", "Sur mesure" } };
  char *title = _iso(name);
  for(int i = 0; i < G_N_ELEMENTS(known) && !title; i++)
    if(g_str_has_prefix(name, known[i].start)) title = g_strdup(known[i].text);
  const char *border = dt_app_print_is_borderless(name) ? " sans bordure" : "";
  char *w = dt_app_print_cm_text(width), *h = dt_app_print_cm_text(height);
  char *text = title ? g_strdup_printf("%s%s (%s × %s cm)", title, border, w, h)
                     : g_strdup_printf("%s × %s cm%s", w, h, border);
  g_free(w);
  g_free(h);
  g_free(title);
  return text;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
