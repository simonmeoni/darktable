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
#include <string.h>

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

static void _test_a_cheek_is_no_doubt(void **state)
{
  // the soft edge of a round shape, each channel with its own shading: no other
  // place has it, yet it heals
  _plain(0.0f, 0.01f);
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
    {
      const float shade = 1.0f / (1.0f + expf((hypotf(x - 100, y - 80) - 40.0f) / 4.0f));
      for(int c = 0; c < 3; c++)
        _rgb[3 * (y * W + x) + c] += 0.75f - 0.1f * c - (0.25f + 0.05f * c) * shade;
    }
  for(int i = 0; i < 8; i++)
  {
    dt_app_source_t s;
    assert_int_equal(_find(100 + 40 * cosf(0.785f * i), 80 + 40 * sinf(0.785f * i), 8, &s, 1), 1);
    assert_false(s.doubt);
  }
}

// waves: long across, short down
static void _waves(const float light, const float height)
{
  static float from[W * H], to[W * H];
  for(int k = 0; k < W * H; k++) from[k] = _noise();
  for(int pass = 0; pass < 44; pass++)
  {
    for(int y = 0; y < H; y++)
      for(int x = 0; x < W; x++)
        to[y * W + x] = pass < 4
          ? 0.5f * from[y * W + x] + 0.25f * (from[(y ? y - 1 : y) * W + x] + from[(y < H - 1 ? y + 1 : y) * W + x])
          : (from[y * W + (x ? x - 1 : x)] + from[y * W + x] + from[y * W + (x < W - 1 ? x + 1 : x)]) / 3.0f;
    memcpy(from, to, sizeof(from));
  }
  float square = 0.0f;
  for(int k = 0; k < W * H; k++) square += from[k] * from[k] / (W * H);
  _plain(0.0f, 0.0f);
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
      _set(x, y, fminf(1.0f, fmaxf(0.05f, light + height * from[y * W + x] / sqrtf(square))));
}

static float _light_of(const float seen)
{
  return powf(seen, 2.2f);
}

static void _test_not_below_black(void **state)
{
  // a hair on lit water. In linear light, where darktable heals, a dark wave
  // plus the difference at the edge may be less than nothing: a black spot
  int below = 0;
  for(int i = 0; i < 12; i++)
  {
    _waves(0.5f, 0.23f);
    float points[2 * 9];
    for(int k = 0; k < 9; k++)
    {
      points[2 * k] = 40 + 15 * k;
      points[2 * k + 1] = 60 + 5 * k;
    }
    dt_app_source_t s;
    assert_int_equal(dt_app_source_find(&_map, points, 9, 3, FALSE, &s, 1), 1);
    const int dx = s.dx, dy = s.dy;
    for(int x = 44; x < 156; x += 2)
    {
      // the difference at both sides of that place of the hair
      const int y = 60 + (x - 40) / 3;
      float edge = 0.0f;
      for(int side = -4; side <= 4; side += 8)
        edge += 0.5f * (_light_of(_rgb[3 * ((y + side) * W + x)])
                        - _light_of(_rgb[3 * ((y + side + dy) * W + x + dx)]));
      if(_light_of(_rgb[3 * ((y + dy) * W + x + dx)]) + edge < -0.01f) below++;
    }
  }
  // 84 of the 672 when only what is seen was compared
  assert_true(below <= 60);
}

static float _line[2 * 32];
static int _length;

static gboolean _fit(const float x, const float y, const float margin, const float *done,
                     const int count, float *radius, float *soft)
{
  _length = 1;
  _line[0] = x;
  _line[1] = y;
  const gboolean better =
    dt_app_source_fit(&_map, _line, &_length, 32, margin, done, count, radius, soft);
  assert_true(_line[0] == x && _line[1] == y);
  return better;
}

static float _from_line(const float x, const float y)
{
  float least = hypotf(x - _line[0], y - _line[1]);
  for(int i = 1; i < _length; i++)
    for(float t = 0.0f; t <= 1.0f; t += 0.02f)
      least = fminf(least, hypotf(x - _line[2 * i - 2] - t * (_line[2 * i] - _line[2 * i - 2]),
                                  y - _line[2 * i - 1] - t * (_line[2 * i + 1] - _line[2 * i - 1])));
  return least;
}

static gboolean _is_in(const float x, const float y, const float r, const float radius)
{
  return _from_line(x, y) + r <= radius;
}

static gboolean _is_out(const float x, const float y, const float r, const float edge)
{
  return _from_line(x, y) - r >= edge;
}

// what the heal copies from must not be on a spot: wholly in, or wholly out
static void _fits(const float gap, const float light, const float dust)
{
  _plain(light, 0.01f);
  _spot(100, 80, 7, dust);
  _spot(100 + gap, 80, 7, dust);
  float radius = 22.5f, soft = 0.35f;
  _fit(100, 80, 4.0f, NULL, 0, &radius, &soft);
  const float edge = radius * (1.0f + soft);
  assert_true(radius >= 7.0f && radius <= 1.31f * 22.5f);
  assert_true(_is_out(100 + gap, 80, 7, edge) || _is_in(100 + gap, 80, 7, radius));
}

static void _test_close_dusts(void **state)
{
  for(float gap = 16.0f; gap < 60.0f; gap += 1.0f)
  {
    _fits(gap, 0.08f, 1.0f);
    _fits(gap, 0.55f, 1.0f);
    _fits(gap, 0.7f, 0.1f);
  }
}

// on clean ground, a dust that would be under the edge
static void _test_a_dust_on_the_edge(void **state)
{
  for(int dark = 0; dark < 2; dark++)
    for(float gap = 14.0f; gap < 60.0f; gap += 1.0f)
    {
      _plain(dark ? 0.5f : 0.08f, 0.01f);
      _spot(100 + gap, 80, 7, dark ? -0.45f : 0.8f);
      float radius = 22.5f, soft = 0.35f;
      _fit(100, 80, 4.0f, NULL, 0, &radius, &soft);
      const float edge = radius * (1.0f + soft);
      assert_true(radius >= 7.0f && radius <= 1.36f * 22.5f);
      assert_true(_is_out(100 + gap, 80, 7, edge) || _is_in(100 + gap, 80, 7, radius));
    }
}

// a white one and a black one
static void _test_a_pair_of_both_kinds(void **state)
{
  for(int dark = 0; dark < 2; dark++)
    for(float gap = 18.0f; gap < 60.0f; gap += 1.0f)
    {
      _plain(0.5f, 0.01f);
      _spot(100, 80, 7, dark ? -0.45f : 0.45f);
      _spot(100 + gap, 80, 7, dark ? 0.45f : -0.45f);
      float radius = 22.5f, soft = 0.35f;
      _fit(100, 80, 4.0f, NULL, 0, &radius, &soft);
      const float edge = radius * (1.0f + soft);
      assert_true(_is_out(100 + gap, 80, 7, edge) || _is_in(100 + gap, 80, 7, radius));
    }
}

// the ground between two dusts may be the strongest spot near the click
static void _test_not_the_ground_between(void **state)
{
  for(float gap = 15.0f; gap < 24.0f; gap += 1.0f)
    for(int side = -1; side < 2; side += 2)
    {
      _plain(0.5f, 0.02f);
      _spot(100, 80, 5, 0.94f);
      _spot(100 + side * gap, 80, 5, 1.0f);
      float radius = 11.5f, soft = 0.35f;
      _fit(100 + side, 80, 3.0f, NULL, 0, &radius, &soft);
      assert_true(_is_in(100, 80, 5, radius));
      const float x = 100 + side * gap;
      assert_true(_is_out(x, 80, 4, radius * (1.0f + soft)) || (gap < 17.5f && _is_in(x, 80, 5, radius)));
    }
}

// too near for a clean ground between them: along a line to the other one, but
// only if that one is corrected
static void _test_around_a_corrected_one(void **state)
{
  for(float gap = 15.0f; gap < 20.0f; gap += 1.0f)
  {
    _plain(0.08f, 0.01f);
    _spot(100, 80, 5, 1.0f);
    _spot(100 + gap, 80, 5, 1.0f);
    const float done[3] = { 100 + gap, 80, 9.0f };
    float radius = 15.0f, soft = 0.35f;
    _fit(100, 80, 5.0f, done, 1, &radius, &soft);
    assert_true(_length == 2 && _line[2] == done[0] && _line[3] == done[1]);
    assert_true(radius >= 9.0f && radius <= 1.31f * 15.0f && radius * (1.0f + soft) <= 1.36f * 15.0f);
    // a third one, that nobody clicked
    _spot(100, 80 + 30, 5, 1.0f);
    radius = 15.0f;
    soft = 0.35f;
    _fit(100, 80, 5.0f, done, 1, &radius, &soft);
    assert_true(_is_out(100, 110, 5, radius * (1.0f + soft)));
  }
}

// the correction of the other one was removed: that dust is wanted again
static void _test_a_dust_that_must_stay(void **state)
{
  for(float gap = 17.0f; gap < 34.0f; gap += 1.0f)
  {
    _plain(0.08f, 0.01f);
    _spot(100, 80, 4, 0.8f);
    _spot(100 + gap, 80, 4, 0.8f);
    const float left[3] = { 100 + gap, 80, -12.0f };
    float radius = 18.0f, soft = 0.35f;
    _fit(100, 80, 2.0f, left, 1, &radius, &soft);
    assert_int_equal(_length, 1);
    assert_true(radius >= 4.0f && _is_out(100 + gap, 80, 4, radius * (1.0f + soft)));
  }
}

// hardly apart on a small photo, and under the ring: both go
static void _test_a_dust_under_the_ring(void **state)
{
  for(int kind = 0; kind < 2; kind++)
    for(float gap = 15.0f; gap < 22.0f; gap += 1.0f)
      for(float a = 0.0f; a < 6.0f; a += 1.0f)
      {
        const float x = 100 + gap * cosf(a), y = 80 + gap * sinf(a);
        _plain(kind ? 0.6f : 0.08f, 0.01f);
        _spot(100, 80, 7, kind ? -0.5f : 1.0f);
        _spot(x, y, 7, kind ? -0.5f : 1.0f);
        float radius = 18.0f, soft = 0.35f;
        _fit(100, 80, 6.0f, NULL, 0, &radius, &soft);
        assert_true(_is_in(100, 80, 7, radius));
        assert_true(_is_in(x, y, 7, radius)
                    || (gap > 18.5f && _is_out(x, y, 7, radius * (1.0f + soft))));
        assert_true(radius * (1.0f + soft) <= 1.36f * 18.0f);
      }
}

// a dust that a stroke touches goes with it, at its end or beside it. The others
// are left
static void _test_a_dust_beside_a_stroke(void **state)
{
  for(int end = 0; end < 2; end++)
    for(float away = 14.0f; away < 45.0f; away += 1.0f)
    {
      const float x = end ? 130 + away : 95, y = end ? 80 : 80 - away;
      _plain(0.08f, 0.01f);
      for(int i = 50; i < 131; i++)
        for(int j = 78; j < 83; j++) _set(i, j, 0.9f);
      _spot(x, y, 7, 0.9f);
      float line[2 * 64], radius = 12.0f, soft = 0.35f;
      int count = 9;
      for(int i = 0; i < count; i++)
      {
        line[2 * i] = 50 + 10 * i;
        line[2 * i + 1] = 80;
      }
      dt_app_source_fit(&_map, line, &count, 64, 3.0f, NULL, 0, &radius, &soft);
      memcpy(_line, line, sizeof(float) * 2 * count);
      _length = count;
      assert_true(radius >= 9.0f && radius * (1.0f + soft) <= 1.36f * 12.0f);
      if(away < 18.0f)
        assert_true(_is_in(x, y, 7, radius));
      else if(away > 20.0f)
        assert_true(_is_out(x, y, 7, radius * (1.0f + soft)));
    }
}

static void _test_the_spot_near_a_place(void **state)
{
  float at[2];
  _plain(0.5f, 0.02f);
  assert_false(dt_app_source_spot(&_map, 100, 80, 12.0f, 3.0f, at));
  _spot(100, 80, 4, 0.4f);
  assert_true(dt_app_source_spot(&_map, 102, 81, 12.0f, 3.0f, at));
  assert_true(hypotf(at[0] - 100, at[1] - 80) <= 4.0f);
  assert_false(dt_app_source_spot(&_map, 112, 80, 12.0f, 3.0f, at));
}

// a click never takes a dust that is out of the ring it shows
static void _test_leaves_the_others(void **state)
{
  for(int kind = 0; kind < 3; kind++)
    for(float gap = 23.0f; gap < 60.0f; gap += 1.0f)
    {
      const float light = kind ? 0.5f : 0.08f;
      _plain(light, 0.01f);
      if(kind < 2) _spot(100, 80, 7, 1.0f);
      _spot(100 + gap, 80, 7, 1.0f);
      float radius = 22.5f, soft = 0.35f;
      _fit(100, 80, 4.0f, NULL, 0, &radius, &soft);
      assert_true(radius <= 1.31f * 22.5f);
      assert_true(radius * (1.0f + soft) <= MAX(22.5f, gap));
    }
}

static void _test_a_dust_larger_than_the_brush(void **state)
{
  _plain(0.1f, 0.01f);
  _spot(100, 80, 24, 1.0f);
  float radius = 22.5f, soft = 0.35f;
  assert_true(_fit(100, 80, 3.0f, NULL, 0, &radius, &soft));
  assert_true(radius >= 24.0f && radius < 40.0f);
}

// alone, on nothing, on an edge, beside the photo: the area is the one asked for
static void _test_as_asked(void **state)
{
  float radius = 22.5f, soft = 0.35f;
  _plain(0.1f, 0.02f);
  assert_false(_fit(100, 80, 4.0f, NULL, 0, &radius, &soft));
  _spot(100, 80, 7, 1.0f);
  assert_false(_fit(100, 80, 4.0f, NULL, 0, &radius, &soft));
  _plain(0.1f, 0.01f);
  for(int y = 80; y < H; y++)
    for(int x = 0; x < W; x++) _set(x, y, 0.7f);
  assert_false(_fit(100, 80, 4.0f, NULL, 0, &radius, &soft));
  for(int k = 0; k < W * H; k++) _state[k] = DT_APP_SOURCE_OUTSIDE;
  assert_false(_fit(100, 80, 4.0f, NULL, 0, &radius, &soft));
  assert_true(radius == 22.5f && soft == 0.35f);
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
    cmocka_unit_test(_test_a_cheek_is_no_doubt),
    cmocka_unit_test(_test_not_below_black),
    cmocka_unit_test(_test_close_dusts),
    cmocka_unit_test(_test_a_dust_on_the_edge),
    cmocka_unit_test(_test_a_pair_of_both_kinds),
    cmocka_unit_test(_test_not_the_ground_between),
    cmocka_unit_test(_test_around_a_corrected_one),
    cmocka_unit_test(_test_a_dust_under_the_ring),
    cmocka_unit_test(_test_a_dust_that_must_stay),
    cmocka_unit_test(_test_a_dust_beside_a_stroke),
    cmocka_unit_test(_test_the_spot_near_a_place),
    cmocka_unit_test(_test_leaves_the_others),
    cmocka_unit_test(_test_a_dust_larger_than_the_brush),
    cmocka_unit_test(_test_as_asked),
    cmocka_unit_test(_test_nothing),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
