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
 * cmocka unit tests for gui/app/prereglages/prereglages_translate.c: from the
 * settings of Lightroom to our sliders, and the report
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include "gui/app/prereglages/prereglages_translate.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static dt_app_camera_t _camera;

static int _setup(void **state)
{
  const double one[3] = { 1.0, 1.0, 1.0 };
  dt_app_camera_init(&_camera, NULL, one);
  return 0;
}

static dt_app_translation_t *_translate_as(const char *settings,
                                           const gboolean photo)
{
  char *text = g_strconcat("s = { type = \"Develop\", value = { settings = { ", settings,
                           " } } }", NULL);
  dt_app_lr_error_t error;
  dt_app_lr_file_t *file = dt_app_lr_parse(text, strlen(text), "a.lrtemplate", &error);
  if(!file) fail_msg("%s: %d", settings, error);
  dt_app_translation_t *t = dt_app_lr_translate(file, photo);
  // nothing is forgotten: a line, a zero or a word for each setting
  int curves = 0;
  for(int i = 0; i < DT_APP_LR_CURVES; i++) curves += file->curve[i] != NULL;
  if(!photo && t->lines->len + t->zero + t->words->len != file->entries->len + curves)
    fail_msg("%s: %u lines, %d zeros, %u words of %u", settings, t->lines->len, t->zero,
             t->words->len, file->entries->len + curves);
  dt_app_lr_file_free(file);
  g_free(text);
  return t;
}

static dt_app_translation_t *_translate(const char *settings)
{
  return _translate_as(settings, FALSE);
}

static const dt_app_report_line_t *_line(const dt_app_translation_t *t,
                                         const char *label)
{
  for(guint i = 0; i < t->lines->len; i++)
  {
    const dt_app_report_line_t *line = g_ptr_array_index(t->lines, i);
    if(!strcmp(line->label, label)) return line;
  }
  fail_msg("no line %s", label);
  return NULL;
}

static void _verdict(const dt_app_translation_t *t,
                     const char *label,
                     const dt_app_verdict_t verdict)
{
  assert_int_equal(_line(t, label)->verdict, verdict);
}

static void _gives(const char *settings,
                   const char *key,
                   const double value)
{
  dt_app_translation_t *t = _translate(settings);
  const dt_app_setting_t setting = dt_app_setting_from_key(key);
  if(!t->has[setting] || fabs(t->s.v[setting] - value) > 1e-6)
    fail_msg("%s: %d, %s %g, not %g", settings, t->has[setting], key, t->s.v[setting], value);
  dt_app_translation_free(t);
}

static void test_scales(void **state)
{
  _gives("Exposure2012 = -0.35", "exp", -0.35);
  _gives("Contrast2012 = 12", "con", 12);
  _gives("Highlights2012 = -30", "hl", -30);
  _gives("Shadows2012 = 30", "sh", 30);
  _gives("Whites2012 = 5", "wh", 5);
  _gives("Blacks2012 = -8", "bl", -8);
  _gives("Temperature = 5450, Tint = 12, WhiteBalance = \"Custom\"", "tmp", 5450);
  _gives("Temperature = 5450, Tint = 12, WhiteBalance = \"Custom\"", "tin", 12);
  _gives("WhiteBalance = \"Cloudy\"", "tmp", 6500);
  _gives("HueAdjustmentAqua = 18", "h4", 18);
  _gives("SaturationAdjustmentRed = -25", "s0", -25);
  _gives("LuminanceAdjustmentMagenta = 7", "l7", 7);
  _gives("Sharpness = 60", "net", 60);
  _gives("LuminanceSmoothing = 20", "bru", 20);
  _gives("ConvertToGrayscale = true", "nb", 1);
  _gives("LensProfileEnable = 1", "len", 1);
  _gives("AutoLateralCA = 1", "fra", 1);
  _gives("SplitToningHighlightHue = 0, SplitToningHighlightSaturation = 22", "gh2", 0);
  _gives("SplitToningHighlightHue = 45, SplitToningHighlightSaturation = 22", "gs2", 22);
  // of develop/lightroom.c: 0.65 of detail, 80 of strength, (1 - 0.5)^2.5 - 1
  _gives("Clarity2012 = 100", "cla", 54);
  _gives("Clarity2012 = -100", "cla", -81);
  _gives("GrainAmount = 30", "gra", 40);
  _gives("PostCropVignetteAmount = -20", "vig", -53);
  // at the end of ours
  _gives("Exposure2012 = 5", "exp", 4);
}

static void test_old_process(void **state)
{
  dt_app_translation_t *t = _translate("Exposure = 0.5, Contrast = 40, Brightness = 70,"
                                       " Shadows = 12, FillLight = 20, HighlightRecovery = 30");
  assert_float_equal(t->s.v[DT_APP_SET_EXPOSURE], 0.7, 1e-6);
  assert_float_equal(t->s.v[DT_APP_SET_CONTRAST], 15, 1e-6);
  assert_float_equal(t->s.v[DT_APP_SET_BLACKS], -7, 1e-6);
  assert_float_equal(t->s.v[DT_APP_SET_SHADOWS], 20, 1e-6);
  assert_float_equal(t->s.v[DT_APP_SET_HIGHLIGHTS], -30, 1e-6);
  assert_int_equal(dt_app_translation_count(t, DT_APP_VERDICT_NEAR), 6);
  dt_app_translation_free(t);
  // the usual values of that time change nothing
  t = _translate("Exposure = 0, Contrast = 25, Brightness = 50, Shadows = 5");
  assert_int_equal(t->zero, 4);
  assert_int_equal(dt_app_translation_parts(t), 0);
  dt_app_translation_free(t);
  // a copy for old versions
  t = _translate("Exposure = 1, Exposure2012 = 0.2, Contrast = 60, Contrast2012 = 0");
  assert_float_equal(t->s.v[DT_APP_SET_EXPOSURE], 0.2, 1e-6);
  assert_false(t->has[DT_APP_SET_CONTRAST]);
  dt_app_translation_free(t);
}

static void test_report(void **state)
{
  dt_app_translation_t *t =
    _translate("Contrast2012 = 10, Shadows2012 = 20, Whites2012 = 0, CameraProfile = \"Adobe Color\","
               " LensBlurAmount = 20, MaskGroupBasedCorrections = { { What = \"Correction\" } },"
               " RedHue = 12, GreenHue = 0, GrainSize = 25, SharpenRadius = 1.4, CropTop = 0.1,"
               " RetouchInfo = { \"centerX = 0.5\" }, SomethingNew = 4, UUID = \"12\","
               " PresetType = \"Normal\", EnableDetail = true, Version = \"15.0\"");
  _verdict(t, "Contraste", DT_APP_VERDICT_KEPT);
  _verdict(t, "Ombres", DT_APP_VERDICT_NEAR);
  _verdict(t, "Profil d’appareil", DT_APP_VERDICT_LEFT);
  _verdict(t, "Flou d’arrière-plan", DT_APP_VERDICT_LEFT);
  _verdict(t, "Masques", DT_APP_VERDICT_LEFT);
  assert_string_equal(_line(t, "Masques")->why, "Masque du preset, prévu plus tard");
  assert_string_equal(_line(t, "Cadre")->why, "Un préréglage ne touche pas au cadre");
  _verdict(t, "Retouche", DT_APP_VERDICT_LEFT);
  _verdict(t, "Netteté, rayon", DT_APP_VERDICT_LEFT);
  // what nobody knows is said under its own name
  _verdict(t, "SomethingNew", DT_APP_VERDICT_LEFT);
  assert_int_equal(t->zero, 3);
  assert_int_equal(t->words->len, 4);
  assert_int_equal(dt_app_translation_parts(t),
                   1u << DT_APP_PART_CONTRAST | 1u << DT_APP_PART_TONES);
  dt_app_translation_free(t);
}

static void test_balance(void **state)
{
  dt_app_translation_t *t = _translate("WhiteBalance = \"As Shot\", Temperature = 4000, Tint = 3");
  assert_int_equal(dt_app_translation_parts(t), 0);
  _verdict(t, "Température", DT_APP_VERDICT_LEFT);
  dt_app_translation_free(t);

  t = _translate("WhiteBalance = \"Custom\", IncrementalTemperature = 50, IncrementalTint = -10");
  assert_true(t->relative);
  dt_app_settings_t base, s;
  dt_app_settings_neutral(&base, &_camera);
  dt_app_translation_mix(t, 100, &base, &_camera, &s);
  const double warm = 1e6 / _camera.shown - 1e6 / s.v[DT_APP_SET_TEMPERATURE];
  dt_app_translation_free(t);
  // as far on the other side for the eye: what counts is 1 / K
  t = _translate("WhiteBalance = \"Custom\", IncrementalTemperature = -50");
  dt_app_translation_mix(t, 100, &base, &_camera, &s);
  const double cold = 1e6 / s.v[DT_APP_SET_TEMPERATURE] - 1e6 / _camera.shown;
  assert_true(warm > 20.0 && warm < 32.0);
  assert_float_equal(warm, cold, 3.0);
  dt_app_translation_free(t);

  t = _translate("Temperature = 4000, IncrementalTemperature = 50");
  assert_false(t->relative);
  dt_app_translation_free(t);
}

static void test_curves(void **state)
{
  dt_app_translation_t *t = _translate("ToneCurvePV2012 = { 0, 14, 70, 66, 190, 198, 255, 246 },"
                                       " ToneCurvePV2012Red = { 0, 0, 255, 255 }");
  assert_true(t->has_curve[DT_APP_CURVE_ALL]);
  assert_false(t->has_curve[DT_APP_CURVE_RED]);
  assert_int_equal(t->s.curve[0].count, 4);
  assert_float_equal(t->s.curve[0].y[0], 14 / 255.0, 1e-6);
  assert_float_equal(t->s.curve[0].x[1], 70 / 255.0, 1e-6);
  _verdict(t, "Courbe", DT_APP_VERDICT_KEPT);
  dt_app_translation_free(t);

  // more points than ours
  GString *text = g_string_new("ToneCurvePV2012 = { ");
  for(int i = 0; i <= 24; i++) g_string_append_printf(text, "%d, %d, ", i * 10, i * 9 + 10);
  g_string_append(text, "}");
  t = _translate(text->str);
  g_string_free(text, TRUE);
  assert_int_equal(t->s.curve[0].count, DT_APP_CURVE_POINTS);
  assert_float_equal(dt_app_curve_value(&t->s.curve[0], 100 / 255.0), 100 / 255.0, 0.01);
  assert_float_equal(t->s.curve[0].y[15], 226 / 255.0, 1e-6);
  _verdict(t, "Courbe", DT_APP_VERDICT_NEAR);
  dt_app_translation_free(t);

  // the sliders of the curve
  t = _translate("ParametricShadows = 40, ParametricHighlights = -40, ParametricDarks = 0,"
                 " ParametricLights = 0, ParametricShadowSplit = 25");
  const dt_app_curve_t *c = &t->s.curve[0];
  assert_true(dt_app_curve_value(c, 0.12) > 0.14);
  assert_true(dt_app_curve_value(c, 0.88) < 0.86);
  assert_float_equal(dt_app_curve_value(c, 0.5), 0.5, 0.01);
  for(int i = 1; i < c->count; i++) assert_true(c->y[i] >= c->y[i - 1]);
  dt_app_translation_free(t);
}

static void test_bad_curves(void **state)
{
  static const char *const bad[] =
  {
    "128, 160",                             // would be a flat gray
    "0, 0, 128, 100, 128, 200, 255, 255",   // two at the same place
    "0, 0, 192, 200, 64, 40, 255, 255",     // not in order
    "0, 0, 128, 300, 255, 255",
    "-5, 0, 128, 100, 255, 255",
    "0, 0, 300, 255",
  };
  for(int i = 0; i < G_N_ELEMENTS(bad); i++)
  {
    char *text = g_strdup_printf("ToneCurvePV2012 = { %s }, Contrast2012 = 5", bad[i]);
    dt_app_translation_t *t = _translate(text);
    if(t->has_curve[DT_APP_CURVE_ALL]) fail_msg("%s is put", bad[i]);
    assert_true(dt_app_curve_is_straight(&t->s.curve[0]));
    _verdict(t, "Courbe", DT_APP_VERDICT_LEFT);
    dt_app_translation_free(t);
    g_free(text);
  }
}

static void test_numbers(void **state)
{
  dt_app_translation_t *t = _translate("Exposure2012 = 0.20, Contrast2012 = -12, CameraProfile = \"v1.2 b\"");
  assert_string_equal(_line(t, "Exposition")->value, "0,20");
  assert_string_equal(_line(t, "Contraste")->value, "-12");
  assert_string_equal(_line(t, "Profil d’appareil")->value, "v1.2 b");
  dt_app_translation_free(t);
}

// a section that Lightroom shows as closed does nothing to its photo
static void test_sections_off(void **state)
{
  static const struct { const char *text, *label; } cases[] =
  {
    { "EnableToneCurve = false, ToneCurvePV2012 = { 0, 30, 255, 220 }, ParametricDarks = 20", "Courbe" },
    { "EnableColorAdjustments = false, HueAdjustmentRed = 10, SaturationAdjustmentBlue = -20",
      "Mélangeur de couleurs" },
    { "EnableSplitToning = false, SplitToningShadowHue = 200, SplitToningShadowSaturation = 30,"
      " ColorGradeMidtoneSat = 20", "Étalonnage" },
    { "EnableDetail = false, Sharpness = 60, LuminanceSmoothing = 20", "Détail" },
    { "EnableEffects = false, PostCropVignetteAmount = -30, GrainAmount = 25", "Effets" },
    { "EnableLensCorrections = false, LensProfileEnable = 1, AutoLateralCA = 1",
      "Correction de l’objectif" },
    { "EnableMaskGroupBasedCorrections = false, MaskGroupBasedCorrections = { \"a\" }", "Masques" },
  };
  for(int i = 0; i < G_N_ELEMENTS(cases); i++)
  {
    char *text = g_strconcat(cases[i].text, ", Contrast2012 = 5", NULL);
    dt_app_translation_t *t = _translate(text);
    if(dt_app_translation_parts(t) != 1u << dt_app_setting_part(DT_APP_SET_CONTRAST))
      fail_msg("%s", text);
    assert_int_equal(t->lines->len, 2);
    assert_string_equal(_line(t, cases[i].label)->value, "Section éteinte");
    dt_app_translation_free(t);
    // on, it counts
    char *on = strstr(text, "false");
    memcpy(on, "true ", 5);
    t = _translate(text);
    assert_true(t->lines->len > 1);
    for(guint k = 0; k < t->lines->len; k++)
      assert_string_not_equal(((dt_app_report_line_t *)g_ptr_array_index(t->lines, k))->value,
                              "Section éteinte");
    dt_app_translation_free(t);
    g_free(text);
  }
}

// what is written in a preset of this does not turn it off
static void test_applied_preset(void **state)
{
  dt_app_translation_t *t = _translate("AlreadyApplied = true, HasSettings = false, Contrast2012 = 5");
  assert_true(t->has[DT_APP_SET_CONTRAST]);
  dt_app_translation_free(t);
}

static void test_photo(void **state)
{
  dt_app_translation_t *t = _translate_as("HasCrop = true, CropTop = 0.1, CropAngle = 2,"
                                          " Exposure2012 = 1, RetouchInfo = { \"a\" }", TRUE);
  // the frame and the retouch have their own lines, made elsewhere
  assert_int_equal(t->lines->len, 1);
  dt_app_translation_free(t);
}

static void test_intensity(void **state)
{
  dt_app_translation_t *t = _translate("Contrast2012 = 30, Exposure2012 = 1, Vibrance = 80,"
                                       " SplitToningShadowHue = 215, SplitToningShadowSaturation = 20,"
                                       " ToneCurvePV2012 = { 0, 51, 255, 255 }");
  dt_app_settings_t base, s;
  dt_app_settings_neutral(&base, &_camera);
  base.v[DT_APP_SET_CONTRAST] = 10;
  base.v[DT_APP_SET_SHADOWS] = 33;
  dt_app_translation_mix(t, 0, &base, &_camera, &s);
  assert_memory_equal(&s, &base, sizeof(s));
  dt_app_translation_mix(t, 100, &base, &_camera, &s);
  assert_float_equal(s.v[DT_APP_SET_CONTRAST], 30, 1e-9);
  assert_float_equal(s.v[DT_APP_SET_SHADOWS], 33, 1e-9);
  assert_float_equal(s.curve[0].y[0], 0.2, 1e-6);
  dt_app_translation_mix(t, 50, &base, &_camera, &s);
  assert_float_equal(s.v[DT_APP_SET_CONTRAST], 20, 1e-9);
  assert_float_equal(s.v[DT_APP_SET_GRADE_HUE], 215, 1e-9);
  assert_float_equal(s.v[DT_APP_SET_GRADE_STRENGTH], 10, 1e-9);
  assert_float_equal(s.curve[0].y[0], 0.1, 1e-6);
  dt_app_translation_mix(t, 200, &base, &_camera, &s);
  assert_float_equal(s.v[DT_APP_SET_CONTRAST], 50, 1e-9);
  assert_float_equal(s.v[DT_APP_SET_VIBRANCE], 100, 1e-9);
  assert_float_equal(s.v[DT_APP_SET_EXPOSURE], 2, 1e-9);
  assert_float_equal(s.curve[0].y[0], 0.4, 1e-6);
  dt_app_translation_free(t);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(test_scales),
    cmocka_unit_test(test_old_process),
    cmocka_unit_test(test_report),
    cmocka_unit_test(test_balance),
    cmocka_unit_test(test_curves),
    cmocka_unit_test(test_bad_curves),
    cmocka_unit_test(test_numbers),
    cmocka_unit_test(test_sections_off),
    cmocka_unit_test(test_applied_preset),
    cmocka_unit_test(test_photo),
    cmocka_unit_test(test_intensity),
  };
  return cmocka_run_group_tests(tests, _setup, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
