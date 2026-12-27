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

#include "gui/app/importer/importer_names.h"

#include <string.h>

#define PICTURES "Images"

char *dt_app_import_folder_text(const char *path,
                                const char *pictures)
{
  const size_t n = strlen(pictures);
  if(strncmp(path, pictures, n) || (path[n] && path[n] != '/')) return g_strdup(path);
  char **parts = g_strsplit(path + n, "/", -1);
  GString *text = g_string_new(PICTURES);
  for(int i = 0; parts[i]; i++)
    if(parts[i][0]) g_string_append_printf(text, " / %s", parts[i]);
  g_strfreev(parts);
  return g_string_free(text, FALSE);
}

char *dt_app_import_folder_path(const char *text,
                                const char *pictures)
{
  char *clean = g_strstrip(g_strdup(text));
  if(!clean[0])
  {
    g_free(clean);
    return NULL;
  }
  const gboolean whole = clean[0] == '/', home = clean[0] == '~';
  GString *path = g_string_new(whole ? "" : home ? g_get_home_dir() : pictures);
  char **parts = g_strsplit(clean, "/", -1);
  gboolean ok = TRUE;
  for(int i = 0; parts[i] && ok; i++)
  {
    char *part = g_strstrip(parts[i]);
    if(!part[0] || (i == 0 && home) || (i == 0 && !strcmp(part, PICTURES))) continue;
    // hidden folders too: photos would be lost to the eye
    ok = part[0] != '.';
    g_string_append_printf(path, "/%s", part);
  }
  ok = ok && path->len && (!home || clean[1] == '/' || !clean[1]);
  g_strfreev(parts);
  g_free(clean);
  char *found = g_string_free(path, FALSE);
  if(!ok) g_clear_pointer(&found, g_free);
  return found;
}

char *dt_app_import_folder_of_day(const char *pictures,
                                  const int year,
                                  const int month,
                                  const int day)
{
  return g_strdup_printf("%s/%04d/%04d-%02d-%02d", pictures, year, year, month, day);
}

char *dt_app_import_album_of_day(const int month,
                                 const int day)
{
  static const char *const months[] =
    { "janvier", "février", "mars", "avril", "mai", "juin", "juillet", "août",
      "septembre", "octobre", "novembre", "décembre" };
  return g_strdup_printf("Import du %d%s %s", day, day == 1 ? "er" : "",
                         months[CLAMP(month, 1, 12) - 1]);
}

char *dt_app_import_album_name(const char *text)
{
  // "|" makes folders of tags, "," separates them in the fields of darktable
  char *name = g_strstrip(g_strdelimit(g_strdup(text), "|,", '-'));
  if(!name[0]) g_clear_pointer(&name, g_free);
  return name;
}

char *dt_app_import_preset_text(const char *name)
{
  if(g_str_has_prefix(name, "_l10n_") || g_str_has_prefix(name, "darktable|")) return NULL;
  char **parts = g_strsplit(name, "|", -1);
  char *text = g_strjoinv(" / ", parts);
  g_strfreev(parts);
  return text;
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
