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

#include "gui/app/recadrer/recadrer_calc.h"

#include "common/image.h"

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <cmocka.h>

#define NEAR(a, b) assert_true(fabs((a) - (b)) < 1e-6)

static void _formats(void **state)
{
  // 3:2 fills a photo of 3:2; turned it keeps the height
  dt_app_frame_t f = dt_app_frame_biggest(dt_app_format_ratio(DT_APP_FORMAT_3_2, FALSE, 1.5));
  assert_true(dt_app_frame_is_whole(&f));
  f = dt_app_frame_biggest(dt_app_format_ratio(DT_APP_FORMAT_3_2, TRUE, 1.5));
  NEAR(f.h, 1.0);
  NEAR(f.w * 1.5, 2.0 / 3.0);
  NEAR(f.x, (1.0 - f.w) / 2.0);
  f = dt_app_frame_biggest(dt_app_format_ratio(DT_APP_FORMAT_FREE, FALSE, 1.5));
  assert_true(dt_app_frame_is_whole(&f));
}

static void _formats_and_module(void **state)
{
  const double aspects[] = { 1.5, 0.75, 1.0 };
  for(int a = 0; a < 3; a++)
    for(int f = 0; f < DT_APP_FORMATS; f++)
      for(int turned = 0; turned < 2; turned++)
      {
        int d, n;
        dt_app_format_t format;
        gboolean back;
        dt_app_format_to_module(f, turned, aspects[a], &d, &n);
        assert_true(dt_app_format_from_module(d, n, aspects[a], &format, &back));
        assert_int_equal(format, f);
        const gboolean kept = f != DT_APP_FORMAT_FREE && f != DT_APP_FORMAT_1_1;
        assert_int_equal(back, kept && turned);
      }
  // a portrait 2:3 in a landscape photo, as iop/crop.c writes it
  int d, n;
  dt_app_format_to_module(DT_APP_FORMAT_3_2, TRUE, 1.5, &d, &n);
  assert_int_equal(d, -3);
  assert_int_equal(n, 2);
  dt_app_format_t format;
  gboolean turned;
  assert_true(dt_app_format_from_module(-1, -1, 1.5, &format, &turned));
  assert_false(dt_app_format_from_module(7, 5, 1.5, &format, &turned));
  assert_int_equal(format, DT_APP_FORMAT_FREE);
}

static void _grips(void **state)
{
  const dt_app_frame_t f = { 0.25, 0.25, 0.5, 0.5 };
  const struct { double x, y; int grip; } cases[] =
  {
    { 250, 250, DT_APP_GRIP_LEFT | DT_APP_GRIP_TOP },
    { 735, 740, DT_APP_GRIP_RIGHT | DT_APP_GRIP_BOTTOM },
    { 240, 500, DT_APP_GRIP_LEFT },
    { 500, 260, DT_APP_GRIP_TOP },
    { 500, 500, DT_APP_GRIP_INSIDE },
    { 200, 500, DT_APP_GRIP_NONE },
    { 500, 800, DT_APP_GRIP_NONE },
  };
  for(int i = 0; i < G_N_ELEMENTS(cases); i++)
    assert_int_equal(dt_app_frame_grip(&f, 1000, 1000, cases[i].x, cases[i].y, 22),
                     cases[i].grip);
}

static gboolean _inside(const dt_app_frame_t *f)
{
  return f->x >= -1e-9 && f->y >= -1e-9 && f->x + f->w <= 1 + 1e-9 && f->y + f->h <= 1 + 1e-9
         && f->w >= DT_APP_FRAME_MIN - 1e-9 && f->h >= DT_APP_FRAME_MIN - 1e-9;
}

static void _drags(void **state)
{
  const dt_app_frame_t f = { 0.2, 0.2, 0.6, 0.6 };
  dt_app_frame_t g = dt_app_frame_drag(&f, DT_APP_GRIP_INSIDE, 0.9, -0.1, 0.0);
  NEAR(g.x, 0.4);
  NEAR(g.y, 0.1);
  NEAR(g.w, 0.6);
  g = dt_app_frame_drag(&f, DT_APP_GRIP_LEFT | DT_APP_GRIP_TOP, 0.1, 0.2, 0.0);
  NEAR(g.x, 0.3);
  NEAR(g.y, 0.4);
  NEAR(g.x + g.w, 0.8);
  NEAR(g.y + g.h, 0.8);

  // whatever the grip, the move and the ratio: in the photo, never too small
  const double ratios[] = { 0.0, 0.3, 1.0, 2.5 };
  const int grips[] = { 1, 2, 4, 8, 1 | 4, 1 | 8, 2 | 4, 2 | 8, 16 };
  for(int r = 0; r < 4; r++)
  {
    dt_app_frame_t start = dt_app_frame_biggest(ratios[r]);
    for(int k = 0; k < G_N_ELEMENTS(grips); k++)
      for(double dx = -1.5; dx <= 1.5; dx += 0.25)
        for(double dy = -1.5; dy <= 1.5; dy += 0.25)
        {
          g = dt_app_frame_drag(&start, grips[k], dx, dy, ratios[r]);
          assert_true(_inside(&g));
          if(ratios[r] > 0.0) NEAR(g.w / g.h, ratios[r]);
        }
  }
}

static void _fitted(void **state)
{
  // the biggest stays the biggest, a smaller one as small, both in the photo
  dt_app_frame_t f = dt_app_frame_biggest(1.0 / 1.5);
  dt_app_frame_t g = dt_app_frame_fitted(&f, 1.0 / 1.2), best = dt_app_frame_biggest(1.0 / 1.2);
  NEAR(g.x, best.x);
  NEAR(g.y, best.y);
  NEAR(g.w, best.w);
  NEAR(g.h, best.h);
  f = (dt_app_frame_t){ 0.6, 0.0, 0.4, 0.6 };
  for(double ratio = 0.3; ratio < 3.0; ratio += 0.1)
  {
    g = dt_app_frame_fitted(&f, ratio);
    assert_true(_inside(&g));
    NEAR(g.w / g.h, ratio);
    NEAR(MAX(g.w, g.h), 0.6);
  }
}

static void _tilt_and_back(void **state)
{
  const dt_app_tilt_t t = { 3.4, 20.0, -35.0 };
  for(int o = 0; o < 8; o++)
  {
    float r, v, h;
    dt_app_tilt_t b;
    dt_app_tilt_to_module(&t, o, &r, &v, &h);
    dt_app_tilt_from_module(r, v, h, o, &b);
    NEAR(b.angle, t.angle);
    NEAR(b.vertical, t.vertical);
    NEAR(b.horizontal, t.horizontal);
    assert_int_equal(dt_app_orientation_mirrored(dt_app_orientation_mirrored(o)), o);
    // in the mirror: same height, the other side
    const int m = dt_app_orientation_mirrored(o);
    dt_app_tilt_from_module(r, v, h, m, &b);
    NEAR(b.angle, -t.angle);
    NEAR(b.vertical, t.vertical);
    NEAR(b.horizontal, -t.horizontal);
  }
}

static dt_app_warp_t _generic(const float r,
                              const float v,
                              const float h)
{
  return (dt_app_warp_t){ .rotation = r, .vertical = v, .horizontal = h, .focal = 28.0f,
                          .aspect = 1.0f, .cut = DT_APP_CUT_PROPORTIONS };
}

static void _box_of(const double width,
                    const double height,
                    const float r,
                    const float v,
                    const float h,
                    double box[4])
{
  const dt_app_warp_t w = _generic(r, v, h);
  assert_true(fabs(dt_app_warp_box(width, height, &w, box) - width / height) < 1e-3);
}

static void _box(void **state)
{
  double b[4];
  _box_of(6000, 4000, 0, 0, 0, b);
  assert_true(b[0] == 0 && b[1] == 0 && b[2] == 1 && b[3] == 1);

  // turned only: the known answer, in the middle
  const double phi = 5.0 * G_PI / 180.0, W = 6000, H = 4000;
  const double out_w = W * cos(phi) + H * sin(phi), out_h = W * sin(phi) + H * cos(phi);
  const double t = MIN(W / out_w, H / out_h);
  _box_of(W, H, 5.0, 0, 0, b);
  assert_true(fabs((b[2] - b[0]) * out_w - (t * W - 2)) < 0.1);
  assert_true(fabs((b[3] - b[1]) * out_h - (t * H - 2 * H / W)) < 0.1);
  assert_true(fabs(b[0] + b[2] - 1) < 1e-6);

  // there is always one
  for(double r = -15; r <= 15; r += 5)
    for(double v = -0.6; v <= 0.6; v += 0.3)
      for(double h = -0.6; h <= 0.6; h += 0.3)
      {
        _box_of(W, H, r, v, h, b);
        assert_true(b[0] >= 0 && b[1] >= 0 && b[2] <= 1 && b[3] <= 1);
        assert_true(b[2] - b[0] > 0.15 && b[3] - b[1] > 0.15);
      }
}

static void _other_boxes(void **state)
{
  const double phi = 10.0 * G_PI / 180.0, W = 6000, H = 4000;
  const double out_w = W * cos(phi) + H * sin(phi), out_h = W * sin(phi) + H * cos(phi);
  double b[4];
  dt_app_warp_t w = _generic(10.0f, 0.0f, 0.0f);

  w.cut = DT_APP_CUT_NONE;
  NEAR(dt_app_warp_box(W, H, &w, b), out_w / out_h);
  assert_true(b[0] == 0 && b[1] == 0 && b[2] == 1 && b[3] == 1);

  // the largest one in a turned rectangle is known too
  w.cut = DT_APP_CUT_LARGEST;
  const double ratio = dt_app_warp_box(W, H, &w, b), c2 = cos(2.0 * phi);
  const double best_w = (W * cos(phi) - H * sin(phi)) / c2;
  const double best_h = (H * cos(phi) - W * sin(phi)) / c2;
  assert_true(fabs((b[2] - b[0]) * out_w - best_w) < 0.01 * best_w);
  assert_true(fabs((b[3] - b[1]) * out_h - best_h) < 0.01 * best_h);
  assert_true(fabs(ratio - best_w / best_h) < 0.02);

  // shear and the aspect alone are not neutral, the lens model alone is
  w = _generic(0.0f, 0.0f, 0.0f);
  w.focal = 50.0f;
  w.compression = 100.0f;
  assert_true(dt_app_warp_is_neutral(&w));
  w.shear = 0.1f;
  assert_false(dt_app_warp_is_neutral(&w));
  dt_app_warp_box(W, H, &w, b);
  assert_true(b[0] > 0.01 && b[3] < 0.99);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] =
  {
    cmocka_unit_test(_formats),
    cmocka_unit_test(_formats_and_module),
    cmocka_unit_test(_grips),
    cmocka_unit_test(_drags),
    cmocka_unit_test(_tilt_and_back),
    cmocka_unit_test(_fitted),
    cmocka_unit_test(_box),
    cmocka_unit_test(_other_boxes),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
