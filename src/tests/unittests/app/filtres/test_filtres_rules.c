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
 * cmocka unit tests for gui/app/filtres/filtres_rules.c: which rules the lit
 * buttons make. What the rules find is checked by src/tests/gui/test_lot9_tri.py.
 */

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include <cmocka.h>

#include "common/collection.h"
#include "gui/app/filtres/filtres_rules.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static int _count(const dt_app_filters_t *f)
{
  dt_app_filter_rule_t rules[DT_APP_FILTER_RULES];
  dt_app_filters_rules(f, rules);
  int n = 0;
  for(int i = 0; i < DT_APP_FILTER_RULES; i++) n += rules[i].text[0] != '\0';
  return n;
}

static void _test_none(void **state)
{
  const dt_app_filters_t f = { 0 };
  assert_false(dt_app_filters_any(&f));
  assert_int_equal(_count(&f), 0);
}

static void _test_stars(void **state)
{
  dt_app_filters_t f = { 0 };
  dt_app_filter_rule_t rules[DT_APP_FILTER_RULES];
  dt_app_filters_star(&f, 3);
  assert_true(dt_app_filters_any(&f));
  dt_app_filters_rules(&f, rules);
  assert_string_equal(rules[0].text, ">=3");
  assert_int_equal(rules[0].property, DT_COLLECTION_PROP_RATING_RANGE);
  dt_app_filters_star(&f, 5);
  assert_int_equal(f.stars, 5);
  dt_app_filters_star(&f, 5);
  assert_int_equal(f.stars, 0);
}

static void _test_exclusive(void **state)
{
  dt_app_filters_t f = { 0 };
  dt_app_filters_star(&f, 2);
  dt_app_filters_toggle(&f, DT_APP_FILTER_KEPT);
  assert_int_equal(_count(&f), 2);
  dt_app_filters_toggle(&f, DT_APP_FILTER_REJECTED);
  assert_false(f.on[DT_APP_FILTER_KEPT]);
  assert_int_equal(f.stars, 0);
  dt_app_filters_star(&f, 1);
  assert_false(f.on[DT_APP_FILTER_REJECTED]);
  dt_app_filters_toggle(&f, DT_APP_FILTER_RAW);
  dt_app_filters_toggle(&f, DT_APP_FILTER_SCAN);
  assert_false(f.on[DT_APP_FILTER_RAW]);
  dt_app_filters_toggle(&f, DT_APP_FILTER_RAW);
  assert_false(f.on[DT_APP_FILTER_SCAN]);
  dt_app_filters_toggle(&f, DT_APP_FILTER_CHANGED);
  assert_int_equal(_count(&f), 3);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_none), cmocka_unit_test(_test_stars), cmocka_unit_test(_test_exclusive),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
