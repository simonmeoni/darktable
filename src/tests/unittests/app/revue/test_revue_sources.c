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
 * cmocka unit tests for gui/app/revue/revue_sources.c: where many corrections
 * at once are copied from, and what the picture looks like on screen.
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
#include "gui/app/revue/revue_sources.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define W 700
#define H 500
#define N 120

static uint8_t _rgb[3 * W * H];

static double _uniform(void)
{
  static uint64_t seed = 42;
  seed = seed * 6364136223846793005ull + 1442695040888963407ull;
  return ((seed >> 33) + 0.5) / 2147483648.0;
}

static void _new_picture(const float (*spots)[2], const int count)
{
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
    {
      double v = 90.0 + 50.0 * x / W + 14.0 * (_uniform() + _uniform() - 1.0);
      for(int i = 0; i < count; i++)
        if(hypot(x - spots[i][0], y - spots[i][1]) <= 3.0) v = 230.0;
      for(int c = 0; c < 3; c++) _rgb[3 * (W * y + x) + c] = CLAMP(v, 0.0, 255.0);
    }
}

static float _edge(const dt_app_patch_t *p)
{
  return p->radius * (1.0f + p->soft);
}

// crowded: the nearest place is often another defect
static void _test_no_source_on_another(void **state)
{
  static float spots[N][2];
  dt_app_patch_t patches[N], others[3];
  float line[] = { 200, 100, 260, 110, 330, 100 };
  for(int i = 0; i < N; i++)
  {
    spots[i][0] = 12 + 24 * (i % 12) + 6 * _uniform();
    spots[i][1] = 130 + 30 * (i / 12) + 6 * _uniform();
    patches[i] = (dt_app_patch_t){ .count = 1, .points = spots[i], .radius = 4.5f, .soft = 0.3f };
  }
  float corners[2][2] = { { 340, 250 }, { 3, 300 } };
  others[0] = (dt_app_patch_t){ .count = 3, .points = line, .radius = 4.0f, .soft = 0.3f };
  for(int i = 0; i < 2; i++)
    others[1 + i] = (dt_app_patch_t){ .count = 1, .points = corners[i], .radius = 6.0f, .soft = 0.3f };
  _new_picture(spots, N);
  assert_true(dt_app_patches_find(_rgb, W, H, patches, N, others, 3, NULL));
  for(int i = 0; i < N; i++)
  {
    const dt_app_patch_t *p = patches + i;
    assert_true(p->placed);
    const float x = p->source[0], y = p->source[1], own = _edge(p);
    assert_true(x >= own - 1.0f && y >= own - 1.0f && x <= W - own && y <= H - own);
    for(int k = 0; k < N; k++) assert_true(hypotf(x - spots[k][0], y - spots[k][1]) > own + _edge(patches + k) - 1.5f);
    for(int k = 0; k < 2; k++)
      assert_true(hypotf(x - corners[k][0], y - corners[k][1]) > own + _edge(others + 1 + k) - 1.5f);
    assert_true(hypotf(x - 260.0f, y - 110.0f) > own + _edge(others) - 1.5f);
    // the spot is wholly in it
    assert_true(p->radius >= 3.0f);
  }
}

// what a rotation put around the photo is not the photo
static void _test_inside_the_original(void **state)
{
  float at[2] = { 110, 250 };
  // only what is at the right of x = 100 is
  dt_app_patch_t p = { .count = 1, .points = at, .radius = 5.0f, .soft = 0.3f,
                       .origin = { -100.0f / W, 0.0f }, .right = { 1.0f / W, 0.0f }, .down = { 0.0f, 1.0f / H } };
  _new_picture((const float(*)[2])at, 1);
  assert_true(dt_app_patches_find(_rgb, W, H, &p, 1, NULL, 0, NULL));
  assert_true(p.placed);
  assert_true(p.source[0] - _edge(&p) >= 99.0f);
}

// a line goes with all of its length
// so a photo that is looked at twice is corrected the same way
static void _test_always_the_same(void **state)
{
  enum { FEW = 12 };
  float spots[FEW][2];
  for(int i = 0; i < FEW; i++)
  {
    spots[i][0] = 60 + 90 * (i % 4) + 7 * (i % 3);
    spots[i][1] = 60 + 90 * (i / 4) + 5 * (i % 5);
  }
  _new_picture((const float (*)[2])spots, FEW);
  dt_app_patch_t first[FEW], again[FEW];
  for(int run = 0; run < 40; run++)
  {
    dt_app_patch_t *patches = run ? again : first;
    // what malloc() gives is not twice the same
    void *hole = g_malloc(1 + 7919 * run);
    memset(hole, 37 * run, 1 + 7919 * run);
    g_free(hole);
    memset(patches, 0, sizeof(first));
    for(int i = 0; i < FEW; i++)
      patches[i] = (dt_app_patch_t){ .count = 1, .points = spots[i], .radius = 7.0f, .soft = 0.3f };
    assert_true(dt_app_patches_find(_rgb, W, H, patches, FEW, NULL, 0, NULL));
    if(run) assert_memory_equal(first, again, sizeof(first));
  }
}

static void _test_line(void **state)
{
  float at[] = { 300, 60, 304, 200, 300, 420 }, spot[2] = { 318, 300 };
  dt_app_patch_t p = { .count = 3, .points = at, .radius = 3.0f, .soft = 0.3f };
  const dt_app_patch_t other = { .count = 1, .points = spot, .radius = 6.0f, .soft = 0.3f };
  _new_picture((const float(*)[2])spot, 1);
  assert_true(dt_app_patches_find(_rgb, W, H, &p, 1, &other, 1, NULL));
  assert_true(p.placed && p.radius == 3.0f);
  const float dx = p.source[0] - at[0], dy = p.source[1] - at[1];
  assert_true(at[1] + dy >= 0.0f && at[5] + dy < H && hypotf(dx, dy) > 7.0f);
  for(int i = 0; i <= 100; i++)
  {
    const float t = i / 50.0f, *q = at + (t < 1.0f ? 0 : 2), f = t < 1.0f ? t : t - 1.0f;
    const float x = q[0] + f * (q[2] - q[0]) + dx, y = q[1] + f * (q[3] - q[1]) + dy;
    assert_true(hypotf(x - spot[0], y - spot[1]) > _edge(&p) + _edge(&other) - 2.5f);
  }
}

static void _test_nowhere(void **state)
{
  float at[2] = { 20, 20 }, all[2] = { 20, 20 };
  dt_app_patch_t p = { .count = 1, .points = at, .radius = 4.0f, .soft = 0.3f };
  const dt_app_patch_t other = { .count = 1, .points = all, .radius = 2000.0f };
  _new_picture((const float(*)[2])at, 1);
  assert_true(dt_app_patches_find(_rgb, W, H, &p, 1, &other, 1, NULL));
  assert_false(p.placed);
}

static gboolean _never(gpointer data, const float done)
{
  return FALSE;
}

static void _test_stop(void **state)
{
  float at[2] = { 200, 200 };
  dt_app_patch_t p = { .count = 1, .points = at, .radius = 4.0f, .soft = 0.3f };
  const dt_app_search_watch_t watch = { _never, NULL };
  assert_false(dt_app_patches_find(_rgb, W, H, &p, 1, NULL, 0, &watch));
}

// before: the dust. After: the ground, and nothing else changed
static void _test_draw(void **state)
{
  float at[2] = { 200, 200 };
  dt_app_patch_t p = { .count = 1, .points = at, .radius = 5.0f, .soft = 0.3f };
  _new_picture((const float(*)[2])at, 1);
  assert_true(dt_app_patches_find(_rgb, W, H, &p, 1, NULL, 0, NULL));
  uint8_t look[3][256];
  for(int i = 0; i < 256; i++) look[0][i] = look[1][i] = look[2][i] = 255 - i;
  static uint32_t before[80 * 80], after[80 * 80];
  dt_app_patch_draw(_rgb, W, H, &p, (const uint8_t(*)[256])look, 80, before, after);
  const int middle = 80 * 40 + 40;
  assert_true((before[middle] & 255) < 40);
  assert_true((after[middle] & 255) > 110 && (after[middle] & 255) < 180);
  assert_int_equal(before[0], after[0]);
}

static void _test_look(void **state)
{
  _new_picture(NULL, 0);
  const int count = 2500;
  float *at = malloc(sizeof(float) * 2 * count), *seen = malloc(sizeof(float) * 3 * count);
  for(int way = 0; way < 2; way++)
  {
    for(int i = 0; i < count; i++)
    {
      const int x = 5 + i % 50 * 13, y = 5 + i / 50 * 9;
      at[2 * i] = x;
      at[2 * i + 1] = y;
      for(int c = 0; c < 3; c++)
      {
        const float v = _rgb[3 * (W * y + x) + c];
        seen[3 * i + c] = way ? 255.0f - 1.2f * v : 20.0f + (1.0f + 0.1f * c) * v;
      }
    }
    uint8_t look[3][256];
    assert_int_equal(dt_app_look_find(_rgb, W, H, at, seen, count, 1, look), way);
    for(int c = 0; c < 3; c++)
      for(int v = 95; v < 135; v++)
        assert_true(abs(look[c][v] - (int)(way ? 255.0f - 1.2f * v : 20.0f + (1.0f + 0.1f * c) * v)) <= 3);
  }
  free(at);
  free(seen);
}

int main(int argc, char *argv[])
{
  darktable.num_openmp_threads = 2;
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_no_source_on_another),
    cmocka_unit_test(_test_inside_the_original),
    cmocka_unit_test(_test_always_the_same),
    cmocka_unit_test(_test_line),
    cmocka_unit_test(_test_nowhere),
    cmocka_unit_test(_test_stop),
    cmocka_unit_test(_test_draw),
    cmocka_unit_test(_test_look),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
