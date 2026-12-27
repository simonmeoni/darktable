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

#include "common/darktable.h"
#include "gui/app/masques/masques_cut.h"

#include <math.h>

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define W 720
#define H 480

static uint8_t _rgb[3 * W * H];

typedef void (*_paint_t)(const int x, const int y, float c[3]);

static void _draw(_paint_t paint,
                  const float grain)
{
  guint32 seed = 7;
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
    {
      float c[3] = { 0.0f };
      paint(x, y, c);
      for(int i = 0; i < 3; i++)
      {
        seed = seed * 1664525u + 1013904223u;
        const float noise = ((seed >> 16) / 65535.0f - 0.5f) * grain;
        _rgb[3 * (y * W + x) + i] = CLAMP(255.0f * (c[i] + noise), 0.0f, 255.0f);
      }
    }
}

// the hills end there
static float _horizon(const int x)
{
  return 260.0f + 40.0f * sinf(x / 70.0f);
}

static void _set(float c[3], const float r, const float g, const float b)
{
  c[0] = r;
  c[1] = g;
  c[2] = b;
}

static void _ground(const int x, const int y, float c[3])
{
  const float t = 0.08f * sinf(x / 3.0f) * sinf(y / 4.0f);
  _set(c, 0.28f + t, 0.36f + t, 0.18f + t);
}

static void _blue(const int x, const int y, float c[3])
{
  if(y > _horizon(x))
  {
    _ground(x, y, c);
    return;
  }
  const float t = (float)y / H;
  _set(c, 0.25f + 0.7f * t, 0.45f + 0.6f * t, 0.80f + 0.2f * t);
  // clouds
  const float cloud = sinf(x / 40.0f) * sinf(y / 25.0f + x / 90.0f);
  if(cloud > 0.5f)
    for(int i = 0; i < 3; i++) c[i] += (0.95f - c[i]) * MIN(1.0f, 6.0f * (cloud - 0.5f));
}

static void _gray(const int x, const int y, float c[3])
{
  if(y > _horizon(x))
    _ground(x, y, c);
  else
    _set(c, 0.80f, 0.81f, 0.82f);
}

static void _sunset(const int x, const int y, float c[3])
{
  if(y > _horizon(x))
  {
    _set(c, 0.07f, 0.06f, 0.06f);
    return;
  }
  const float t = y / 300.0f;
  _set(c, 0.45f + 0.5f * t, 0.40f + 0.2f * t, 0.55f - 0.25f * t);
}

static void _forest(const int x, const int y, float c[3])
{
  const float t = 0.12f * sinf(x / 5.0f) * sinf(y / 6.0f);
  _set(c, 0.2f + t, 0.4f + t, 0.15f + t);
}

static void _wall(const int x, const int y, float c[3])
{
  _set(c, 0.75f, 0.75f, 0.78f);
  if(hypotf(x - 360.0f, y - 240.0f) < 110.0f) _set(c, 0.6f, 0.35f, 0.25f);
}

static void _check_sky(_paint_t paint,
                       const float grain)
{
  _draw(paint, grain);
  float *mask = dt_app_cut_sky(_rgb, W, H);
  assert_non_null(mask);
  double missed = 0.0, over = 0.0;
  size_t sky = 0;
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
    {
      const float m = mask[y * W + x];
      assert_true(m >= 0.0f && m <= 1.0f);
      if(y <= _horizon(x))
      {
        missed += 1.0f - m;
        sky++;
      }
      else
        over += m;
    }
  print_message("missed %.1f%%, over %.1f%%\n", 100.0 * missed / sky, 100.0 * over / sky);
  assert_true(missed < 0.04 * sky);
  assert_true(over < 0.03 * sky);
  g_free(mask);
}

static void _test_skies(void **state)
{
  _check_sky(_blue, 0.02f);
  _check_sky(_gray, 0.02f);
  _check_sky(_sunset, 0.02f);
  // a scan of a film at 1600 ISO
  _check_sky(_blue, 0.15f);
}

static void _test_no_sky(void **state)
{
  _draw(_forest, 0.02f);
  assert_null(dt_app_cut_sky(_rgb, W, H));
  _draw(_wall, 0.02f);
  assert_null(dt_app_cut_sky(_rgb, W, H));
}

// a model that knows the disc of _wall(), and everything else as one thing
static float *_disc(const dt_app_cut_point_t *points,
                    const int count,
                    gpointer data)
{
  int *asked = data;
  (*asked)++;
  float x = points[0].x, y = points[0].y;
  if(points[0].label == 2)
  {
    x = 0.5f * (points[0].x + points[1].x);
    y = 0.5f * (points[0].y + points[1].y);
  }
  const gboolean in = hypotf(x - 360.0f, y - 240.0f) < 110.0f;
  float *mask = g_new(float, W * H);
  for(int j = 0; j < H; j++)
    for(int i = 0; i < W; i++)
      mask[j * W + i] = (hypotf(i - 360.0f, j - 240.0f) < 110.0f) == in ? 0.95f : 0.02f;
  return mask;
}

static float *_no_answer(const dt_app_cut_point_t *points,
                         const int count,
                         gpointer data)
{
  return NULL;
}

static void _test_subject(void **state)
{
  _draw(_wall, 0.02f);
  int asked = 0;
  float *mask = dt_app_cut_subject(_rgb, W, H, _disc, &asked);
  assert_non_null(mask);
  assert_true(asked <= 8);
  assert_true(mask[240 * W + 360] > 0.95f);
  assert_true(mask[240 * W + 440] > 0.95f);
  assert_true(mask[20 * W + 20] < 0.05f);
  assert_true(mask[240 * W + 490] < 0.05f);
  g_free(mask);
  assert_null(dt_app_cut_subject(_rgb, W, H, _no_answer, NULL));
  // nothing stands out of a plain picture, the model is not even asked
  memset(_rgb, 128, sizeof(_rgb));
  asked = 0;
  assert_null(dt_app_cut_subject(_rgb, W, H, _disc, &asked));
  assert_int_equal(asked, 0);
}

// two spots, whatever the point
static float *_spots(const dt_app_cut_point_t *points,
                     const int count,
                     gpointer data)
{
  float *mask = g_new(float, W * H);
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
    {
      const float d = MIN(hypotf(x - 200.0f, y - 200.0f), hypotf(x - 500.0f, y - 200.0f));
      mask[y * W + x] = CLAMP((60.0f - d) / 10.0f, 0.0f, 1.0f);
    }
  return mask;
}

static void _test_object(void **state)
{
  _draw(_wall, 0.0f);
  float *mask = dt_app_cut_object(_rgb, W, H, 200.0f, 200.0f, _spots, NULL);
  assert_non_null(mask);
  assert_true(mask[200 * W + 200] > 0.9f);
  // the other one was not clicked
  assert_true(mask[200 * W + 500] < 0.05f);
  g_free(mask);
  // beside both, there is nothing clear
  assert_null(dt_app_cut_object(_rgb, W, H, 350.0f, 400.0f, _spots, NULL));
  assert_null(dt_app_cut_object(_rgb, W, H, 350.0f, 400.0f, _no_answer, NULL));
}

// from the lightest to the darkest, and what hair goes with it
static const float _skins[][2][3] =
{
  { { 0.98f, 0.87f, 0.78f }, { 0.80f, 0.68f, 0.45f } },
  { { 0.90f, 0.72f, 0.60f }, { 0.35f, 0.22f, 0.13f } },
  { { 0.78f, 0.57f, 0.43f }, { 0.12f, 0.10f, 0.09f } },
  { { 0.58f, 0.38f, 0.26f }, { 0.10f, 0.08f, 0.07f } },
  { { 0.40f, 0.25f, 0.17f }, { 0.09f, 0.08f, 0.08f } },
  { { 0.25f, 0.15f, 0.105f }, { 0.05f, 0.05f, 0.05f } },
};
static int _skin;

typedef enum _place_t { _BEHIND, _SKIN, _HAIR, _EYE, _MOUTH, _BROW, _SIDE, _PLACES } _place_t;

static float _ellipse(const int x, const int y, const float cx, const float cy, const float a,
                      const float b)
{
  return hypotf((x - cx) / a, (y - cy) / b);
}

static _place_t _place(const int x, const int y)
{
  if(_ellipse(x, y, 312, 200, 24, 11) < 1.0f || _ellipse(x, y, 408, 200, 24, 11) < 1.0f) return _EYE;
  if(_ellipse(x, y, 312, 176, 27, 4.5f) < 1.0f || _ellipse(x, y, 408, 176, 27, 4.5f) < 1.0f) return _BROW;
  if(_ellipse(x, y, 360, 310, 38, 13) < 1.0f) return _MOUTH;
  if(_ellipse(x, y, 360, 230, 110, 145) < 1.0f && y > 130) return _SKIN;
  if(_ellipse(x, y, 360, 200, 150, 170) < 1.0f && y < 330) return _HAIR;
  return x > 320 && x < 400 && y > 330 && y < 440 ? _SKIN : _BEHIND;
}

// the zone stops a little before the sides of the skin
static _place_t _inner_place(const int x, const int y)
{
  const _place_t p = _place(x, y);
  if(p != _SKIN) return p;
  for(int i = 0; i < 8; i++)
    if(_place(x + 6.0f * cosf(i * 0.7854f), y + 6.0f * sinf(i * 0.7854f)) != p) return _SIDE;
  return p;
}

static void _face(const int x, const int y, float c[3])
{
  const float *skin = _skins[_skin][0], *hair = _skins[_skin][1];
  // lit from the left
  const float light = 1.0f - 0.35f * CLAMP((x - 250.0f) / 220.0f, 0.0f, 1.0f);
  switch(_place(x, y))
  {
    case _SKIN:
      for(int i = 0; i < 3; i++) c[i] = skin[i] * light;
      break;
    case _BROW:
      for(int i = 0; i < 3; i++) c[i] = hair[i] * light;
      break;
    case _HAIR:
      for(int i = 0; i < 3; i++) c[i] = hair[i] * (1.0f + 0.5f * sinf(x * 0.9f + y * 0.15f));
      break;
    case _EYE:
      if(hypotf(x - (x < 360 ? 312 : 408), y - 200.0f) < 9.0f)
        _set(c, 0.10f, 0.08f, 0.07f);
      else
        _set(c, 0.85f * light, 0.84f * light, 0.83f * light);
      break;
    case _MOUTH:
      _set(c, MIN(1.0f, skin[0] * 0.92f) * light, skin[1] * 0.55f * light, skin[2] * 0.72f * light);
      break;
    default:
      // an orange cloth is not skin, however large it is
      if(y > 340) _set(c, 0.85f, 0.35f, 0.15f);
      else _set(c, 0.35f, 0.40f, 0.48f);
  }
}

static void _test_skin(void **state)
{
  for(_skin = 0; _skin < G_N_ELEMENTS(_skins); _skin++)
  {
    _draw(_face, 0.03f);
    float *mask = dt_app_cut_skin(_rgb, W, H);
    assert_non_null(mask);
    double sums[_PLACES] = { 0.0 }, counts[_PLACES] = { 0.0 };
    for(int y = 0; y < H; y++)
      for(int x = 0; x < W; x++)
      {
        const _place_t p = _inner_place(x, y);
        sums[p] += mask[y * W + x];
        counts[p] += 1.0;
      }
    print_message("skin %d: skin %.0f%%, hair %.0f%%, eyes %.0f%%, mouth %.0f%%, brows %.0f%%, behind %.1f%%\n",
                  _skin, 100.0 * sums[_SKIN] / counts[_SKIN], 100.0 * sums[_HAIR] / counts[_HAIR],
                  100.0 * sums[_EYE] / counts[_EYE], 100.0 * sums[_MOUTH] / counts[_MOUTH],
                  100.0 * sums[_BROW] / counts[_BROW], 100.0 * sums[_BEHIND] / counts[_BEHIND]);
    assert_true(sums[_SKIN] > 0.95 * counts[_SKIN]);
    assert_true(sums[_HAIR] < 0.12 * counts[_HAIR]);
    assert_true(sums[_EYE] < 0.15 * counts[_EYE]);
    assert_true(sums[_MOUTH] < 0.15 * counts[_MOUTH]);
    assert_true(sums[_BROW] < 0.10 * counts[_BROW]);
    assert_true(sums[_BEHIND] < 0.02 * counts[_BEHIND]);
    g_free(mask);
  }
}

static void _test_no_skin(void **state)
{
  _draw(_forest, 0.02f);
  assert_null(dt_app_cut_skin(_rgb, W, H));
  _draw(_blue, 0.02f);
  assert_null(dt_app_cut_skin(_rgb, W, H));
  _draw(_gray, 0.02f);
  assert_null(dt_app_cut_skin(_rgb, W, H));
}

int main(int argc, char *argv[])
{
  // the filters of darktable allocate by it (dt_alloc_perthread())
  darktable.num_openmp_threads = dt_get_num_procs();
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_skies),
    cmocka_unit_test(_test_no_sky),
    cmocka_unit_test(_test_subject),
    cmocka_unit_test(_test_object),
    cmocka_unit_test(_test_skin),
    cmocka_unit_test(_test_no_skin),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
