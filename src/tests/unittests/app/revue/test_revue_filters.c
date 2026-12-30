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
 * cmocka unit tests for gui/app/revue/revue_filters.c, against the plain way to
 * compute the same.
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <cmocka.h>

#include "common/darktable.h"
#include "gui/app/revue/revue_filters.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define MAX_SIZE (97 * 83)

static float _in[MAX_SIZE], _out[MAX_SIZE];

static void _fill(void)
{
  uint32_t seed = 7;
  for(int i = 0; i < MAX_SIZE; i++)
  {
    seed = seed * 1664525u + 1013904223u;
    // few values, so that many are equal
    _in[i] = (float)((seed >> 16) % 50) - 10.0f;
  }
}

static int _by_value(const void *a, const void *b)
{
  const float x = *(const float *)a, y = *(const float *)b;
  return (x > y) - (x < y);
}

static int _window(const int w, const int h, const int x, const int y, const int r, float *values)
{
  int n = 0;
  for(int j = y - r; j <= y + r; j++)
    for(int i = x - r; i <= x + r; i++)
      values[n++] = _in[w * dt_app_filter_mirror(j, h) + dt_app_filter_mirror(i, w)];
  return n;
}

static const int _sizes[][2] = { { 97, 83 }, { 65, 64 }, { 7, 40 }, { 5, 3 }, { 1, 1 } };

static void _test_mirror(void **state)
{
  assert_int_equal(dt_app_filter_mirror(-1, 5), 0);
  assert_int_equal(dt_app_filter_mirror(-3, 5), 2);
  assert_int_equal(dt_app_filter_mirror(5, 5), 4);
  assert_int_equal(dt_app_filter_mirror(3, 5), 3);
  assert_int_equal(dt_app_filter_mirror(-4, 3), 2);
  assert_int_equal(dt_app_filter_mirror(9, 1), 0);
}

static void _test_mean(void **state)
{
  static float values[41 * 41];
  const int windows[] = { 3, 9, 41 };
  for(int s = 0; s < G_N_ELEMENTS(_sizes); s++)
    for(int k = 0; k < G_N_ELEMENTS(windows); k++)
    {
      const int w = _sizes[s][0], h = _sizes[s][1];
      assert_true(dt_app_filter_mean(_in, _out, w, h, windows[k]));
      for(int y = 0; y < h; y += 3)
        for(int x = 0; x < w; x++)
        {
          const int n = _window(w, h, x, y, windows[k] / 2, values);
          double sum = 0.0;
          for(int i = 0; i < n; i++) sum += values[i];
          assert_true(fabs(_out[w * y + x] - sum / n) < 1e-4);
        }
    }
}

static void _test_median(void **state)
{
  float values[15 * 15];
  const int windows[] = { 1, 5, 9, 11, 15 };
  for(int s = 0; s < G_N_ELEMENTS(_sizes); s++)
    for(int k = 0; k < G_N_ELEMENTS(windows); k++)
    {
      const int w = _sizes[s][0], h = _sizes[s][1];
      assert_true(dt_app_filter_median(_in, _out, w, h, windows[k]));
      for(int y = 0; y < h; y++)
        for(int x = 0; x < w; x++)
        {
          const int n = _window(w, h, x, y, windows[k] / 2, values);
          qsort(values, n, sizeof(float), _by_value);
          assert_true(_out[w * y + x] == values[n / 2]);
        }
    }
}

static void _test_gaussian(void **state)
{
  const int w = 97, h = 83, r = 8;
  const double sigma = 2.0;
  assert_true(dt_app_filter_gaussian(_in, _out, w, h, sigma));
  for(int y = 0; y < h; y += 7)
    for(int x = 0; x < w; x++)
    {
      double sum = 0.0, weights = 0.0;
      for(int j = -r; j <= r; j++)
        for(int i = -r; i <= r; i++)
        {
          const double weight = exp(-(i * i + j * j) / (2.0 * sigma * sigma));
          weights += weight;
          sum += weight * _in[w * dt_app_filter_mirror(y + j, h) + dt_app_filter_mirror(x + i, w)];
        }
      assert_true(fabs(_out[w * y + x] - sum / weights) < 1e-4);
    }
}

static void _test_shrink_and_enlarge(void **state)
{
  const float in[2 * 5] = { 1, 3, 5, 7, 100, 1, 3, 9, 7, 100 };
  float small[2], large[3 * 5];
  dt_app_filter_shrink(in, small, 5, 2, 2);
  assert_true(small[0] == 2.0f && small[1] == 7.0f);
  dt_app_filter_enlarge(small, 2, 1, large, 5, 3, 2);
  for(int y = 0; y < 3; y++)
    for(int x = 0; x < 5; x++) assert_true(large[5 * y + x] == (x < 2 ? 2.0f : 7.0f));
}

static void _test_middle(void **state)
{
  static float values[1000], sorted[1000];
  assert_true(dt_app_filter_middle(values, 0) == 0.0f);
  for(int n = 1; n < 1000; n = n < 12 ? n + 1 : 2 * n)
  {
    memcpy(values, _in + n, sizeof(float) * n);
    memcpy(sorted, values, sizeof(float) * n);
    qsort(sorted, n, sizeof(float), _by_value);
    const float expected = n % 2 ? sorted[n / 2] : 0.5f * (sorted[n / 2 - 1] + sorted[n / 2]);
    assert_true(dt_app_filter_middle(values, n) == expected);
  }
}

int main(int argc, char *argv[])
{
  // more than the processors, and the buffers of dt_alloc_perthread() are too short
  darktable.num_openmp_threads = MIN(4, dt_get_num_procs());
  _fill();
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_mirror),
    cmocka_unit_test(_test_mean),
    cmocka_unit_test(_test_median),
    cmocka_unit_test(_test_gaussian),
    cmocka_unit_test(_test_shrink_and_enlarge),
    cmocka_unit_test(_test_middle),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
