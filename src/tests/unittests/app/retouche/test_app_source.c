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
 * cmocka unit tests for gui/app/retouche/source.c: where a correction copies
 * from. The pictures are made here, with noise that is the same at each run.
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include <cmocka.h>

#include "gui/app/retouche/source.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define W 200
#define H 160

static float _rgb[3 * W * H];
static uint8_t _state[W * H];
static dt_app_source_map_t _map = { W, H, _rgb, _state };

static float _noise(void)
{
  static uint32_t seed = 1;
  seed = seed * 1664525u + 1013904223u;
  return (seed >> 8) / 16777216.0f - 0.5f;
}

static void _set(const int x, const int y, const float v)
{
  for(int c = 0; c < 3; c++) _rgb[3 * (y * W + x) + c] = v;
}

static void _add(const int x, const int y, const float v)
{
  for(int c = 0; c < 3; c++) _rgb[3 * (y * W + x) + c] += v;
}

static void _plain(const float light, const float grain)
{
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
    {
      _set(x, y, light + grain * _noise());
      _state[y * W + x] = DT_APP_SOURCE_GOOD;
    }
}

static void _spot(const float cx, const float cy, const float r, const float v)
{
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
      if(hypotf(x - cx, y - cy) <= r) _add(x, y, v);
}

static int _find(const float x, const float y, const float r, dt_app_source_t *s, const int max)
{
  const float point[2] = { x, y };
  return dt_app_source_find(&_map, point, 1, r, FALSE, s, max);
}

static void _test_near_and_apart(void **state)
{
  _plain(0.5f, 0.02f);
  _spot(100, 80, 5, -0.3f);
  dt_app_source_t s;
  assert_int_equal(_find(100, 80, 7, &s, 1), 1);
  const float d = hypotf(s.dx, s.dy);
  // it does not copy a part of the defect, and stays in the neighborhood
  assert_true(d >= 14.0f);
  assert_true(d <= 45.0f);
  assert_false(s.doubt);
}

static void _test_avoids_other_defects(void **state)
{
  // spots everywhere but at the left
  _plain(0.5f, 0.02f);
  _spot(100, 80, 5, -0.3f);
  for(int a = -5; a <= 5; a++)
    for(int d = 18; d < 70; d += 10)
      _spot(100 + d * cosf(a * 0.25f), 80 + d * sinf(a * 0.25f), 3, 0.3f);
  dt_app_source_t s;
  assert_int_equal(_find(100, 80, 7, &s, 1), 1);
  assert_true(s.dx < 0.0f);
  assert_false(s.doubt);
}

static void _test_same_light(void **state)
{
  // half dark, half light: the defect is on the light side, near the edge
  _plain(0.2f, 0.02f);
  for(int y = 0; y < H; y++)
    for(int x = 90; x < W; x++) _add(x, y, 0.5f);
  _spot(103, 80, 5, -0.3f);
  dt_app_source_t s;
  assert_int_equal(_find(103, 80, 7, &s, 1), 1);
  assert_true(103 + s.dx - 7 >= 90);
}

static void _test_same_grain(void **state)
{
  // smooth at the left, grain at the right and in the middle
  _plain(0.5f, 0.0f);
  for(int y = 0; y < H; y++)
    for(int x = 88; x < W; x++) _add(x, y, 0.2f * _noise());
  _spot(100, 80, 5, 0.4f);
  dt_app_source_t s;
  assert_int_equal(_find(100, 80, 7, &s, 1), 1);
  assert_true(100 + s.dx - 7 >= 86);
}

static void _test_a_line_goes_on(void **state)
{
  // a horizon: the source must have it at the same height
  _plain(0.7f, 0.02f);
  for(int y = 80; y < H; y++)
    for(int x = 0; x < W; x++) _add(x, y, -0.4f);
  _spot(100, 80, 6, 0.3f);
  dt_app_source_t s;
  assert_int_equal(_find(100, 80, 8, &s, 1), 1);
  assert_true(fabsf(s.dy) <= 1.0f);
}

static void _test_slanted_line(void **state)
{
  _plain(0.7f, 0.02f);
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
      if(y - 80 > 0.4f * (x - 100)) _add(x, y, -0.4f);
  _spot(100, 80, 6, 0.3f);
  dt_app_source_t s;
  assert_int_equal(_find(100, 80, 8, &s, 1), 1);
  // across the line
  assert_true(fabsf(s.dy - 0.4f * s.dx) / hypotf(1.0f, 0.4f) <= 1.2f);
}

static void _test_stays_in_the_photo(void **state)
{
  _plain(0.5f, 0.02f);
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
      if(x < 95 || y < 75) _state[y * W + x] = DT_APP_SOURCE_OUTSIDE;
  _spot(103, 83, 5, -0.3f);
  dt_app_source_t s;
  assert_int_equal(_find(103, 83, 7, &s, 1), 1);
  assert_true(103 + s.dx - 7 >= 94);
  assert_true(83 + s.dy - 7 >= 74);
}

static void _test_avoids_marked(void **state)
{
  // seen by the caller, not by the eye
  _plain(0.5f, 0.02f);
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
      if(y < 100) _state[y * W + x] = DT_APP_SOURCE_DIRTY;
  dt_app_source_t s;
  assert_int_equal(_find(100, 80, 7, &s, 1), 1);
  assert_true(80 + s.dy - 7 >= 99);
}

static void _test_stroke(void **state)
{
  // a hair, its source beside it and not along it
  _plain(0.5f, 0.02f);
  float points[2 * 9];
  for(int i = 0; i < 9; i++)
  {
    points[2 * i] = 50 + 12 * i;
    points[2 * i + 1] = 80;
    _spot(points[2 * i], 80, 3, 0.3f);
  }
  dt_app_source_t s;
  assert_int_equal(dt_app_source_find(&_map, points, 9, 5, FALSE, &s, 1), 1);
  assert_true(fabsf(s.dy) >= 9.0f);
  assert_true(50 + s.dx - 5 >= -1 && 146 + s.dx + 5 <= W);
  assert_false(s.doubt);
}

static void _test_others_are_elsewhere(void **state)
{
  _plain(0.5f, 0.02f);
  _spot(100, 80, 5, -0.3f);
  dt_app_source_t s[6];
  const int n = _find(100, 80, 7, s, 6);
  assert_int_equal(n, 6);
  for(int i = 0; i < n; i++)
    for(int j = 0; j < i; j++)
    {
      assert_true(s[j].cost <= s[i].cost);
      assert_true(hypotf(s[i].dx - s[j].dx, s[i].dy - s[j].dy) >= 7.0f);
    }
}

static void _test_same_answer_twice(void **state)
{
  _plain(0.5f, 0.05f);
  dt_app_source_t a, b;
  assert_int_equal(_find(60, 60, 6, &a, 1), 1);
  assert_int_equal(_find(60, 60, 6, &b, 1), 1);
  assert_memory_equal(&a, &b, sizeof(a));
}

static void _test_doubt(void **state)
{
  // nothing around looks like the place of the defect
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
    {
      _set(x, y, ((x / 9 + y / 9) & 1 ? 0.9f : 0.1f) + 0.1f * _noise());
      _state[y * W + x] = DT_APP_SOURCE_GOOD;
      if(hypotf(x - 100, y - 80) < 14) _set(x, y, 0.5f + 0.02f * _noise());
    }
  dt_app_source_t s;
  assert_int_equal(_find(100, 80, 7, &s, 1), 1);
  assert_true(s.doubt);
}

static void _test_doubt_of_a_part(void **state)
{
  // the sky with a line of roofs on one side only, that no other place has:
  // most of the seam fits
  _plain(0.7f, 0.01f);
  for(int y = 80; y < 100; y++)
    for(int x = 88; x < 97; x++) _add(x, y, -0.3f);
  _spot(100, 80, 6, 0.2f);
  dt_app_source_t s;
  assert_int_equal(_find(100, 80, 8, &s, 1), 1);
  assert_true(s.doubt);
}

static void _test_slow_light_is_no_doubt(void **state)
{
  // a sky: the light changes across the defect, and heals
  _plain(0.5f, 0.02f);
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++) _add(x, y, 0.001f * y);
  _spot(100, 80, 5, -0.3f);
  dt_app_source_t s;
  assert_int_equal(_find(100, 80, 7, &s, 1), 1);
  assert_false(s.doubt);
}

static void _test_grain_is_no_doubt(void **state)
{
  // a film pushed far: its grain is everywhere
  _plain(0.5f, 0.2f);
  _spot(100, 80, 6, -0.4f);
  dt_app_source_t s;
  assert_int_equal(_find(100, 80, 8, &s, 1), 1);
  assert_false(s.doubt);
}

static void _test_a_blurred_defect_is_no_doubt(void **state)
{
  // a hair on a white sky: seen from far, it fades out of what was painted
  _plain(0.95f, 0.004f);
  float points[2 * 9];
  for(int i = 0; i < 9; i++)
  {
    points[2 * i] = 50 + 12 * i;
    points[2 * i + 1] = 80;
  }
  for(int y = 77; y <= 83; y++)
    for(int x = 50; x <= 146; x++) _add(x, y, y == 77 || y == 83 ? -0.25f : -0.6f);
  dt_app_source_t s;
  assert_int_equal(dt_app_source_find(&_map, points, 9, 2, FALSE, &s, 1), 1);
  assert_false(s.doubt);
}

static void _test_nothing(void **state)
{
  _plain(0.5f, 0.02f);
  dt_app_source_t s;
  // larger than the map
  assert_int_equal(_find(100, 80, 120, &s, 1), 0);
  for(int i = 0; i < W * H; i++) _state[i] = DT_APP_SOURCE_OUTSIDE;
  assert_int_equal(_find(100, 80, 7, &s, 1), 0);
  assert_int_equal(dt_app_source_find(&_map, NULL, 0, 7, FALSE, &s, 1), 0);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_near_and_apart),
    cmocka_unit_test(_test_avoids_other_defects),
    cmocka_unit_test(_test_same_light),
    cmocka_unit_test(_test_same_grain),
    cmocka_unit_test(_test_a_line_goes_on),
    cmocka_unit_test(_test_slanted_line),
    cmocka_unit_test(_test_stays_in_the_photo),
    cmocka_unit_test(_test_avoids_marked),
    cmocka_unit_test(_test_stroke),
    cmocka_unit_test(_test_others_are_elsewhere),
    cmocka_unit_test(_test_same_answer_twice),
    cmocka_unit_test(_test_doubt),
    cmocka_unit_test(_test_doubt_of_a_part),
    cmocka_unit_test(_test_slow_light_is_no_doubt),
    cmocka_unit_test(_test_grain_is_no_doubt),
    cmocka_unit_test(_test_a_blurred_defect_is_no_doubt),
    cmocka_unit_test(_test_nothing),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
