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
 * cmocka unit tests for the search of defects of gui/app/revue: the pictures of
 * app/essai-poussieres/tests/ and what is expected there, plus what the app
 * needs: lines along the hairs, stop, progress.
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
#include "gui/app/revue/revue_calc.h"
#include "gui/app/revue/revue_filters.h"
#include "gui/app/revue/revue_search.h"
#include "gui/app/revue/revue_stroke.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

// each picture begins again with the same: a test does not depend on the others
static uint64_t _seed;

static double _uniform(void)
{
  _seed = _seed * 6364136223846793005ull + 1442695040888963407ull;
  return ((_seed >> 33) + 0.5) / 2147483648.0;
}

static double _normal(void)
{
  return sqrt(-2.0 * log(_uniform())) * cos(2.0 * G_PI * _uniform());
}

/* ---- sky ---- */

#define SW 1200
#define SH 800

static float _sky[SW * SH];

static void _new_sky(const double noise)
{
  _seed = 42;
  for(int y = 0; y < SH; y++)
    for(int x = 0; x < SW; x++)
      _sky[SW * y + x] = (0.35 + 0.2 * y / SH + 0.05 * x / SW) * (1.0 + noise * _normal());
}

static void _add_dust(const double cx, const double cy, const double radius, const double loss)
{
  const double edge = MAX(radius * 0.25, 0.7);
  for(int y = 0; y < SH; y++)
    for(int x = 0; x < SW; x++)
      _sky[SW * y + x] *= 1.0 - loss / (1.0 + exp(CLAMP((hypot(x - cx, y - cy) - radius) / edge, -50.0, 50.0)));
}

static void _add_bird(const double x, const double y, const double span)
{
  const double e = span / 2.0;
  for(double t = -1.0; t <= 1.0; t += 0.5 / span)
  {
    const double cx = x + t * e, cy = y - fabs(t) * e * 0.6;
    const double r = MAX(1.0, e * 0.18 * (1.2 - fabs(t)));
    for(int j = cy - r; j <= cy + r + 1; j++)
      for(int i = cx - r; i <= cx + r + 1; i++)
        if(hypot(i - cx, j - cy) <= r) _sky[SW * j + i] = 0.03f;
  }
}

static dt_app_defects_t *_search_sky(void)
{
  dt_app_defects_t *d = dt_app_search_sensor(_sky, SW, SH, SW, NULL);
  assert_non_null(d);
  return d;
}

static int _usual(const dt_app_defects_t *d)
{
  return dt_app_defects_above(d, dt_app_search_sensor_threshold(0.5f));
}

static const dt_app_defect_t *_at(const dt_app_defects_t *d, const int count, const float x,
                                  const float y, const float far)
{
  const dt_app_defect_t *found = NULL;
  for(int i = 0; i < count; i++)
  {
    if(hypotf(d->list[i].x - x, d->list[i].y - y) > far) continue;
    assert_null(found);
    found = d->list + i;
  }
  return found;
}

static void _test_dust_of_each_size(void **state)
{
  const float sizes[] = { 2, 4, 8, 14 };
  for(int i = 0; i < 4; i++)
  {
    _new_sky(0.01);
    _add_dust(500, 300, sizes[i], 0.12);
    dt_app_defects_t *d = _search_sky();
    const dt_app_defect_t *one = _at(d, _usual(d), 500, 300, MAX(3.0f, sizes[i] / 2.0f));
    assert_non_null(one);
    assert_true(one->radius >= sizes[i] / 2.0f && one->radius <= sizes[i] * 2.2f);
    assert_true(one->contrast < 0.0f && one->count == 1);
    assert_true(one->cover >= one->radius * 0.9f && one->cover <= one->radius * 1.6f);
    dt_app_defects_free(d);
  }
}

static void _test_dust_places(void **state)
{
  const int places[][2] = { { 100, 100 }, { 900, 150 }, { 400, 600 }, { 1100, 700 }, { 650, 350 } };
  _new_sky(0.01);
  for(int i = 0; i < 5; i++) _add_dust(places[i][0], places[i][1], 6, 0.1);
  dt_app_defects_t *d = _search_sky();
  assert_int_equal(_usual(d), 5);
  for(int i = 0; i < 5; i++) assert_non_null(_at(d, 5, places[i][0], places[i][1], 3));
  dt_app_defects_free(d);
}

// the picture of a photo turned a quarter gives the same
static void _test_dust_of_a_turned_photo(void **state)
{
  _new_sky(0.01);
  _add_dust(200, 500, 5, 0.05);
  _add_dust(700, 300, 9, 0.03);
  dt_app_defects_t *a = _search_sky();
  float *turned = malloc(sizeof(_sky));
  for(int y = 0; y < SH; y++)
    for(int x = 0; x < SW; x++) turned[(size_t)SH * x + y] = _sky[SW * y + x];
  dt_app_defects_t *b = dt_app_search_sensor(turned, SH, SW, SW, NULL);
  assert_int_equal(_usual(a), _usual(b));
  assert_true(_usual(a) >= 2);
  for(int i = 0; i < _usual(a); i++)
  {
    const dt_app_defect_t *same = _at(b, _usual(b), a->list[i].y, a->list[i].x, 0.5f);
    assert_non_null(same);
    assert_true(fabsf(same->score - a->list[i].score) < 0.02f);
  }
  dt_app_defects_free(a);
  dt_app_defects_free(b);
  free(turned);
}

static void _test_not_dust(void **state)
{
  _new_sky(0.03);
  dt_app_defects_t *d = _search_sky();
  assert_int_equal(_usual(d), 0);
  dt_app_defects_free(d);

  _new_sky(0.01);
  _add_bird(300, 300, 40);
  _add_bird(800, 500, 24);
  _add_dust(500, 300, 6, -0.15);
  d = _search_sky();
  assert_int_equal(_usual(d), 0);
  dt_app_defects_free(d);
}

static void _test_dust_scores(void **state)
{
  _new_sky(0.01);
  _add_dust(300, 400, 6, 0.04);
  _add_dust(900, 400, 6, 0.15);
  dt_app_defects_t *d = _search_sky();
  const dt_app_defect_t *weak = _at(d, _usual(d), 300, 400, 3), *strong = _at(d, _usual(d), 900, 400, 3);
  assert_true(weak && strong);
  assert_true(weak->score < strong->score && strong->score <= 1.0f);
  for(int i = 1; i < d->count; i++) assert_true(d->list[i].score <= d->list[i - 1].score);
  dt_app_defects_free(d);
}

/* ---- skin ---- */

static float _skin[3 * SW * SH];

// loss: of the light, in each color
static void _add_spot(const double cx, const double cy, const double radius, const double red,
                      const double green, const double blue)
{
  const double loss[3] = { red, green, blue };
  for(int y = 0; y < SH; y++)
    for(int x = 0; x < SW; x++)
      for(int c = 0; c < 3; c++)
        _skin[3 * (SW * y + x) + c]
          *= 1.0 - loss[c] / (1.0 + exp(CLAMP((hypot(x - cx, y - cy) - radius) * 4.0 / radius, -50.0, 50.0)));
}

static void _test_skin(void **state)
{
  const double tone[3] = { 0.55, 0.32, 0.22 };
  _new_sky(0.01);
  for(int i = 0; i < SW * SH; i++)
    for(int c = 0; c < 3; c++) _skin[3 * i + c] = _sky[i] * 2.0 * tone[c];
  _add_spot(300, 300, 7, 0.02, 0.22, 0.2);
  _add_spot(700, 400, 5, 0.03, 0.16, 0.15);
  _add_spot(900, 200, 6, 0.3, 0.45, 0.5); // brown
  dt_app_defects_t *d = dt_app_search_skin(_skin, SW, SH, SW, NULL);
  assert_non_null(d);
  const int count = dt_app_defects_above(d, dt_app_search_skin_threshold(0.5f));
  const dt_app_defect_t *a = _at(d, count, 300, 300, 3), *b = _at(d, count, 700, 400, 3);
  const dt_app_defect_t *mole = _at(d, count, 900, 200, 3);
  assert_true(a && b && mole);
  assert_true(a->sure && b->sure);
  assert_false(mole->sure);
  assert_true(dt_app_search_skin_threshold(0.5f) < dt_app_search_sensor_threshold(0.5f));
  dt_app_defects_free(d);
}

/* ---- film ---- */

#define FW 1000
#define FH 700

static float _film[FW * FH], _grains[FW * FH];
static uint8_t _rgb[3 * FW * FH], _hair[FW * FH];

static void _new_film(const double grain)
{
  _seed = 42;
  for(int i = 0; i < FW * FH; i++) _grains[i] = _normal();
  dt_app_filter_gaussian(_grains, _grains, FW, FH, 0.8);
  double sum = 0.0;
  for(int i = 0; i < FW * FH; i++) sum += _grains[i] * _grains[i];
  const double spread = sqrt(sum / (FW * FH));
  for(int y = 0; y < FH; y++)
    for(int x = 0; x < FW; x++)
      _film[FW * y + x] = 90.0 + 60.0 * x / FW + 20.0 * y / FH + _grains[FW * y + x] / spread * grain;
  memset(_hair, 0, sizeof(_hair));
}

static void _add_speck(const double cx, const double cy, const double radius, const double gap)
{
  for(int y = 0; y < FH; y++)
    for(int x = 0; x < FW; x++)
      if(hypot(x - cx, y - cy) <= radius) _film[FW * y + x] += gap;
}

static void _add_hair(const double x0, const double y0, const int length, const double angle,
                      const double curve, const double width)
{
  double a = angle, x = x0, y = y0;
  for(int n = 0; n < 2 * length; n++)
  {
    x += cos(a) / 2.0;
    y += sin(a) / 2.0;
    a += curve / 2.0;
    const int cx = rint(x), cy = rint(y);
    for(int j = -3; j < 4; j++)
      for(int i = -3; i < 4; i++)
        if(hypot(i, j) <= width / 2.0) _hair[FW * (cy + j) + cx + i] = 1;
  }
}

static void _draw_hair(const double gap)
{
  for(int i = 0; i < FW * FH; i++)
    if(_hair[i]) _film[i] += gap;
}

static dt_app_defects_t *_search_film(const dt_app_search_watch_t *watch)
{
  for(int i = 0; i < FW * FH; i++)
    _rgb[3 * i] = _rgb[3 * i + 1] = _rgb[3 * i + 2] = CLAMP(_film[i], 0.0f, 255.0f);
  return dt_app_search_scan_tiled(_rgb, FW, FH, 12000000, watch);
}

static int _shown(const dt_app_defects_t *d, const float sensitivity)
{
  assert_non_null(d);
  return dt_app_defects_above(d, dt_app_search_scan_threshold(sensitivity));
}

static int _around(const dt_app_defects_t *d, const int count, const float x, const float y)
{
  int n = 0;
  for(int i = 0; i < count; i++)
  {
    const int *box = d->list[i].box;
    n += box[0] - 3 <= x && x <= box[2] + 3 && box[1] - 3 <= y && y <= box[3] + 3;
  }
  return n;
}

static void _test_speck(void **state)
{
  const double sizes[] = { 1.5, 3, 6 }, gaps[] = { 70, -60 };
  for(int i = 0; i < 3; i++)
    for(int k = 0; k < 2; k++)
    {
      _new_film(5);
      _add_speck(400, 300, sizes[i], gaps[k]);
      dt_app_defects_t *d = _search_film(NULL);
      const int count = _shown(d, 0.5f);
      assert_int_equal(_around(d, count, 400, 300), 1);
      for(int n = 0; n < count; n++)
      {
        if(hypotf(d->list[n].x - 400, d->list[n].y - 300) > 3.0f) continue;
        assert_int_equal(d->list[n].count, 1);
        assert_true(d->list[n].contrast * gaps[k] > 0.0);
        assert_true(d->list[n].cover >= sizes[i] - 0.5 && d->list[n].cover <= sizes[i] + 5.0);
      }
      dt_app_defects_free(d);
    }
}

// how far a point is from the line of the defect
static float _to_line(const dt_app_defect_t *d, const float x, const float y)
{
  float least = 1e9f;
  for(int i = 0; i + 1 < d->count; i++)
  {
    const float *a = d->points + 2 * i, *b = a + 2;
    const float dx = b[0] - a[0], dy = b[1] - a[1], l = dx * dx + dy * dy;
    const float t = l > 0.0f ? CLAMP(((x - a[0]) * dx + (y - a[1]) * dy) / l, 0.0f, 1.0f) : 0.0f;
    least = MIN(least, hypotf(x - a[0] - t * dx, y - a[1] - t * dy));
  }
  return least;
}

static void _check_line(const dt_app_defect_t *d, const float cover_max)
{
  assert_true(d->count > 1);
  assert_true(d->cover <= cover_max);
  for(int y = 0; y < FH; y++)
    for(int x = 0; x < FW; x++)
      if(_hair[FW * y + x]) assert_true(_to_line(d, x, y) <= d->cover + 1.5f);
  // and it goes nowhere else, but a little beyond the ends
  for(int i = 0; i < d->count; i++)
  {
    gboolean on = FALSE;
    const int px = rintf(d->points[2 * i]), py = rintf(d->points[2 * i + 1]);
    for(int y = py - 6; y <= py + 6 && !on; y++)
      for(int x = px - 6; x <= px + 6 && !on; x++)
        on = x >= 0 && y >= 0 && x < FW && y < FH && _hair[FW * y + x];
    assert_true(on);
  }
}

static void _test_hair(void **state)
{
  for(int k = 0; k < 2; k++)
  {
    _new_film(5);
    _add_hair(300, 200, 160, 0.4, 0.01, 2.5);
    _draw_hair(k ? -50 : 50);
    dt_app_defects_t *d = _search_film(NULL);
    assert_int_equal(_shown(d, 0.5f), 1);
    assert_true(k ? d->list[0].contrast < 0.0f : d->list[0].contrast > 0.0f);
    _check_line(d->list, 5.0f);
    dt_app_defects_free(d);
  }
}

// all of it stays along the line: a branch, and a hair that closes on itself
// a large picture is worked on in tiles: nothing shows it
static void _test_tiles(void **state)
{
  _new_film(4.0);
  for(int i = 0; i < 12; i++) _add_speck(60 + 77 * i, 35 + 53 * i, 1.5 + i % 4, i % 3 ? 70 : -60);
  // longer than a tile, and a wide one
  for(int y = 60; y < 640; y++)
    for(int x = 520; x < 522; x++) _film[FW * y + x + y / 9] += 40;
  dt_app_defects_t *a = _search_film(NULL);
  assert_true(a->count > 10);
  const size_t sizes[] = { FW * 120, FW * 240, FW * 360 };
  for(int n = 0; n < G_N_ELEMENTS(sizes); n++)
  {
    dt_app_defects_t *b = dt_app_search_scan_tiled(_rgb, FW, FH, sizes[n], NULL);
    assert_non_null(b);
    assert_int_equal(a->count, b->count);
    for(int i = 0; i < a->count; i++)
    {
      const dt_app_defect_t *d = a->list + i, *e = b->list + i;
      assert_true(fabsf(d->score - e->score) < 1e-4f);
      assert_true(d->x == e->x && d->y == e->y && d->count == e->count && d->cover == e->cover);
      assert_memory_equal(d->box, e->box, sizeof(d->box));
    }
    dt_app_defects_free(b);
  }
  dt_app_defects_free(a);
}

static void _test_hairs_that_are_not_simple(void **state)
{
  _new_film(4);
  _add_hair(300, 200, 160, 0.3, 0.0, 2.5);
  _add_hair(376, 224, 70, 1.6, 0.0, 2.5);
  _draw_hair(70);
  dt_app_defects_t *d = _search_film(NULL);
  assert_int_equal(_shown(d, 0.5f), 1);
  _check_line(d->list, 6.0f);
  dt_app_defects_free(d);

  _new_film(4);
  _add_hair(300, 200, 240, 0.3, 2.0 * G_PI / 220.0, 2.5);
  _draw_hair(70);
  d = _search_film(NULL);
  // not as sure of a ring
  assert_non_null(d);
  int longest = 0;
  for(int i = 1; i < d->count; i++)
    if(d->list[i].length > d->list[longest].length) longest = i;
  assert_true(d->count > 0);
  _check_line(d->list + longest, 6.0f);
  dt_app_defects_free(d);
}

static void _test_scratch(void **state)
{
  for(int k = 0; k < 2; k++)
  {
    _new_film(5);
    for(int y = 50; y < 650; y++)
      for(int x = 520; x < 522; x++) _film[FW * y + x] += k ? -35 : 35;
    dt_app_defects_t *d = _search_film(NULL);
    const int count = _shown(d, 0.5f);
    assert_true(count > 0);
    int covered = 0;
    for(int i = 0; i < count; i++)
    {
      assert_true(d->list[i].count > 1 && d->list[i].cover < 6.0f);
      covered += d->list[i].box[3] - d->list[i].box[1];
    }
    assert_true(covered >= 480);
    dt_app_defects_free(d);
  }
}

static void _test_not_defects(void **state)
{
  const double grains[] = { 2, 6, 12 };
  for(int i = 0; i < 3; i++)
  {
    _new_film(grains[i]);
    dt_app_defects_t *d = _search_film(NULL);
    assert_true(_shown(d, 0.5f) <= 1);
    dt_app_defects_free(d);
  }
  _new_film(5);
  for(int y = 200; y < 500; y++)
    for(int x = 300; x < 700; x++) _film[FW * y + x] -= 60;
  dt_app_defects_t *d = _search_film(NULL);
  assert_int_equal(_shown(d, 0.5f), 0);
  dt_app_defects_free(d);
}

static void _test_sensitivity(void **state)
{
  const double gaps[] = { 18, 24, 30, 45, 80 };
  _new_film(5);
  for(int i = 0; i < 5; i++) _add_speck(150 + 150 * i, 350, 3, gaps[i]);
  dt_app_defects_t *d = _search_film(NULL);
  const int few = _shown(d, 0.1f), usual = _shown(d, 0.5f), many = _shown(d, 0.9f);
  assert_true(few <= usual && usual <= many && few < many);
  assert_int_equal(_shown(d, 1.0f), d->count);
  dt_app_defects_free(d);
  // those of the measured version
  assert_true(fabsf(dt_app_search_scan_threshold(0.5f) - 0.45f) < 1e-5f);
  assert_true(fabsf(dt_app_search_sensor_threshold(0.5f) - 0.15f) < 1e-5f);
}

typedef struct _watched_t
{
  int calls, stop;
  float last;
} _watched_t;

static gboolean _step(gpointer data, const float done)
{
  _watched_t *w = data;
  assert_true(done >= w->last && done <= 1.0f);
  w->last = done;
  return ++w->calls != w->stop;
}

static void _test_watch(void **state)
{
  _new_film(5);
  _new_sky(0.01);
  _add_speck(400, 300, 3, 70);
  _add_dust(500, 300, 6, 0.1);
  for(int sky = 0; sky < 2; sky++)
  {
    _watched_t w = { 0 };
    const dt_app_search_watch_t watch = { _step, &w };
    dt_app_defects_t *d = sky ? dt_app_search_sensor(_sky, SW, SH, SW, &watch) : _search_film(&watch);
    assert_non_null(d);
    dt_app_defects_free(d);
    const int calls = w.calls;
    assert_true(calls >= 8);
    for(int stop = 1; stop <= calls; stop += 4)
    {
      w = (_watched_t){ .stop = stop };
      d = sky ? dt_app_search_sensor(_sky, SW, SH, SW, &watch) : _search_film(&watch);
      assert_null(d);
      assert_int_equal(w.calls, stop);
    }
  }
}

static void _test_small_pictures(void **state)
{
  for(int i = 0; i < 3 * FW * FH; i++) _rgb[i] = i * 37;
  for(int i = 0; i < SW * SH; i++) _sky[i] = 0.5f;
  const int sizes[][2] = { { 1, 1 }, { 7, 200 }, { 8, 8 }, { 9, 31 }, { 200, 9 } };
  for(int i = 0; i < G_N_ELEMENTS(sizes); i++)
  {
    dt_app_defects_free(dt_app_search_scan(_rgb, sizes[i][0], sizes[i][1], NULL));
    dt_app_defects_t *d = dt_app_search_sensor(_sky, sizes[i][0], sizes[i][1], sizes[i][0], NULL);
    assert_non_null(d);
    assert_int_equal(d->count, 0);
    dt_app_defects_free(d);
  }
  assert_int_equal(dt_app_defects_above(NULL, 0.5f), 0);
}

// one, two, and three pixels in a corner
static void _test_strokes_of_a_few_pixels(void **state)
{
  const int pixels[] = { 5, 5, 6, 5, 6, 6 };
  for(int count = 1; count <= 3; count++)
  {
    float *points = NULL, reach = -1.0f;
    assert_true(dt_app_stroke_trace(pixels, count, &points, &reach) >= 2);
    assert_true(reach >= 0.0f && reach < 1.5f);
    g_free(points);
  }
}

// larger than the ground the search looks at: only seen in the picture made
// smaller, and once
static void _test_large(void **state)
{
  _new_film(6.0);
  const int places[3][3] = { { 200, 150, 2 }, { 420, 300, 6 }, { 640, 200, 9 } };
  for(int i = 0; i < 3; i++) _add_speck(places[i][0], places[i][1], places[i][2], 90.0);
  dt_app_defects_free(_search_film(NULL));
  dt_app_defects_t *d = dt_app_search_scan(_rgb, FW, FH, NULL);
  assert_non_null(d);
  const int count = dt_app_defects_above(d, dt_app_search_scan_threshold(0.5f));
  for(int i = 0; i < 3; i++)
  {
    int near = 0;
    for(int k = 0; k < count; k++)
      if(hypotf(d->list[k].x - places[i][0], d->list[k].y - places[i][1]) < places[i][2] + 3)
      {
        near++;
        assert_true(d->list[k].cover >= places[i][2] - 1.0f && d->list[k].cover < 1.8f * places[i][2] + 3.0f);
      }
    assert_int_equal(near, 1);
  }
  dt_app_defects_free(d);
}

int main(int argc, char *argv[])
{
  // more than the processors, and the buffers of dt_alloc_perthread() are too short
  darktable.num_openmp_threads = MIN(4, dt_get_num_procs());
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_dust_of_each_size),
    cmocka_unit_test(_test_dust_places),
    cmocka_unit_test(_test_dust_of_a_turned_photo),
    cmocka_unit_test(_test_not_dust),
    cmocka_unit_test(_test_dust_scores),
    cmocka_unit_test(_test_skin),
    cmocka_unit_test(_test_speck),
    cmocka_unit_test(_test_hair),
    cmocka_unit_test(_test_hairs_that_are_not_simple),
    cmocka_unit_test(_test_tiles),
    cmocka_unit_test(_test_large),
    cmocka_unit_test(_test_scratch),
    cmocka_unit_test(_test_not_defects),
    cmocka_unit_test(_test_sensitivity),
    cmocka_unit_test(_test_watch),
    cmocka_unit_test(_test_small_pictures),
    cmocka_unit_test(_test_strokes_of_a_few_pixels),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
