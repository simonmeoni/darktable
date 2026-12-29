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
 * cmocka unit tests for gui/app/reglages/reglages_calc.c: from the sliders of
 * the app to the parameters of the modules, and back
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include "gui/app/reglages/reglages_calc.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

// a real camera (Canon EOS 5D Mark II, Adobe's matrix) in daylight
static const double _matrix[4][3] = { { 0.4716, 0.0603, -0.0830 },
                                      { -0.7798, 1.5474, 0.2480 },
                                      { -0.1496, 0.1937, 0.6651 },
                                      { 0.0, 0.0, 0.0 } };
static const double _shot[3] = { 2.1, 1.0, 1.55 };

static dt_app_camera_t _raw, _jpeg, _positive;

static int _setup(void **state)
{
  const double one[3] = { 1.0, 1.0, 1.0 };
  dt_app_camera_init(&_raw, _matrix, _shot);
  dt_app_camera_init(&_jpeg, NULL, one);
  dt_app_camera_init(&_positive, _matrix, _shot);
  dt_app_camera_positive(&_positive);
  return 0;
}

static double _field(const dt_app_part_t part,
                     const dt_app_settings_t *s,
                     const char *name)
{
  dt_app_field_t f[DT_APP_FIELDS];
  const int n = dt_app_part_encode(part, s, &_raw, f);
  for(int i = 0; i < n; i++)
    if(!strcmp(f[i].name, name)) return f[i].value;
  fail_msg("no field %s", name);
  return 0.0;
}

// as the module would keep them: single precision
static gboolean _through_modules(const dt_app_settings_t *in,
                                 const dt_app_camera_t *camera,
                                 dt_app_settings_t *out)
{
  gboolean ours = TRUE;
  dt_app_settings_neutral(out, camera);
  for(int p = 0; p < DT_APP_PARTS; p++)
  {
    dt_app_field_t f[DT_APP_FIELDS];
    const int n = dt_app_part_encode(p, in, camera, f);
    assert_true(n >= 1 && n <= DT_APP_FIELDS);
    for(int i = 0; i < n; i++)
      f[i].value = f[i].integer ? (int)f[i].value : (float)f[i].value;
    ours &= dt_app_part_decode(p, f, camera, out);
  }
  return ours;
}

static void _same(const dt_app_settings_t *a,
                  const dt_app_settings_t *b)
{
  for(int i = 0; i < DT_APP_SETTINGS; i++)
  {
    const dt_app_setting_info_t *info = dt_app_setting_info(i);
    if(fabs(a->v[i] - b->v[i]) > info->step * 0.02)
      fail_msg("%s: %f became %f", info->key, a->v[i], b->v[i]);
  }
  for(int c = 0; c < DT_APP_CURVES; c++)
  {
    assert_int_equal(a->curve[c].count, b->curve[c].count);
    for(int i = 0; i < a->curve[c].count; i++)
    {
      assert_float_equal(a->curve[c].x[i], b->curve[c].x[i], 1e-6);
      assert_float_equal(a->curve[c].y[i], b->curve[c].y[i], 1e-6);
    }
  }
}

static void _test_contract(void **state)
{
  const struct { const char *key; double min, max, step; } all[] =
  {
    { "exp", -4, 4, 0.05 }, { "con", -100, 100, 1 }, { "hl", -100, 100, 1 },
    { "sh", -100, 100, 1 }, { "wh", -100, 100, 1 }, { "bl", -100, 100, 1 },
    { "tmp", 2500, 10000, 50 }, { "tin", -100, 100, 1 }, { "vib", -100, 100, 1 },
    { "sat", -100, 100, 1 }, { "h0", -100, 100, 1 }, { "s7", -100, 100, 1 },
    { "l3", -100, 100, 1 }, { "gh0", 0, 360, 1 }, { "gs2", 0, 100, 1 },
    { "tex", -100, 100, 1 }, { "cla", -100, 100, 1 }, { "haz", -100, 100, 1 },
    { "vig", -100, 100, 1 }, { "gra", 0, 100, 1 }, { "net", 0, 150, 1 },
    { "bru", 0, 100, 1 }, { "len", 0, 1, 1 }, { "fra", 0, 1, 1 },
  };
  for(size_t i = 0; i < G_N_ELEMENTS(all); i++)
  {
    const dt_app_setting_t setting = dt_app_setting_from_key(all[i].key);
    assert_int_not_equal(setting, DT_APP_SETTINGS);
    const dt_app_setting_info_t *info = dt_app_setting_info(setting);
    assert_float_equal(info->min, all[i].min, 0.0);
    assert_float_equal(info->max, all[i].max, 0.0);
    assert_float_equal(info->step, all[i].step, 0.0);
  }
  assert_int_equal(dt_app_setting_from_key("rien"), DT_APP_SETTINGS);
  // no key twice, and each one leads to a part of its own section
  for(int i = 0; i < DT_APP_SETTINGS; i++)
  {
    assert_int_equal(dt_app_setting_from_key(dt_app_setting_info(i)->key), i);
    assert_int_equal(dt_app_part_info(dt_app_setting_part(i))->group,
                     dt_app_setting_info(i)->group);
  }
}

static void _test_neutral(void **state)
{
  const dt_app_camera_t *cameras[] = { &_raw, &_jpeg, &_positive };
  for(int c = 0; c < 3; c++)
  {
    dt_app_settings_t s, back;
    dt_app_settings_neutral(&s, cameras[c]);
    for(int g = 0; g < DT_APP_GROUPS; g++)
      assert_true(dt_app_group_is_neutral(g, &s, cameras[c]));
    for(int p = 0; p < DT_APP_PARTS; p++)
      assert_true(dt_app_part_is_neutral(p, &s, cameras[c]));
    assert_true(_through_modules(&s, cameras[c], &back));
    _same(&s, &back);
  }
  assert_float_equal(dt_app_setting_default(DT_APP_SET_LENS, &_raw), 1.0, 0.0);
  assert_float_equal(dt_app_setting_default(DT_APP_SET_FRINGES, &_raw), 1.0, 0.0);
  // a file that is not raw is already corrected and balanced
  assert_float_equal(dt_app_setting_default(DT_APP_SET_LENS, &_jpeg), 0.0, 0.0);
  assert_float_equal(dt_app_setting_default(DT_APP_SET_TEMPERATURE, &_jpeg), 6500.0, 50.0);
}

// every slider alone, over all its length: the value comes back, and only its
// own part stops being neutral
static void _test_each_round_trip(void **state)
{
  const dt_app_camera_t *cameras[] = { &_raw, &_jpeg, &_positive };
  for(int c = 0; c < 3; c++)
    for(int i = 0; i < DT_APP_SETTINGS; i++)
    {
      const dt_app_setting_info_t *info = dt_app_setting_info(i);
      const double by = fmax(info->step, (info->max - info->min) / 100.0);
      for(double v = info->min; v <= info->max + 1e-9; v += by)
      {
        dt_app_settings_t s, back;
        dt_app_settings_neutral(&s, cameras[c]);
        const gboolean moved = fabs(v - s.v[i]) > 1e-6;
        int own = dt_app_setting_part(i);
        if(own == DT_APP_PART_WHITE_BALANCE && cameras[c]->positive) own = DT_APP_PART_WARMTH;
        s.v[i] = v;
        assert_true(_through_modules(&s, cameras[c], &back));
        _same(&s, &back);
        for(int p = 0; p < DT_APP_PARTS; p++)
          // the hue of a grading without strength does nothing yet
          if(i < DT_APP_SET_GRADE_HUE || i >= DT_APP_SET_GRADE_STRENGTH)
            assert_int_equal(dt_app_part_is_neutral(p, &s, cameras[c]),
                             !(moved && p == own));
      }
    }
}

static void _test_all_together(void **state)
{
  dt_app_settings_t s, back;
  for(int turn = 0; turn < 100; turn++)
  {
    const dt_app_camera_t *camera = turn & 1 ? &_jpeg : &_raw;
    dt_app_settings_neutral(&s, camera);
    for(int i = 0; i < DT_APP_SETTINGS; i++)
    {
      const dt_app_setting_info_t *info = dt_app_setting_info(i);
      const int steps = lround((info->max - info->min) / info->step);
      s.v[i] = info->min + ((i * 7919 + turn * 104729) % (steps + 1)) * info->step;
    }
    s.curve[0].count = 3;
    s.curve[0].x[1] = 0.3f;
    s.curve[0].y[1] = 0.2f + 0.005f * turn;
    s.curve[0].x[2] = s.curve[0].y[2] = 1.0f;
    assert_true(_through_modules(&s, camera, &back));
    // black and white hides the saturation of the profile, not its name
    _same(&s, &back);
  }
}

static void _test_effect_grows(void **state)
{
  const struct { const char *key, *field; int sign; } all[] =
  {
    { "exp", "exposure", 1 }, { "con", "contrast", 1 }, { "hl", "whites", 1 },
    { "sh", "shadows", 1 }, { "wh", "speculars", 1 }, { "bl", "noise", 1 },
    { "tmp", "red", 1 }, { "tmp", "blue", -1 }, { "vib", "vibrance", 1 },
    { "sat", "saturation_global", 1 }, { "s2", "sat_yellow", 1 }, { "h5", "hue_blue", 1 },
    { "l0", "bright_red", 1 }, { "gs1", "midtones_C", 1 }, { "gh2", "highlights_H", 1 },
    { "tex", "first", -1 }, { "cla", "detail", 1 }, { "haz", "strength", 1 },
    { "vig", "brightness", 1 }, { "gra", "strength", 1 }, { "net", "amount", 1 },
    { "bru", "strength", 1 },
  };
  for(size_t i = 0; i < G_N_ELEMENTS(all); i++)
  {
    const dt_app_setting_t setting = dt_app_setting_from_key(all[i].key);
    const dt_app_setting_info_t *info = dt_app_setting_info(setting);
    dt_app_settings_t s;
    dt_app_settings_neutral(&s, &_raw);
    double before = NAN;
    for(double v = info->min; v <= info->max * 0.98; v += info->step * 5)
    {
      s.v[setting] = v;
      const double now = _field(dt_app_setting_part(setting), &s, all[i].field);
      if(!isnan(before) && !(all[i].sign * (now - before) > 0.0))
        fail_msg("%s does not grow at %f: %f then %f", all[i].key, v, before, now);
      before = now;
    }
  }
}

// the limits the modules have in darktable: beyond them, 5.8.0 would change
// the values as soon as a person touches them
static void _test_module_limits(void **state)
{
  const struct { const char *field; double min, max; } all[] =
  {
    { "exposure", -18, 18 }, { "contrast", -1, 1 }, { "noise", -2, 2 },
    { "ultra_deep_blacks", -2, 2 }, { "deep_blacks", -2, 2 }, { "blacks", -2, 2 },
    { "shadows", -2, 2 }, { "midtones", -2, 2 }, { "highlights", -2, 2 },
    { "whites", -2, 2 }, { "speculars", -2, 2 }, { "red", 0, 8 }, { "blue", 0, 8 },
    { "vibrance", -1, 1 }, { "saturation_global", -1, 1 }, { "shadows_C", 0, 1 },
    { "shadows_H", 0, 360 }, { "highlights_H", 0, 360 }, { "brightness", -1, 1 },
    { "amount", 0, 2 }, { "detail", -1, 4 },
  };
  for(int high = 0; high < 2; high++)
  {
    dt_app_settings_t s;
    dt_app_settings_neutral(&s, &_raw);
    for(int i = 0; i < DT_APP_SETTINGS; i++)
      s.v[i] = high ? dt_app_setting_info(i)->max : dt_app_setting_info(i)->min;
    for(int p = 0; p < DT_APP_PARTS; p++)
    {
      dt_app_field_t f[DT_APP_FIELDS];
      const int n = dt_app_part_encode(p, &s, &_raw, f);
      for(int i = 0; i < n; i++)
        for(size_t k = 0; k < G_N_ELEMENTS(all); k++)
          if(!strcmp(f[i].name, all[k].field)
             && (f[i].value < all[k].min || f[i].value > all[k].max))
            fail_msg("%s: %f", f[i].name, f[i].value);
    }
  }
}

static void _test_set_in_darktable(void **state)
{
  dt_app_settings_t s, back;
  dt_app_field_t f[DT_APP_FIELDS];
  dt_app_settings_neutral(&s, &_raw);
  s.v[DT_APP_SET_SHADOWS] = 40.0;

  // one band of the tone equalizer alone is none of our four sliders
  int n = dt_app_part_encode(DT_APP_PART_TONES, &s, &_raw, f);
  for(int i = 0; i < n; i++)
    if(!strcmp(f[i].name, "midtones")) f[i].value += 0.3;
  dt_app_settings_neutral(&back, &_raw);
  assert_false(dt_app_part_decode(DT_APP_PART_TONES, f, &_raw, &back));
  assert_true(back.v[DT_APP_SET_SHADOWS] > 30.0);

  // over the end of the slider
  n = dt_app_part_encode(DT_APP_PART_EXPOSURE, &s, &_raw, f);
  assert_true(n > 0);
  f[0].value = 6.0;
  assert_false(dt_app_part_decode(DT_APP_PART_EXPOSURE, f, &_raw, &back));
  assert_float_equal(back.v[DT_APP_SET_EXPOSURE], 4.0, 0.0);

  // too many points
  n = dt_app_part_encode(DT_APP_PART_CURVE, &s, &_raw, f);
  for(int i = 0; i < n; i++)
    if(!strcmp(f[i].name, "curve_num_nodes")) f[i].value = 18;
  assert_false(dt_app_part_decode(DT_APP_PART_CURVE, f, &_raw, &back));
}

static void _test_white_balance(void **state)
{
  double m[3];
  // the slider of the camera's value gives the camera's own multipliers
  dt_app_wb_multipliers(&_raw, _raw.shown, 0.0, m);
  for(int c = 0; c < 3; c++) assert_float_equal(m[c], _shot[c], 1e-9);
  assert_true(_raw.kelvin >= 4500 && _raw.kelvin <= 6500);
  assert_float_equal(fmod(_raw.shown, 50.0), 0.0, 0.0);

  // warmer: more red, less blue. No step where the two light models meet
  double before[3];
  dt_app_wb_multipliers(&_raw, 2500.0, 0.0, before);
  for(double k = 2550.0; k <= 10000.0; k += 50.0)
  {
    dt_app_wb_multipliers(&_raw, k, 0.0, m);
    assert_true(m[0] > before[0] && m[2] < before[2]);
    assert_true(m[0] - before[0] < 0.06 && before[2] - m[2] < 0.35);
    assert_float_equal(m[1], 1.0, 1e-9);
    memcpy(before, m, sizeof(m));
  }

  // to the right, magenta: green goes down against the two others
  dt_app_wb_multipliers(&_raw, 5000.0, 50.0, m);
  dt_app_wb_multipliers(&_raw, 5000.0, -50.0, before);
  assert_true(m[0] > before[0] && m[2] > before[2]);
}

static void _test_picker(void **state)
{
  // a gray card under the light of the shot
  const double card[3] = { 0.2 / _shot[0], 0.2 / _shot[1], 0.2 / _shot[2] };
  double m[3], temperature, tint;
  assert_true(dt_app_wb_from_gray(card, m));
  for(int c = 0; c < 3; c++) assert_float_equal(m[c], _shot[c], 1e-9);
  dt_app_wb_sliders(&_raw, m, &temperature, &tint);
  assert_float_equal(temperature, _raw.shown, 0.5);
  assert_float_equal(tint, 0.0, 0.05);

  const double black[3] = { 0.0, 0.0001, 0.0 };
  assert_false(dt_app_wb_from_gray(black, m));
}

// a negative turned into a positive: the same sliders, on what it became
static void _test_warmth(void **state)
{
  dt_app_settings_t s;
  dt_app_settings_neutral(&s, &_positive);
  s.v[DT_APP_SET_TEMPERATURE] = 7000.0;
  s.v[DT_APP_SET_TINT] = 20.0;
  assert_true(dt_app_part_is_neutral(DT_APP_PART_WHITE_BALANCE, &s, &_positive));
  assert_false(dt_app_part_is_neutral(DT_APP_PART_WARMTH, &s, &_positive));
  assert_false(dt_app_group_is_neutral(DT_APP_GROUP_COLOR, &s, &_positive));
  assert_true(dt_app_part_is_neutral(DT_APP_PART_WARMTH, &s, &_raw));

  dt_app_field_t f[DT_APP_FIELDS];
  assert_int_equal(dt_app_part_encode(DT_APP_PART_WARMTH, &s, &_positive, f), 13);
  // warmer: the long waves over the short ones, and nothing across
  assert_true(f[4].value > f[12].value);
  assert_float_equal(f[5].value, 0.0, 0.0);
  assert_float_equal(0.4307 * f[4].value + 0.5290 * f[8].value + 0.0403 * f[12].value, 1.0, 1e-9);

  // the picker: what was gray needs nothing, what was blue has to be warmed
  double m[3], temperature, tint;
  assert_true(dt_app_warmth_from_gray((const double[3]){ 0.19284, 0.2, 0.16498 }, m));
  dt_app_wb_sliders(&_positive, m, &temperature, &tint);
  assert_float_equal(temperature, _positive.shown, 1.0);
  assert_float_equal(tint, 0.0, 0.1);
  assert_true(dt_app_warmth_from_gray((const double[3]){ 0.19, 0.2, 0.25 }, m));
  dt_app_wb_sliders(&_positive, m, &temperature, &tint);
  assert_true(temperature > _positive.shown + 500.0);
}

static void _test_grading_hues(void **state)
{
  // the hue of the module turns the same way, all around, without a jump
  dt_app_settings_t s;
  dt_app_settings_neutral(&s, &_raw);
  double turned = 0.0, before = NAN;
  for(int h = 0; h <= 360; h++)
  {
    s.v[DT_APP_SET_GRADE_HUE] = h;
    const double now = _field(DT_APP_PART_GRADING, &s, "shadows_H");
    if(!isnan(before))
    {
      double d = now - before;
      if(d < -180.0) d += 360.0;
      assert_true(d > 0.0 && d < 8.0);
      turned += d;
    }
    before = now;
  }
  assert_float_equal(turned, 360.0, 0.2);
}

static void _test_curve(void **state)
{
  dt_app_curve_t c;
  dt_app_curve_reset(&c);
  assert_true(dt_app_curve_is_straight(&c));
  assert_float_equal(dt_app_curve_value(&c, 0.37f), 0.37f, 1e-4);

  assert_int_equal(dt_app_curve_add(&c, 0.5f, 0.7f), 1);
  assert_int_equal(dt_app_curve_add(&c, 0.25f, 0.3f), 1);
  assert_int_equal(c.count, 4);
  assert_false(dt_app_curve_is_straight(&c));
  assert_float_equal(dt_app_curve_value(&c, 0.5f), 0.7f, 1e-3);
  // on a neighbor
  assert_int_equal(dt_app_curve_add(&c, 0.501f, 0.1f), -1);

  // not over its neighbors, and inside the square
  dt_app_curve_move(&c, 1, 0.9f, 1.4f);
  assert_true(c.x[1] < c.x[2]);
  assert_float_equal(c.y[1], 1.0f, 0.0);
  dt_app_curve_move(&c, 0, 0.4f, 0.1f);
  assert_float_equal(c.x[0], 0.0f, 0.0);
  assert_float_equal(c.y[0], 0.1f, 0.0);

  assert_false(dt_app_curve_remove(&c, 0));
  assert_false(dt_app_curve_remove(&c, c.count - 1));
  assert_true(dt_app_curve_remove(&c, 1));
  assert_int_equal(c.count, 3);

  dt_app_curve_reset(&c);
  int added = 0;
  for(int i = 1; i < 40; i++) added += dt_app_curve_add(&c, i / 40.0f, 0.5f) >= 0;
  assert_int_equal(added, DT_APP_CURVE_POINTS - 2);
  assert_int_equal(c.count, DT_APP_CURVE_POINTS);
  for(int i = 1; i < c.count; i++) assert_true(c.x[i] > c.x[i - 1]);
}

static void _bell(guint h[256],
                  const double center,
                  const double width)
{
  for(int i = 0; i < 256; i++)
    h[i] = lround(10000.0 * exp(-0.5 * pow((i - center) / width, 2.0)));
}

static void _test_auto(void **state)
{
  guint h[256];
  dt_app_settings_t dark, light, s;
  dt_app_settings_neutral(&dark, &_raw);
  light = dark;
  _bell(h, 50.0, 18.0);
  dt_app_auto(h, 0.3, &dark);
  _bell(h, 210.0, 25.0);
  dt_app_auto(h, 0.3, &light);
  assert_true(dark.v[DT_APP_SET_EXPOSURE] > 0.3);
  assert_true(light.v[DT_APP_SET_EXPOSURE] < -0.2);
  assert_true(light.v[DT_APP_SET_HIGHLIGHTS] <= 0.0);

  // only Lumière and the vibrance
  dt_app_settings_neutral(&s, &_raw);
  for(int i = 0; i < DT_APP_SETTINGS; i++)
  {
    if(dt_app_setting_info(i)->group != DT_APP_GROUP_LIGHT && i != DT_APP_SET_VIBRANCE)
      assert_float_equal(dark.v[i], s.v[i], 0.0);
    // in the steps of the sliders
    const dt_app_setting_info_t *info = dt_app_setting_info(i);
    if(i != DT_APP_SET_TEMPERATURE)
      assert_float_equal(dark.v[i] / info->step, round(dark.v[i] / info->step), 1e-6);
    assert_true(dark.v[i] >= info->min && dark.v[i] <= info->max);
  }
  // nothing to look at: nothing done
  memset(h, 0, sizeof(h));
  dt_app_auto(h, 0.0, &s);
  assert_true(dt_app_group_is_neutral(DT_APP_GROUP_LIGHT, &s, &_raw));
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_contract),
    cmocka_unit_test(_test_neutral),
    cmocka_unit_test(_test_each_round_trip),
    cmocka_unit_test(_test_all_together),
    cmocka_unit_test(_test_effect_grows),
    cmocka_unit_test(_test_module_limits),
    cmocka_unit_test(_test_set_in_darktable),
    cmocka_unit_test(_test_white_balance),
    cmocka_unit_test(_test_picker),
    cmocka_unit_test(_test_warmth),
    cmocka_unit_test(_test_grading_hues),
    cmocka_unit_test(_test_curve),
    cmocka_unit_test(_test_auto),
  };
  return cmocka_run_group_tests(tests, _setup, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
