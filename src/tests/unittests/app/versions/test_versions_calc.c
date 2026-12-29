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
 * cmocka unit tests for gui/app/versions/versions_calc.c: settings copied from
 * one photo to another, and what a step of the session is called
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include "gui/app/versions/versions_calc.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define ALL_PARTS ((1u << DT_APP_PARTS) - 1)

// a Canon EOS 5D Mark II, and a Sony with another light
static const double _canon_matrix[4][3] = { { 0.4716, 0.0603, -0.0830 },
                                            { -0.7798, 1.5474, 0.2480 },
                                            { -0.1496, 0.1937, 0.6651 },
                                            { 0.0, 0.0, 0.0 } };
static const double _sony_matrix[4][3] = { { 0.5271, -0.0712, -0.0347 },
                                           { -0.6153, 1.3653, 0.2763 },
                                           { -0.1601, 0.2366, 0.7242 },
                                           { 0.0, 0.0, 0.0 } };
static const double _canon_shot[3] = { 2.1, 1.0, 1.55 };
static const double _sony_shot[3] = { 1.6, 1.0, 2.4 };

static dt_app_camera_t _canon, _sony, _tiff;

static int _setup(void **state)
{
  const double one[3] = { 1.0, 1.0, 1.0 };
  dt_app_camera_init(&_canon, _canon_matrix, _canon_shot);
  dt_app_camera_init(&_sony, _sony_matrix, _sony_shot);
  dt_app_camera_init(&_tiff, NULL, one);
  return 0;
}

// as the panel shows an untouched photo
static dt_app_settings_t _start(const dt_app_camera_t *camera)
{
  dt_app_settings_t s;
  dt_app_settings_neutral(&s, camera);
  for(int i = 0; i < DT_APP_SETTINGS; i++) s.v[i] = dt_app_setting_default(i, camera);
  return s;
}

static void _test_changed(void **state)
{
  dt_app_settings_t s = _start(&_canon);
  for(int g = 0; g < DT_APP_GROUPS; g++) assert_false(dt_app_copy_changed(g, &s, &_canon));
  s.v[DT_APP_SET_LENS] = 0.0;
  assert_true(dt_app_copy_changed(DT_APP_GROUP_OPTICS, &s, &_canon));
  s.v[DT_APP_SET_TINT] = 4.0;
  assert_true(dt_app_copy_changed(DT_APP_GROUP_COLOR, &s, &_canon));
  assert_false(dt_app_copy_changed(DT_APP_GROUP_LIGHT, &s, &_canon));
  dt_app_curve_add(&s.curve[DT_APP_CURVE_RED], 0.5f, 0.7f);
  assert_true(dt_app_copy_changed(DT_APP_GROUP_CURVE, &s, &_canon));
  // a color without strength does nothing
  s.v[DT_APP_SET_GRADE_HUE] = 120.0;
  assert_false(dt_app_copy_changed(DT_APP_GROUP_GRADING, &s, &_canon));

  // that of a TIFF is no correction
  s = _start(&_tiff);
  assert_false(dt_app_copy_changed(DT_APP_GROUP_OPTICS, &s, &_tiff));
  s.v[DT_APP_SET_LENS] = 1.0;
  assert_true(dt_app_copy_changed(DT_APP_GROUP_OPTICS, &s, &_tiff));
}

static void _test_only_the_parts(void **state)
{
  dt_app_settings_t from = _start(&_canon), to = _start(&_canon);
  from.v[DT_APP_SET_EXPOSURE] = 1.0;
  from.v[DT_APP_SET_VIBRANCE] = 20.0;
  dt_app_curve_add(&from.curve[DT_APP_CURVE_ALL], 0.5f, 0.7f);
  to.v[DT_APP_SET_CONTRAST] = 30.0;
  to.v[DT_APP_SET_GRAIN] = 12.0;
  dt_app_copy_onto(&from, &_canon, 1u << DT_APP_PART_EXPOSURE | 1u << DT_APP_PART_CONTRAST,
                   &_canon, &to);
  assert_float_equal(to.v[DT_APP_SET_EXPOSURE], 1.0, 0.0);
  // zero is copied too
  assert_float_equal(to.v[DT_APP_SET_CONTRAST], 0.0, 0.0);
  assert_float_equal(to.v[DT_APP_SET_VIBRANCE], 0.0, 0.0);
  assert_float_equal(to.v[DT_APP_SET_GRAIN], 12.0, 0.0);
  assert_true(dt_app_curve_is_straight(&to.curve[DT_APP_CURVE_ALL]));
  dt_app_copy_onto(&from, &_canon, 1u << DT_APP_PART_CURVE, &_canon, &to);
  assert_false(dt_app_curve_is_straight(&to.curve[DT_APP_CURVE_ALL]));
}

static void _test_same_camera_is_the_same(void **state)
{
  dt_app_settings_t from = _start(&_canon), to = _start(&_canon);
  for(int i = 0; i < DT_APP_SETTINGS; i++)
  {
    const dt_app_setting_info_t *info = dt_app_setting_info(i);
    from.v[i] = info->max == 1.0 ? 1.0 : info->min + info->step * (i + 2);
  }
  dt_app_copy_onto(&from, &_canon, ALL_PARTS, &_canon, &to);
  assert_memory_equal(&from, &to, sizeof(from));
}

static void _test_white_balance_of_another_camera(void **state)
{
  // untouched: that of the other photo, whatever its numbers
  dt_app_settings_t from = _start(&_canon), to = _start(&_sony);
  to.v[DT_APP_SET_TEMPERATURE] = 3000.0;
  to.v[DT_APP_SET_TINT] = 12.0;
  dt_app_copy_onto(&from, &_canon, ALL_PARTS, &_sony, &to);
  assert_float_equal(to.v[DT_APP_SET_TEMPERATURE], _sony.shown, 0.0);
  assert_float_equal(to.v[DT_APP_SET_TINT], 0.0, 0.0);
  assert_true(dt_app_part_is_neutral(DT_APP_PART_WHITE_BALANCE, &to, &_sony));

  // a temperature that was chosen is one of the light: the same number
  from.v[DT_APP_SET_TEMPERATURE] = 7000.0;
  dt_app_copy_onto(&from, &_canon, ALL_PARTS, &_sony, &to);
  assert_float_equal(to.v[DT_APP_SET_TEMPERATURE], 7000.0, 0.0);

  // the number of the other photo by chance: it was chosen all the same
  from.v[DT_APP_SET_TEMPERATURE] = _sony.shown;
  dt_app_copy_onto(&from, &_canon, ALL_PARTS, &_sony, &to);
  assert_float_equal(to.v[DT_APP_SET_TEMPERATURE], _sony.shown, 0.0);
}

static void _test_white_balance_raw_and_tiff(void **state)
{
  // the TIFF is developed already: only the shift makes sense, warmer stays
  // warmer by as much for the eye (mired)
  const dt_app_camera_t *way[2][2] = { { &_canon, &_tiff }, { &_tiff, &_sony } };
  for(int i = 0; i < 2; i++)
  {
    const dt_app_camera_t *a = way[i][0], *b = way[i][1];
    for(int sign = -1; sign < 2; sign += 2)
    {
      dt_app_settings_t from = _start(a), to = _start(b);
      from.v[DT_APP_SET_TEMPERATURE] = a->shown + sign * 500.0;
      from.v[DT_APP_SET_TINT] = 10.0;
      dt_app_copy_onto(&from, a, ALL_PARTS, b, &to);
      const double t = to.v[DT_APP_SET_TEMPERATURE];
      assert_true(sign > 0 ? t > b->shown : t < b->shown);
      assert_float_equal(1e6 / t - 1e6 / b->shown,
                         1e6 / from.v[DT_APP_SET_TEMPERATURE] - 1e6 / a->shown, 1.5);
      assert_float_equal(fmod(t, 50.0), 0.0, 1e-9);
      assert_float_equal(to.v[DT_APP_SET_TINT], 10.0, 0.0);
    }
    dt_app_settings_t from = _start(a), to = _start(b);
    from.v[DT_APP_SET_TEMPERATURE] = 10000.0;
    dt_app_copy_onto(&from, a, ALL_PARTS, b, &to);
    assert_true(to.v[DT_APP_SET_TEMPERATURE] <= 10000.0);
  }
}

static void _test_optics_of_another_kind(void **state)
{
  // at its start on a raw is "yes", on a TIFF "no": each keeps its own
  dt_app_settings_t from = _start(&_canon), to = _start(&_tiff);
  to.v[DT_APP_SET_LENS] = 1.0;
  dt_app_copy_onto(&from, &_canon, ALL_PARTS, &_tiff, &to);
  assert_float_equal(to.v[DT_APP_SET_LENS], 0.0, 0.0);
  assert_float_equal(to.v[DT_APP_SET_FRINGES], 0.0, 0.0);
  from = _start(&_tiff);
  to = _start(&_canon);
  dt_app_copy_onto(&from, &_tiff, ALL_PARTS, &_canon, &to);
  assert_float_equal(to.v[DT_APP_SET_LENS], 1.0, 0.0);
  from.v[DT_APP_SET_LENS] = 1.0;
  to.v[DT_APP_SET_LENS] = 0.0;
  dt_app_copy_onto(&from, &_tiff, ALL_PARTS, &_canon, &to);
  assert_float_equal(to.v[DT_APP_SET_LENS], 1.0, 0.0);
}

static dt_app_moment_t _moment(void)
{
  dt_app_moment_t m;
  memset(&m, 0, sizeof(m));
  m.s = _start(&_canon);
  m.camera = _canon;
  return m;
}

static void _test_labels(void **state)
{
  const dt_app_moment_t before = _moment();
#define SAYS(change, text)                                                      \
  {                                                                             \
    dt_app_moment_t m = before;                                                 \
    change;                                                                     \
    assert_string_equal(dt_app_moment_label(&before, &m), text);                \
  }
  SAYS(m.s.v[DT_APP_SET_EXPOSURE] = 1.0, "Exposition");
  SAYS(m.s.v[DT_APP_SET_BW] = 1.0, "Noir et blanc");
  SAYS(m.s.v[DT_APP_SET_PROFILE] = 2.0, "Profil");
  SAYS(m.s.v[DT_APP_SET_TEMPERATURE] = 7000.0, "Balance des blancs");
  SAYS(m.s.v[DT_APP_SET_TINT] = 7.0, "Balance des blancs");
  // the name of the slider alone would not tell which color
  SAYS(m.s.v[DT_APP_SET_MIX_HUE + 3] = 7.0, "Mélangeur de couleurs");
  SAYS(m.s.v[DT_APP_SET_GRADE_STRENGTH] = 7.0, "Étalonnage");
  SAYS(m.s.v[DT_APP_SET_EXPOSURE] = 1.0; m.s.v[DT_APP_SET_CONTRAST] = 1.0, "Lumière");
  SAYS(m.s.v[DT_APP_SET_EXPOSURE] = 1.0; m.s.v[DT_APP_SET_GRAIN] = 1.0, "Plusieurs réglages");
  SAYS(dt_app_curve_add(&m.s.curve[1], 0.5f, 0.7f), "Courbe");
  SAYS(m.off[DT_APP_GROUP_LIGHT] = TRUE, "Section coupée ou remise");
  SAYS(m.frame = 3, "Cadre");
  SAYS(m.retouch = 3; m.spots = 1, "Tache corrigée");
  SAYS(m.retouch = 3, "Correction modifiée");
  SAYS(m.masks = 3; m.mask_count = 1, "Masque ajouté");
  SAYS(m.masks = 3, "Masque modifié");
  SAYS(m.skin = 3, "Peau");
  SAYS(m.others = 3, "Réglé dans darktable");
  SAYS(m.negative = 3; m.others = 3; m.s.v[DT_APP_SET_TINT] = 7.0, "Négatif");
  // not a thing in it that the app can name
  SAYS(, "Réglé dans darktable");
#undef SAYS
  // the other way
  dt_app_moment_t from = _moment(), to = _moment();
  from.s.v[DT_APP_SET_EXPOSURE] = 1.0;
  assert_string_equal(dt_app_moment_label(&from, &to), "Réglage remis à zéro");
  from = to;
  from.retouch = 1;
  from.spots = 2;
  to.spots = 1;
  assert_string_equal(dt_app_moment_label(&from, &to), "Correction supprimée");
  from = to;
  from.masks = 1;
  from.mask_count = 2;
  to.mask_count = 1;
  assert_string_equal(dt_app_moment_label(&from, &to), "Masque supprimé");
}

static void _test_numbers(void **state)
{
  gboolean picture = FALSE;
  static const struct { const char *name, *other; int number; gboolean picture; } names[] =
  {
    { "scan.png", "scan_01.png", 1, TRUE },
    { "scan.png", "scan_1.png", 1, TRUE },
    { "scan.png", "scan_001.png.xmp", 1, FALSE },
    { "scan.png", "SCAN_01.PNG", 1, TRUE },
    { "Scan.PNG", "scan_12.png.XMP", 12, FALSE },
    { "scan.png", "scan_104.png.dtdata", 104, FALSE },
    { "scan.png", "scan_01.jpg", -1, TRUE },
    { "scan.png", "scan.png.xmp", -1, FALSE },
    { "scan.png", "scan_a1.png", -1, TRUE },
    { "scan.png", "scan_1a.png", -1, TRUE },
    { "scan.png", "scan_.png", -1, TRUE },
    { "scan.png", "scan_+1.png", -1, TRUE },
    { "scan.png", "scan_01_02.png", -1, TRUE },
    { "scan_01.png", "scan_01_02.png", 2, TRUE },
    { "scan.png", "scan01.png", -1, TRUE },
    { "scan.png", "scan_99999999999999999999.png", -1, TRUE },
    { "scan", "scan_3.xmp", 3, FALSE },
    { "\u00c9t\u00e9.a.tif", "\u00e9t\u00e9.a_07.TIF", 7, TRUE },
    { "\u00e9.tif", "e\u0301_07.tif", 7, TRUE },
  };
  for(int i = 0; i < G_N_ELEMENTS(names); i++)
  {
    print_message("%s %s\n", names[i].name, names[i].other);
    assert_int_equal(dt_app_version_number(names[i].name, names[i].other, &picture),
                     names[i].number);
    assert_int_equal(picture, names[i].picture);
  }
}

static void _test_xmp(void **state)
{
#define XMP(attributes, elements)                                                         \
  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">"     \
  "<rdf:RDF><rdf:Description " attributes ">" elements "</rdf:Description></rdf:RDF></x:xmpmeta>"
#define IS(xmp, photo)                                                                    \
  {                                                                                       \
    char *found = dt_app_version_xmp_of(xmp, strlen(xmp));                                \
    if(photo) assert_string_equal(found, (const char *)photo);                            \
    else assert_null(found);                                                              \
    g_free(found);                                                                        \
  }
  IS(XMP("xmpMM:DerivedFrom=\"a &amp; b.png\" darktable:app_version_of=\"0\"", ""), "a & b.png");
  IS(XMP("", "<xmpMM:DerivedFrom>a.png</xmpMM:DerivedFrom>"
             "<darktable:app_version_of>0</darktable:app_version_of>"), "a.png");
  IS(XMP("xmpMM:DerivedFrom=\"a.png\"", ""), NULL);
  IS(XMP("darktable:app_version_of=\"0\"", ""), NULL);
  IS("not a .xmp", NULL);
  IS("", NULL);
#undef IS
#undef XMP
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_changed),
    cmocka_unit_test(_test_only_the_parts),
    cmocka_unit_test(_test_same_camera_is_the_same),
    cmocka_unit_test(_test_white_balance_of_another_camera),
    cmocka_unit_test(_test_white_balance_raw_and_tiff),
    cmocka_unit_test(_test_optics_of_another_kind),
    cmocka_unit_test(_test_labels),
    cmocka_unit_test(_test_numbers),
    cmocka_unit_test(_test_xmp),
  };
  return cmocka_run_group_tests(tests, _setup, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
