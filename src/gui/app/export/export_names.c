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

#include "gui/app/export/export_names.h"
#include "gui/app/importer/importer_names.h"

#include <math.h>
#include <string.h>

#define SIDE_MAX 30000.0 // pixels: more is a slip of the finger
#define NAME "{nom}"

// the longest beginning of text that holds in max bytes without cutting a letter
static void _cut(GString *text,
                 const size_t max)
{
  if(text->len <= max) return;
  const char *end = g_utf8_find_prev_char(text->str, text->str + max + 1);
  g_string_truncate(text, end ? end - text->str : 0);
}

// what a disk of a Mac, and most of the others, take as the name of a file.
// NULL when nothing is left
static char *_clean(const char *text)
{
  char *valid = g_utf8_make_valid(text, -1);
  char *name = g_utf8_normalize(valid, -1, G_NORMALIZE_DEFAULT_COMPOSE);
  g_free(valid);
  for(char *c = name; *c; c++)
    if(*c == '/' || *c == ':' || g_ascii_iscntrl(*c)) *c = '-';
  const size_t from = strspn(name, ". ");
  GString *clean = g_string_new(name + from);
  g_free(name);
  _cut(clean, DT_APP_EXPORT_TITLE_MAX);
  while(clean->len && strchr(". ", clean->str[clean->len - 1]))
    g_string_truncate(clean, clean->len - 1);
  char *found = g_string_free(clean, FALSE);
  if(!found[0]) g_clear_pointer(&found, g_free);
  return found;
}

char **dt_app_export_folder_names(const char *const *names,
                                  const int n)
{
  char **found = g_new0(char *, n + 1);
  GHashTable *taken = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
  for(int i = 0; i < n; i++)
  {
    char *base = _clean(names[i]);
    if(!base) base = g_strdup("Album");
    for(int k = 1; !found[i]; k++)
    {
      char *name = k == 1 ? g_strdup(base) : g_strdup_printf("%s (%d)", base, k);
      char *key = g_utf8_casefold(name, -1);
      if(g_hash_table_contains(taken, key))
      {
        g_free(key);
        g_free(name);
      }
      else
      {
        g_hash_table_add(taken, key);
        found[i] = name;
      }
    }
    g_free(base);
  }
  g_hash_table_destroy(taken);
  return found;
}

char *dt_app_export_file_name(const char *pattern,
                              const char *photo,
                              const int rank,
                              const int count)
{
  char *title = g_strdup(photo);
  char *dot = strrchr(title, '.');
  if(dot && dot != title) *dot = '\0';
  char **parts = g_strsplit(pattern, NAME, -1);
  char *text = g_strjoinv(title, parts);
  g_strfreev(parts);
  char *name = _clean(text);
  if(!name) name = _clean(title);
  if(!name) name = g_strdup("Photo");
  g_free(text);
  g_free(title);
  if(rank > 0)
  {
    int digits = 1;
    for(int c = count; c >= 10; c /= 10) digits++;
    char *numbered = g_strdup_printf("%0*d_%s", MAX(digits, 2), rank, name);
    g_free(name);
    name = numbered;
  }
  return name;
}

static int _pixels(const double cm,
                   const int dpi)
{
  return (int)round(cm * dpi / 2.54);
}

int dt_app_export_border(const dt_app_export_size_t *size)
{
  if(size->unit != DT_APP_EXPORT_CM) return 0;
  // half of the paper at least is for the photo
  const double most = fmin(size->width, size->height) / 4.0;
  return _pixels(CLAMP(size->border, 0.0, most), size->dpi);
}

// the numbers of a text, with a comma or a point. How many, max + 1 at most
static int _numbers(const char *text,
                    double *numbers,
                    const int max)
{
  int n = 0;
  while(*text && n <= max)
  {
    if(!g_ascii_isdigit(*text))
    {
      text++;
      continue;
    }
    double value = 0.0, unit = 1.0;
    for(; g_ascii_isdigit(*text); text++) value = 10.0 * value + (*text - '0');
    if((*text == ',' || *text == '.') && g_ascii_isdigit(text[1]))
      for(text++; g_ascii_isdigit(*text); text++) value += (*text - '0') * (unit /= 10.0);
    if(n < max) numbers[n] = value;
    n++;
  }
  return n;
}

gboolean dt_app_export_size_parse(const char *text,
                                  dt_app_export_size_t *size)
{
  double v[3] = { 0.0, 0.0, 300.0 };
  const int n = _numbers(text, v, 3);
  dt_app_export_size_t found = *size;
  if(n == 1)
  {
    if(strstr(text, "cm") || v[0] < 16.0 || v[0] > SIDE_MAX) return FALSE;
    found.unit = DT_APP_EXPORT_PIXELS;
    found.pixels = v[0];
  }
  else if(n == 2 || n == 3)
  {
    if(strstr(text, "px") || v[0] < 1.0 || v[1] < 1.0 || v[2] < 30.0 || v[2] > 2400.0
       || fmax(v[0], v[1]) * v[2] / 2.54 > SIDE_MAX)
      return FALSE;
    found.unit = DT_APP_EXPORT_CM;
    found.width = v[0];
    found.height = v[1];
    found.dpi = v[2];
  }
  else
    return FALSE;
  *size = found;
  return TRUE;
}

void dt_app_export_box(const dt_app_export_size_t *size,
                       const gboolean portrait,
                       int *width,
                       int *height)
{
  *width = *height = size->unit == DT_APP_EXPORT_PIXELS ? size->pixels : 0;
  if(size->unit != DT_APP_EXPORT_CM) return;
  const double most = fmax(size->width, size->height), least = fmin(size->width, size->height);
  const int border = 2 * dt_app_export_border(size);
  *width = MAX(_pixels(portrait ? least : most, size->dpi) - border, 1);
  *height = MAX(_pixels(portrait ? most : least, size->dpi) - border, 1);
}

uint64_t dt_app_export_weight(const dt_app_export_size_t *size,
                              const dt_app_export_format_t format,
                              const int width,
                              const int height)
{
  if(width <= 0 || height <= 0) return 0;
  int w = 0, h = 0;
  dt_app_export_box(size, height > width, &w, &h);
  double scale = w && h ? fmin((double)w / width, (double)h / height) : 1.0;
  if(size->unit != DT_APP_EXPORT_CM) scale = fmin(scale, 1.0);
  const int border = 2 * dt_app_export_border(size);
  const double pixels = floor(width * scale + border) * floor(height * scale + border);
  // bytes per pixel: exact for a TIFF, usual for a photo in the others
  static const double each[] = { 6.0, 0.9, 0.35, 1.7 };
  return pixels * each[format];
}

char *dt_app_export_folder_text(const char *path,
                                const char *pictures)
{
  char *text = dt_app_import_folder_text(path, pictures);
  const size_t shown = strlen("Images / ");
  if(g_str_has_prefix(text, "Images / Exports")
     && (!text[strlen("Images / Exports")] || text[strlen("Images / Exports")] == ' '))
    memmove(text, text + shown, strlen(text + shown) + 1);
  return text;
}

const char *dt_app_export_ending(const dt_app_export_format_t format)
{
  static const char *const endings[] = { ".tif", ".jpg", ".jpg", ".png" };
  return endings[format];
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
