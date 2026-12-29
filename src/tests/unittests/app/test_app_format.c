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

/*
 * cmocka unit tests for gui/app/app_format.c: the numbers of the app's
 * sliders, written and read the French way
 */

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include "gui/app/app_format.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define MINUS "\xe2\x88\x92"

static void _writes(const char *expected, const double v, const int digits,
                    const gboolean sign, const char *unit)
{
  char out[DT_APP_FORMAT_MAX];
  dt_app_format_value(out, sizeof(out), v, digits, sign, unit);
  assert_string_equal(out, expected);
}

static void _test_write(void **state)
{
  _writes("+ 0,25", 0.25, 2, TRUE, NULL);
  _writes(MINUS " 1,50", -1.5, 2, TRUE, NULL);
  _writes("0,00", 0.0, 2, TRUE, NULL);
  _writes("16", 16.0, 0, FALSE, NULL);
  _writes("5500 K", 5500.0, 0, FALSE, "K");
  _writes("+ 12 %", 12.0, 0, TRUE, "%");
  // what is not signed still says when it is negative
  _writes(MINUS " 3", -3.0, 0, FALSE, NULL);
}

static void _test_write_rounds_to_zero_without_sign(void **state)
{
  _writes("0,00", 0.004, 2, TRUE, NULL);
  _writes("0,00", -0.004, 2, TRUE, NULL);
  _writes("0", -0.4, 0, TRUE, NULL);
}

static void _reads(const double expected, const char *text)
{
  double v = 1234.0;
  assert_true(dt_app_parse_value(text, &v));
  assert_float_equal(v, expected, 1e-9);
}

static void _refuses(const char *text)
{
  double v = 1234.0;
  assert_false(dt_app_parse_value(text, &v));
  assert_float_equal(v, 1234.0, 0.0);
}

static void _test_read(void **state)
{
  _reads(0.25, "0,25");
  _reads(0.25, "+ 0.25");
  _reads(-1.5, MINUS " 1,5");
  _reads(-1.5, "-1,5");
  _reads(-2.0, "\xe2\x80\x93 2");      // en dash
  _reads(5500.0, "5 500 K");
  _reads(5500.0, "5\xc2\xa0" "500");     // no-break space
  _reads(5500.0, "5\xe2\x80\xaf" "500"); // narrow no-break space
  _reads(12.0, " 12 % ");
  _reads(0.5, ",5");
  _reads(3.0, "3,");
}

static void _test_read_refuses(void **state)
{
  _refuses("");
  _refuses("   ");
  _refuses("abc");
  _refuses("-");
  _refuses(",");
  _refuses("1,2,3");
  _refuses("1-2");
  _refuses("12 K 3");
  _refuses("--1");
}

static void _test_written_values_are_read_back(void **state)
{
  for(int i = -400; i <= 400; i += 5)
  {
    char out[DT_APP_FORMAT_MAX];
    dt_app_format_value(out, sizeof(out), i / 100.0, 2, TRUE, "IL");
    _reads(i / 100.0, out);
  }
}

static void _test_aperture(void **state)
{
  char out[DT_APP_FORMAT_MAX];
  dt_app_format_aperture(out, sizeof(out), 8.0f);
  assert_string_equal(out, "f/8");
  dt_app_format_aperture(out, sizeof(out), 2.8f);
  assert_string_equal(out, "f/2,8");
  dt_app_format_aperture(out, sizeof(out), 9.96f);
  assert_string_equal(out, "f/10");
}

static void _test_snap(void **state)
{
  assert_float_equal(dt_app_snap_value(0.26, -4, 4, 0.05), 0.25, 1e-9);
  assert_float_equal(dt_app_snap_value(-0.98, -4, 4, 0.05), -1.0, 1e-9);
  assert_float_equal(dt_app_snap_value(0.02, -4, 4, 0.05), 0.0, 1e-9);
  assert_float_equal(dt_app_snap_value(9.0, -4, 4, 0.05), 4.0, 1e-9);
  assert_float_equal(dt_app_snap_value(-9.0, -4, 4, 0.05), -4.0, 1e-9);
  assert_float_equal(dt_app_snap_value(3.7, 0, 10, 0), 3.7, 1e-9);
  // a limit that is not a multiple of the step can still be reached
  assert_float_equal(dt_app_snap_value(7.0, 0, 7, 2), 7.0, 1e-9);
}

static void _test_names(void **state)
{
  // in this order
  static const char *const names[] =
    { "", "007", "07", "7", "8", "IMG_9.CR2", "IMG_10.CR2", "a", "a1", "a1b2", "a1b10", "a02", "a2", "a10",
      "a99999999999999999999998", "a99999999999999999999999", "b", "\303\251t\303\251 2",
      "\303\251t\303\251 10" };
  for(int i = 0; i < G_N_ELEMENTS(names); i++)
    for(int j = 0; j < G_N_ELEMENTS(names); j++)
    {
      const int found = dt_app_compare_names(names[i], strlen(names[i]), names[j], strlen(names[j]));
      assert_int_equal((found > 0) - (found < 0), (i > j) - (i < j));
    }
  // the length counts, not a zero at the end
  assert_int_equal(dt_app_compare_names("a12", 2, "a1", 2), 0);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_write),
    cmocka_unit_test(_test_write_rounds_to_zero_without_sign),
    cmocka_unit_test(_test_read),
    cmocka_unit_test(_test_read_refuses),
    cmocka_unit_test(_test_written_values_are_read_back),
    cmocka_unit_test(_test_aperture),
    cmocka_unit_test(_test_snap),
    cmocka_unit_test(_test_names),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
