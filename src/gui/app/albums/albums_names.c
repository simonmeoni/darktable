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

#include "gui/app/albums/albums_names.h"
#include "gui/app/importer/importer_names.h"

#include <string.h>

char *dt_app_album_folder(const char *tag)
{
  if(!g_str_has_prefix(tag, DT_APP_ALBUMS)) return NULL;
  char **parts = g_strsplit(tag + strlen(DT_APP_ALBUMS), "|", -1);
  const guint n = g_strv_length(parts);
  char *folder = NULL;
  if(n > 1)
  {
    g_clear_pointer(&parts[n - 1], g_free);
    folder = g_strjoinv(" / ", parts);
  }
  g_strfreev(parts);
  return folder;
}

const char *dt_app_album_title(const char *tag)
{
  const char *last = strrchr(tag, '|');
  return last ? last + 1 : tag;
}

char *dt_app_album_tag(const char *text,
                       const char *beside,
                       const char **why)
{
  *why = "Donne un nom à l’album.";
  // only with its spaces: "10/12" is a name
  char **parts = g_strsplit(text, " / ", -1);
  const guint n = g_strv_length(parts);
  GString *tag = g_string_new("albums");
  if(n == 1 && beside)
    g_string_truncate(g_string_assign(tag, beside), dt_app_album_title(beside) - beside - 1);
  gboolean ok = n > 0;
  for(guint i = 0; i < n && ok; i++)
  {
    char *clean = g_utf8_normalize(parts[i], -1, G_NORMALIZE_DEFAULT_COMPOSE);
    char *part = clean ? dt_app_import_album_name(clean) : NULL;
    ok = part != NULL;
    if(ok && !(i == 0 && n > 1 && !strcmp(part, DT_APP_ALBUMS_ROOT)))
      g_string_append_printf(tag, "|%s", part);
    g_free(part);
    g_free(clean);
  }
  g_strfreev(parts);
  // at the end of a tag these mean "and all that begins like this" to the
  // rules of a collection
  if(ok && strchr("*%", tag->str[tag->len - 1]))
  {
    ok = FALSE;
    *why = "Le nom d’un album ne peut pas finir par * ou %.";
  }
  char *found = g_string_free(tag, FALSE);
  if(ok) *why = NULL;
  else g_clear_pointer(&found, g_free);
  return found;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
