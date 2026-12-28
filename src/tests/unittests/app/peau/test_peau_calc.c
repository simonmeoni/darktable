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

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <cmocka.h>

#include "gui/app/peau/peau_calc.h"

#include <math.h>

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define COUNT (DT_APP_ATROUS_CHANNELS * DT_APP_ATROUS_BANDS)

static void _defaults(float x[COUNT], float y[COUNT])
{
  for(int k = 0; k < COUNT; k++)
  {
    x[k] = (k % DT_APP_ATROUS_BANDS) / (DT_APP_ATROUS_BANDS - 1.0f);
    y[k] = k / DT_APP_ATROUS_BANDS < 3 ? 0.5f : 0.0f;
  }
}

static void _test_back(void **state)
{
  static const double sides[] = { 900.0, 3000.0, 6000.0, 12000.0 };
  for(int s = 0; s < G_N_ELEMENTS(sides); s++)
    for(int smooth = 0; smooth <= 100; smooth += 10)
      for(int size = 5; size <= 100; size += 5)
        for(int texture = 0; texture <= 100; texture += 5)
        {
          float x[COUNT], y[COUNT];
          _defaults(x, y);
          const double v[] = { MAX(smooth, 1), size, texture };
          double again[3];
          dt_app_skin_to_curves(v, sides[s], x, y);
          for(int k = 1; k < DT_APP_ATROUS_BANDS; k++) assert_true(x[k] > x[k - 1]);
          assert_true(dt_app_skin_from_curves(x, y, sides[s], again));
          for(int i = 0; i < 3; i++) assert_true(fabs(v[i] - again[i]) < 0.5);
        }
}

static void _test_elsewhere(void **state)
{
  float x[COUNT], y[COUNT];
  double v[3] = { 50.0, 40.0, 75.0 };
  _defaults(x, y);
  dt_app_skin_to_curves(v, 6000.0, x, y);
  y[0] = 0.9f;
  assert_false(dt_app_skin_from_curves(x, y, 6000.0, v));
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_back),
    cmocka_unit_test(_test_elsewhere),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
