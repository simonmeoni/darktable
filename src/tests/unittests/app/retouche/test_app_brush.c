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

/* cmocka unit tests for gui/app/retouche/brush.c */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include "gui/app/retouche/brush.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static void _test_size(void **state)
{
  float before = 0.0f;
  for(int s = 1; s <= DT_APP_BRUSH_MAX; s++)
  {
    const float r = dt_app_brush_radius(s);
    assert_true(r > before);
    assert_float_equal(dt_app_brush_size(r), s, 0.01);
    before = r;
  }
  // from a dust of 24 million pixels to an object
  assert_true(dt_app_brush_radius(1) * 4000 < 2.5f);
  assert_true(dt_app_brush_radius(DT_APP_BRUSH_MAX) > 0.09f);
  // a radius made elsewhere may be out of the scale
  assert_float_equal(dt_app_brush_size(0.0f), 1.0f, 0.0);
  assert_float_equal(dt_app_brush_size(3.0f), DT_APP_BRUSH_MAX, 0.0);
}

static void _test_sweep(void **state)
{
  float x, y;
  // 3 screens across, 2 down
  assert_int_equal(dt_app_sweep(0.4f, 0.5f, 0, &x, &y), 6);
  assert_float_equal(x, 0.2f, 1e-5);
  assert_float_equal(y, 0.25f, 1e-5);
  const float expected[6][2] =
    { { 0.2f, 0.25f }, { 0.5f, 0.25f }, { 0.8f, 0.25f }, { 0.8f, 0.75f }, { 0.5f, 0.75f }, { 0.2f, 0.75f } };
  for(int i = 0; i < 12; i++)
  {
    dt_app_sweep(0.4f, 0.5f, i, &x, &y);
    assert_float_equal(x, expected[i % 6][0], 1e-5);
    assert_float_equal(y, expected[i % 6][1], 1e-5);
  }
  // the whole photo at once
  assert_int_equal(dt_app_sweep(1.3f, 1.0f, 0, &x, &y), 1);
  assert_float_equal(x, 0.5f, 1e-5);
}

// every point of the photo is on a screen, whatever its size
static void _test_sweep_misses_nothing(void **state)
{
  for(float w = 0.07f; w < 1.0f; w += 0.061f)
  {
    const float h = 0.7f * w;
    static uint8_t seen[200][200];
    memset(seen, 0, sizeof(seen));
    float x, y;
    const int n = dt_app_sweep(w, h, 0, &x, &y);
    for(int i = 0; i < n; i++)
    {
      dt_app_sweep(w, h, i, &x, &y);
      for(int k = 0; k < 200; k++)
        for(int j = 0; j < 200; j++)
          if(fabsf((j + 0.5f) / 200 - x) <= 0.5f * w + 1e-5f
             && fabsf((k + 0.5f) / 200 - y) <= 0.5f * h + 1e-5f)
            seen[k][j] = 1;
    }
    for(int k = 0; k < 200; k++)
      for(int j = 0; j < 200; j++) assert_int_equal(seen[k][j], 1);
  }
}

#define W 120
#define H 90

static void _test_reveal(void **state)
{
  static uint8_t photo[4 * W * H];
  static float gray[W * H];
  // a slow gradient, a light spot, a dark one
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
    {
      int v = 90 + x / 2;
      if(hypotf(x - 30, y - 40) < 3) v += 40;
      if(hypotf(x - 80, y - 40) < 3) v -= 40;
      memset(photo + 4 * (y * W + x), v, 4);
    }
  dt_app_reveal(photo, 4 * W, W, H, 10, 5, gray);
  assert_true(gray[40 * W + 30] > 0.9f);
  assert_true(gray[40 * W + 80] > 0.9f);
  assert_true(gray[70 * W + 60] < 0.2f);
  assert_true(gray[0] < 0.2f);
  assert_true(gray[H * W - 1] < 0.2f);
  // the threshold hides what is weaker
  dt_app_reveal(photo, 4 * W, W, H, 10, 25, gray);
  const float strong = gray[40 * W + 30];
  dt_app_reveal(photo, 4 * W, W, H, 10, 12, gray);
  assert_true(gray[40 * W + 30] >= strong);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_size),
    cmocka_unit_test(_test_sweep),
    cmocka_unit_test(_test_sweep_misses_nothing),
    cmocka_unit_test(_test_reveal),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
