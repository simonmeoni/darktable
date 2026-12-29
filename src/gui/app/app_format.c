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

#include "gui/app/app_format.h"

#include <math.h>
#include <string.h>

#define MINUS_SIGN 0x2212

void dt_app_format_value(char *out,
                         const size_t size,
                         const double value,
                         const int digits,
                         const gboolean signed_value,
                         const char *unit)
{
  char format[8], number[G_ASCII_DTOSTR_BUF_SIZE];
  g_snprintf(format, sizeof(format), "%%.%df", CLAMP(digits, 0, 9));
  // the locale's own separator must not come in here
  g_ascii_formatd(number, sizeof(number), format, fabs(value));

  // what is shown as zero has no sign, whatever is left behind the decimals
  const gboolean zero = strspn(number, "0.") == strlen(number);
  const char *sign = zero ? "" : value < 0.0 ? "\xe2\x88\x92 " : signed_value ? "+ " : "";

  g_strdelimit(number, ".", ',');
  g_snprintf(out, size, "%s%s%s%s", sign, number, unit ? " " : "", unit ? unit : "");
}

void dt_app_format_aperture(char *out,
                            const size_t size,
                            const double aperture)
{
  const long tenths = lround(aperture * 10.0);
  char number[DT_APP_FORMAT_MAX];
  dt_app_format_value(number, sizeof(number), tenths / 10.0, tenths % 10 ? 1 : 0, FALSE, NULL);
  g_snprintf(out, size, "f/%s", number);
}

gboolean dt_app_parse_value(const char *text,
                            double *value)
{
  if(!text || !g_utf8_validate(text, -1, NULL)) return FALSE;

  char number[DT_APP_FORMAT_MAX];
  int n = 0;
  gboolean sign = FALSE, digit = FALSE, separator = FALSE, unit = FALSE;

  for(const char *p = text; *p; p = g_utf8_next_char(p))
  {
    const gunichar c = g_utf8_get_char(p);
    if(g_unichar_isspace(c)) continue;
    if(n > (int)sizeof(number) - 3) return FALSE;

    const gboolean minus = c == '-' || c == MINUS_SIGN || c == 0x2013;
    if(unit)
    {
      if(g_unichar_isdigit(c) || minus || c == '+') return FALSE;
    }
    else if(c >= '0' && c <= '9')
    {
      number[n++] = c;
      digit = TRUE;
    }
    else if(c == ',' || c == '.')
    {
      if(separator) return FALSE;
      if(!digit) number[n++] = '0';
      number[n++] = '.';
      separator = TRUE;
    }
    else if(minus || c == '+')
    {
      if(sign || digit || separator) return FALSE;
      if(minus) number[n++] = '-';
      sign = TRUE;
    }
    else if(digit)
      unit = TRUE;
    else
      return FALSE;
  }

  if(!digit) return FALSE;
  number[n] = '\0';
  *value = g_ascii_strtod(number, NULL);
  return TRUE;
}

double dt_app_snap_value(const double value,
                         const double min,
                         const double max,
                         const double step)
{
  const double snapped = step > 0.0 ? round(value / step) * step : value;
  // the limits also stand when they are not multiples of the step
  return value >= max || snapped > max ? max
    : value <= min || snapped < min ? min : snapped;
}

int dt_app_compare_names(const char *a,
                         const int length_a,
                         const char *b,
                         const int length_b)
{
  int i = 0, j = 0;
  while(i < length_a && j < length_b)
  {
    if(g_ascii_isdigit(a[i]) && g_ascii_isdigit(b[j]))
    {
      while(i < length_a && a[i] == '0') i++;
      while(j < length_b && b[j] == '0') j++;
      int digits_a = 0, digits_b = 0;
      while(i + digits_a < length_a && g_ascii_isdigit(a[i + digits_a])) digits_a++;
      while(j + digits_b < length_b && g_ascii_isdigit(b[j + digits_b])) digits_b++;
      // the longer one is the bigger one, whatever it is made of
      if(digits_a != digits_b) return digits_a - digits_b;
      const int digits = memcmp(a + i, b + j, digits_a);
      if(digits) return digits;
      i += digits_a;
      j += digits_b;
    }
    else if(a[i] != b[j])
      return (guchar)a[i] - (guchar)b[j];
    else
    {
      i++;
      j++;
    }
  }
  if(i < length_a || j < length_b) return (i < length_a) - (j < length_b);
  // 007 and 7: two names all the same
  const int same = memcmp(a, b, MIN(length_a, length_b));
  return same ? same : length_a - length_b;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
