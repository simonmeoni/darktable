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
 * cmocka unit tests for gui/app/reglages/negatif_calc.c: what a scanned
 * negative is made of, and the sliders of its section
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <cmocka.h>

#include "gui/app/reglages/negatif_calc.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

enum { W = 300, H = 200, EDGE = 12, REBATE = 8 };

static const float _orange[3] = { 0.70f, 0.36f, 0.19f };
static const float _clear[3] = { 0.62f, 0.62f, 0.62f };
static const double _color_gamma[3] = { 0.54, 0.62, 0.70 };
static const double _gray_gamma[3] = { 0.62, 0.62, 0.62 };

// a scene of soft patches, 0.004 to 0.85: gray at both ends, colors between
static void _scene(const int x, const int y, const gboolean gray, double p[3])
{
  const double a = (double)x / W, b = (double)y / H;
  const double l = 0.004 * pow(210.0, 0.5 + 0.5 * sin(9.0 * a + 4.0 * b) * cos(7.0 * b - 2.0 * a));
  const double c = gray ? 0.0 : 0.35 * sin(5.0 * a) * sin(6.0 * b) * (l > 0.02 && l < 0.4);
  p[0] = l * (1.0 + c);
  p[1] = l;
  p[2] = l * (1.0 - c);
}

typedef struct _scan_t
{
  const float *base;
  const double *gamma;
  float holder;    // what surrounds the film, below 0 for nothing
  gboolean rebate; // bare film around the picture
  gboolean dust;
  gboolean gray;
  gboolean sky;    // even, as far as the border
  gboolean shadow; // black at the foot of the picture, as light as the bare film
} _scan_t;

static float *_negative(const _scan_t *s)
{
  float *out = calloc((size_t)W * H * 4, sizeof(float));
  srand(4);
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
    {
      const int d = MIN(MIN(x, W - 1 - x), MIN(y, H - 1 - y));
      const int holder = s->holder >= 0.0f ? EDGE : 0;
      const int rebate = holder + (s->rebate ? REBATE : 0);
      double p[3];
      _scene(x, y, s->gray, p);
      if(s->sky && y < H / 2) p[0] = p[1] = p[2] = 0.3;
      if(s->shadow && y > 2 * H / 3) p[0] = p[1] = p[2] = 0.0;
      for(int c = 0; c < 3; c++)
      {
        const double grain = 1.0 + 0.004 * (rand() / (double)RAND_MAX - 0.5);
        out[4 * (y * W + x) + c] = d < holder ? s->holder
                                   : d < rebate
                                     ? s->base[c] * grain
                                     : s->base[c] * grain
                                         * pow(10.0, -s->gamma[c] * log10(1.0 + p[c] / 0.012));
      }
    }
  if(s->dust)
    for(int i = 0; i < 60; i++)
    {
      const int at = 4 * ((rand() % H) * W + rand() % W);
      for(int c = 0; c < 3; c++) out[at + c] = 0.002f;
    }
  return out;
}

static dt_app_negative_doubt_t _look(const _scan_t *s,
                                     const dt_app_negative_ask_t *ask,
                                     dt_app_negative_film_t *film)
{
  const dt_app_negative_ask_t any = { .film = -1 };
  float *scan = _negative(s);
  const dt_app_negative_doubt_t doubt =
    dt_app_negative_analyse(scan, W, H, ask ? ask : &any, film);
  free(scan);
  return doubt;
}

static void _test_base(void **state)
{
  const float holders[] = { -1.0f, 0.0005f, 1.0f };
  for(int color = 0; color < 2; color++)
    for(int h = 0; h < 3; h++)
      for(int dust = 0; dust < 2; dust++)
      {
        const _scan_t s = { .base = color ? _orange : _clear,
                            .gamma = color ? _color_gamma : _gray_gamma,
                            .holder = holders[h],
                            .rebate = TRUE,
                            .dust = dust,
                            .gray = !color };
        dt_app_negative_film_t film;
        assert_int_equal(_look(&s, NULL, &film), DT_APP_NEGATIVE_SURE);
        assert_int_equal(film.color, color);
        assert_int_equal(dt_app_negative_is_likely(DT_APP_NEGATIVE_SURE, &film), color);
        for(int c = 0; c < 3; c++) assert_float_equal(film.base[c] / s.base[c], 1.0, 0.04);
      }
}

// an even sky is not the film, nor its bare edge the light of the scanner
static void _test_even_sky(void **state)
{
  for(int color = 0; color < 2; color++)
  {
    const _scan_t s = { .base = color ? _orange : _clear,
                        .gamma = color ? _color_gamma : _gray_gamma,
                        .holder = 0.0005f,
                        .rebate = TRUE,
                        .gray = !color,
                        .sky = TRUE };
    dt_app_negative_film_t film;
    assert_int_equal(_look(&s, NULL, &film), DT_APP_NEGATIVE_SURE);
    for(int c = 0; c < 3; c++) assert_float_equal(film.base[c] / s.base[c], 1.0, 0.04);
  }
}

// without any bare film the brightest of the picture is close to the base. It is
// a guess, and said to be one: a shadow of the picture is not the edge
static void _test_base_guessed(void **state)
{
  const float holders[] = { -1.0f, 0.0005f, 1.0f };
  for(int h = 0; h < 6; h++)
  {
    const _scan_t s = { .base = _orange,
                        .gamma = _color_gamma,
                        .holder = holders[h % 3],
                        .shadow = h > 2 };
    dt_app_negative_film_t film;
    assert_int_equal(_look(&s, NULL, &film), DT_APP_NEGATIVE_NO_EDGE);
    assert_true(film.color);
    assert_true(dt_app_negative_is_likely(DT_APP_NEGATIVE_NO_EDGE, &film));
    for(int c = 0; c < 3; c++) assert_float_equal(film.base[c] / s.base[c], 0.9, 0.16);
  }
}

// a scan set straight by hand: a rotation adds corners, white or black
static void _test_turned(void **state)
{
  const _scan_t s = { .base = _orange, .gamma = _color_gamma, .holder = 0.0005f, .rebate = TRUE };
  const dt_app_negative_ask_t any = { .film = -1 };
  dt_app_negative_film_t straight, film;
  assert_int_equal(_look(&s, NULL, &straight), DT_APP_NEGATIVE_SURE);
  float *scan = _negative(&s);
  const float corners[] = { 0.0005f, 1.0f };
  for(int i = 0; i < 2; i++)
    for(int degrees = 2; degrees <= 7; degrees += 5)
    {
      const double c = cos(degrees * M_PI / 180.0), t = sin(degrees * M_PI / 180.0);
      const int w = W * c + H * t + 8, h = H * c + W * t + 8;
      float *turned = calloc((size_t)w * h * 4, sizeof(float));
      for(int y = 0; y < h; y++)
        for(int x = 0; x < w; x++)
        {
          const double u = x - 0.5 * w, v = y - 0.5 * h;
          const int a = floor(c * u + t * v + 0.5 * W), b = floor(c * v - t * u + 0.5 * H);
          for(int k = 0; k < 3; k++)
            turned[4 * (y * w + x) + k] = a >= 0 && b >= 0 && a < W && b < H
              ? scan[4 * (b * W + a) + k] : corners[i];
        }
      assert_int_equal(dt_app_negative_analyse(turned, w, h, &any, &film), DT_APP_NEGATIVE_SURE);
      for(int k = 0; k < 3; k++)
      {
        assert_float_equal(film.base[k] / straight.base[k], 1.0, 0.03);
        assert_float_equal(film.slope[k] / straight.slope[k], 1.0, 0.06);
      }
      free(turned);
    }
  free(scan);
}

// gray of the scene comes back gray, in the right order, and neither black nor burnt
static void _test_positive_comes_back(void **state)
{
  for(int color = 0; color < 2; color++)
  {
    const _scan_t s = { .base = color ? _orange : _clear,
                        .gamma = color ? _color_gamma : _gray_gamma,
                        .holder = 0.0005f,
                        .rebate = TRUE,
                        .gray = TRUE };
    dt_app_negative_t n = { 0 };
    const dt_app_negative_ask_t ask = { .film = color };
    assert_int_equal(_look(&s, &ask, &n.film), DT_APP_NEGATIVE_SURE);
    dt_app_negative_params_t p;
    dt_app_negative_encode(&n, &p);
    double before = -1.0;
    for(double l = 0.004; l < 0.85; l *= 1.6)
    {
      float in[3], out[3];
      for(int c = 0; c < 3; c++)
        in[c] = s.base[c] * pow(10.0, -s.gamma[c] * log10(1.0 + l / 0.012));
      dt_app_negative_print(&p, in, out);
      assert_true(out[1] > before);
      before = out[1];
      assert_float_equal(out[0], out[1], 0.03 + 0.12 * out[1]);
      assert_float_equal(out[2], out[1], 0.03 + 0.12 * out[1]);
    }
    assert_true(before > 0.5 && before < 0.95);
  }
}

// a gray film scanned with a tint gives grays, although negadoctor has one base only for it
static void _test_tinted_gray_film(void **state)
{
  const float tinted[3] = { 0.55f, 0.60f, 0.70f };
  const _scan_t s = { .base = tinted, .gamma = _gray_gamma, .rebate = TRUE, .holder = -1.0f, .gray = TRUE };
  dt_app_negative_t n = { 0 }, back;
  assert_int_equal(_look(&s, NULL, &n.film), DT_APP_NEGATIVE_SURE);
  assert_false(n.film.color);
  dt_app_negative_params_t p;
  dt_app_negative_encode(&n, &p);
  assert_int_equal(p.film_stock, 0);
  for(double d = 0.0; d < 1.2; d += 0.2)
  {
    float in[3], out[3];
    for(int c = 0; c < 3; c++) in[c] = tinted[c] * pow(10.0, -d);
    dt_app_negative_print(&p, in, out);
    assert_float_equal(out[0], out[1], 0.02);
    assert_float_equal(out[2], out[1], 0.02);
  }
  assert_true(dt_app_negative_decode(&p, &back));
  for(int c = 0; c < 3; c++) assert_float_equal(back.film.base[c], n.film.base[c], 1e-3);
}

static void _test_ask(void **state)
{
  const _scan_t s = { .base = _orange, .gamma = _color_gamma, .holder = 1.0f, .rebate = TRUE };
  dt_app_negative_film_t film;
  const float base[3] = { 0.8f, 0.4f, 0.2f }, balance[3] = { 1.5f, 1.2f, 0.9f };
  const dt_app_negative_ask_t ask = { .film = 1, .base = base, .balance = balance };
  assert_int_equal(_look(&s, &ask, &film), DT_APP_NEGATIVE_SURE);
  for(int c = 0; c < 3; c++) assert_float_equal(film.base[c], base[c], 1e-6);
  assert_float_equal(film.slope[0] / film.slope[1], 1.25, 1e-3);
  assert_float_equal(film.slope[2] / film.slope[1], 0.75, 1e-3);
  const dt_app_negative_ask_t gray = { .film = 0 };
  _look(&s, &gray, &film);
  assert_false(film.color);
}

static void _test_doubts(void **state)
{
  dt_app_negative_film_t film;
  const dt_app_negative_ask_t any = { .film = -1 };
  float *scan = calloc((size_t)W * H * 4, sizeof(float));
  assert_int_equal(dt_app_negative_analyse(scan, W, H, &any, &film), DT_APP_NEGATIVE_EMPTY);
  for(int i = 0; i < W * H * 4; i++) scan[i] = 0.4f;
  assert_int_equal(dt_app_negative_analyse(scan, W, H, &any, &film), DT_APP_NEGATIVE_EMPTY);
  scan[8] = NAN;
  assert_int_equal(dt_app_negative_analyse(scan, W, H, &any, &film), DT_APP_NEGATIVE_EMPTY);
  assert_int_equal(dt_app_negative_analyse(scan, 0, 0, &any, &film), DT_APP_NEGATIVE_EMPTY);
  // an ordinary photo in color
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
    {
      double p[3];
      _scene(x, y, FALSE, p);
      for(int c = 0; c < 3; c++) scan[4 * (y * W + x) + c] = p[c];
    }
  assert_int_equal(dt_app_negative_analyse(scan, W, H, &any, &film), DT_APP_NEGATIVE_POSITIVE);
  assert_false(dt_app_negative_is_likely(DT_APP_NEGATIVE_POSITIVE, &film));
  // the same under a warm light: as orange as a film, not its contrasts
  const float warm[3] = { 0.60f, 0.35f, 0.21f };
  for(int i = 0; i < W * H * 4; i++)
    if(i % 4 < 3) scan[i] *= warm[i % 4];
  assert_false(dt_app_negative_is_likely(dt_app_negative_analyse(scan, W, H, &any, &film), &film));
  free(scan);
}

static void _start(dt_app_negative_t *n)
{
  *n = (dt_app_negative_t){ .film = { .color = TRUE,
                                      .base = { 0.70f, 0.36f, 0.19f },
                                      .slope = { 1.5f, 1.3f, 1.1f },
                                      .foot = { 0.037f, 0.037f, 0.037f } } };
}

static void _test_round_trip(void **state)
{
  for(int k = 0; k < DT_APP_NEGATIVE_SLIDERS; k++)
    for(int i = -10; i <= 10; i++)
    {
      dt_app_negative_t n, back;
      _start(&n);
      n.muted = 5;
      n.v[DT_APP_NEGATIVE_CONTRAST] = 20.0;
      n.v[DT_APP_NEGATIVE_BLACKS] = -30.0;
      n.v[k] = i * (k == DT_APP_NEGATIVE_EXPOSURE ? 0.2 : 10.0);
      dt_app_negative_params_t p, q;
      dt_app_negative_encode(&n, &p);
      assert_true(dt_app_negative_decode(&p, &back));
      for(int j = 0; j < DT_APP_NEGATIVE_SLIDERS; j++) assert_float_equal(back.v[j], n.v[j], 1e-6);
      assert_int_equal(back.muted, 5);
      for(int c = 0; c < 3; c++)
      {
        assert_float_equal(back.film.base[c], n.film.base[c], 1e-5);
        assert_float_equal(back.film.slope[c], n.film.slope[c], 1e-4);
        assert_float_equal(back.film.foot[c], n.film.foot[c], 1e-5);
      }
      // writing again what was read changes nothing that shows
      dt_app_negative_encode(&back, &q);
      for(int c = 0; c < 3; c++) assert_float_equal(p.wb_high[c], q.wb_high[c], 1e-4);
      assert_float_equal(p.D_max, q.D_max, 1e-4);
    }
}

static void _test_right_way_round(void **state)
{
  const float mid[3] = { 0.70f * 0.35f, 0.36f * 0.30f, 0.19f * 0.25f };
  const float light[3] = { 0.70f * 0.10f, 0.36f * 0.07f, 0.19f * 0.05f };
  const float dark[3] = { 0.70f * 0.85f, 0.36f * 0.83f, 0.19f * 0.80f };
  float a[3], b[3];
  dt_app_negative_t n;
  dt_app_negative_params_t p;
#define PRINT(slider, value, in, out)                                                              \
  _start(&n);                                                                                      \
  n.v[slider] = value;                                                                             \
  dt_app_negative_encode(&n, &p);                                                                  \
  dt_app_negative_print(&p, in, out);
  PRINT(DT_APP_NEGATIVE_EXPOSURE, 0.0, mid, a);
  PRINT(DT_APP_NEGATIVE_EXPOSURE, 1.0, mid, b);
  assert_float_equal(b[1] / a[1], 2.0, 0.01);
  PRINT(DT_APP_NEGATIVE_TEMPERATURE, 50.0, mid, b);
  assert_true(b[0] > a[0] * 1.05 && b[2] < a[2] * 0.95);
  PRINT(DT_APP_NEGATIVE_TINT, 50.0, mid, b); // towards magenta
  assert_true(b[1] < a[1] * 0.95 && b[0] > a[0] && b[2] > a[2]);
  PRINT(DT_APP_NEGATIVE_BLACKS, 0.0, dark, a);
  PRINT(DT_APP_NEGATIVE_BLACKS, 50.0, dark, b);
  assert_true(b[1] > a[1]);
  PRINT(DT_APP_NEGATIVE_HIGHLIGHTS, 0.0, light, a);
  PRINT(DT_APP_NEGATIVE_HIGHLIGHTS, -60.0, light, b);
  assert_true(b[1] < a[1]);
  PRINT(DT_APP_NEGATIVE_CONTRAST, 50.0, light, b);
  assert_true(b[1] > a[1]);
  PRINT(DT_APP_NEGATIVE_CONTRAST, 0.0, dark, a);
  PRINT(DT_APP_NEGATIVE_CONTRAST, 50.0, dark, b);
  assert_true(b[1] < a[1]);
  // neither temperature nor tint colors the black of the film
  PRINT(DT_APP_NEGATIVE_TEMPERATURE, 100.0, _orange, b);
  assert_true(b[0] < 1e-4 && b[1] < 1e-4 && b[2] < 1e-4);
}

static void _test_gray(void **state)
{
  dt_app_negative_t n;
  _start(&n);
  const float in[3] = { 0.70f * 0.33f, 0.36f * 0.30f, 0.19f * 0.31f };
  double t, i;
  assert_true(dt_app_negative_gray(&n, in, &t, &i));
  n.v[DT_APP_NEGATIVE_TEMPERATURE] = t;
  n.v[DT_APP_NEGATIVE_TINT] = i;
  dt_app_negative_params_t p;
  float out[3];
  dt_app_negative_encode(&n, &p);
  dt_app_negative_print(&p, in, out);
  assert_float_equal(out[0] / out[1], 1.0, 0.01);
  assert_float_equal(out[2] / out[1], 1.0, 0.01);
  // picking again from there gives the same
  double t2, i2;
  assert_true(dt_app_negative_gray(&n, in, &t2, &i2));
  assert_float_equal(t2, t, 1e-6);
  assert_float_equal(i2, i, 1e-6);
  // bare film has no color to balance
  assert_false(dt_app_negative_gray(&n, _orange, &t, &i));
}

static void _test_set_in_darktable(void **state)
{
  dt_app_negative_t n;
  dt_app_negative_params_t p;
  _start(&n);
  dt_app_negative_encode(&n, &p);
  p.gamma = 8.0f;
  assert_false(dt_app_negative_decode(&p, &n));
  // what darktable gives a photo by itself can be read, and moved from there
  const dt_app_negative_params_t own = { .film_stock = 1,
                                         .Dmin = { 1.13f, 0.49f, 0.27f, 0.0f },
                                         .wb_high = { 1.0f, 1.0f, 1.0f, 0.0f },
                                         .wb_low = { 1.0f, 1.0f, 1.0f, 0.0f },
                                         .D_max = 1.6f,
                                         .offset = -0.05f,
                                         .gamma = 4.0f,
                                         .soft_clip = 0.75f,
                                         .exposure = 0.9245f,
                                         .black = 0.0755f };
  assert_true(dt_app_negative_decode(&own, &n));
  assert_int_equal(n.muted, 0);
  for(int k = 0; k < DT_APP_NEGATIVE_SLIDERS; k++) assert_float_equal(n.v[k], 0.0, 1e-6);
  dt_app_negative_encode(&n, &p);
  const float in[3] = { 0.3f, 0.12f, 0.05f };
  float a[3], b[3];
  dt_app_negative_print(&own, in, a);
  dt_app_negative_print(&p, in, b);
  for(int c = 0; c < 3; c++) assert_float_equal(a[c], b[c], 2e-3);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_base),
    cmocka_unit_test(_test_base_guessed),
    cmocka_unit_test(_test_turned),
    cmocka_unit_test(_test_even_sky),
    cmocka_unit_test(_test_positive_comes_back),
    cmocka_unit_test(_test_tinted_gray_film),
    cmocka_unit_test(_test_ask),
    cmocka_unit_test(_test_doubts),
    cmocka_unit_test(_test_round_trip),
    cmocka_unit_test(_test_right_way_round),
    cmocka_unit_test(_test_gray),
    cmocka_unit_test(_test_set_in_darktable),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
