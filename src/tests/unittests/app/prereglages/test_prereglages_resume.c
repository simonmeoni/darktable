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
 * cmocka unit tests for gui/app/prereglages/prereglages_resume.c: the albums of
 * a folder, the crop, and the files that are not to be written over
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include <glib/gstdio.h>

#include "gui/app/prereglages/prereglages_resume.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static void _album(const char *top,
                   const char *photo,
                   const char *expected)
{
  char *album = dt_app_resume_album(top, photo);
  assert_string_equal(album, expected);
  g_free(album);
}

static void test_albums(void **state)
{
  _album("/a/Voyages", "/a/Voyages/1.cr2", "Voyages");
  _album("/a/Voyages", "/a/Voyages/Islande/1.cr2", "Voyages|Islande");
  _album("/a/Voyages", "/a/Voyages/Japon/Kyoto/1.cr2", "Voyages|Japon|Kyoto");
  // these two letters mean something to darktable
  _album("/a/Voyages", "/a/Voyages/Rome, 2019|été/1.cr2", "Voyages|Rome- 2019-été");
}

static dt_app_lr_file_t *_settings(const char *lines)
{
  char *text = g_strdup_printf("s = { title = \"a\", type = \"Develop\","
                               " value = { settings = { %s } } }", lines);
  dt_app_lr_error_t error = DT_APP_LR_OK;
  dt_app_lr_file_t *file = dt_app_lr_parse(text, strlen(text), "a.lrtemplate", &error);
  g_free(text);
  assert_non_null(file);
  return file;
}

#define CROP "HasCrop = true, CropLeft = 0.1, CropTop = 0.2, CropRight = 0.7, CropBottom = 0.9"

static void test_crop(void **state)
{
  dt_app_lr_file_t *file = _settings(CROP);
  dt_app_frame_t f;
  assert_true(dt_app_resume_frame(file, 6000, 4000, ORIENTATION_NONE, &f));
  assert_float_equal(f.left, 0.1, 1e-9);
  assert_float_equal(f.top, 0.2, 1e-9);
  assert_float_equal(f.right, 0.7, 1e-9);
  assert_float_equal(f.bottom, 0.9, 1e-9);
  assert_float_equal(f.angle, 0.0, 1e-9);
  // a photo held upright: what is at its left in the file is at its bottom
  assert_true(dt_app_resume_frame(file, 6000, 4000, ORIENTATION_ROTATE_CCW_90_DEG, &f));
  assert_float_equal(f.left, 0.2, 1e-9);
  assert_float_equal(f.top, 0.3, 1e-9);
  assert_float_equal(f.right, 0.9, 1e-9);
  assert_float_equal(f.bottom, 0.9, 1e-9);
  dt_app_lr_file_free(file);
}

static void test_turned(void **state)
{
  dt_app_lr_file_t *file = _settings(CROP ", CropAngle = 10");
  dt_app_frame_t f;
  assert_true(dt_app_resume_frame(file, 6000, 4000, ORIENTATION_NONE, &f));
  // by hand, with the formulas of develop/lightroom.c
  const double a = 10.0 * M_PI / 180.0;
  const double w = 6000 * cos(a) + 4000 * sin(a), h = 6000 * sin(a) + 4000 * cos(a);
  assert_float_equal(f.left, (-2400 * cos(a) - 1200 * sin(a)) / w + 0.5, 1e-9);
  assert_float_equal(f.top, (2400 * sin(a) - 1200 * cos(a)) / h + 0.5, 1e-9);
  assert_float_equal(f.right, (1200 * cos(a) + 1600 * sin(a)) / w + 0.5, 1e-9);
  assert_float_equal(f.bottom, (-1200 * sin(a) + 1600 * cos(a)) / h + 0.5, 1e-9);
  assert_float_equal(f.angle, 10.0, 1e-9);
  dt_app_lr_file_free(file);
}

static void test_no_crop(void **state)
{
  const char *const lines[] = { "Contrast2012 = 3, CropLeft = 0.2", "HasCrop = false, CropLeft = 0.2",
                                "HasCrop = true, CropLeft = 0.8, CropRight = 0.2" };
  for(int i = 0; i < G_N_ELEMENTS(lines); i++)
  {
    dt_app_lr_file_t *file = _settings(lines[i]);
    dt_app_frame_t f;
    assert_false(dt_app_resume_frame(file, 6000, 4000, ORIENTATION_NONE, &f));
    dt_app_lr_file_free(file);
  }
}

static void test_taken(void **state)
{
  static const char *const ours = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\" xmlns:darktable=\"http://darktable.sf.net/\"/>";
  static const char *const theirs = "<x:xmpmeta xmlns:crs=\"http://ns.adobe.com/\"/>";
  static const char *const cut = "<x:xmpmeta xmlns:darktable=\"http://darktable.sf.net/\"><rdf:RDF";
  static const struct { const char *name, *text; gboolean taken; } cases[] =
  {
    { "a.xmp", "theirs", FALSE },
    { "a.cr2.xmp", "ours", FALSE },
    { "a.cr2.xmp", "theirs", TRUE },
    { "A.CR2.XMP", "theirs", TRUE },
    { "a_02.cr2.xmp", "theirs", TRUE },
    { "ab.cr2.xmp", "theirs", FALSE },
    { "a.cr2.xmp", "cut", TRUE },
    { "a_02.cr2.xmp", "cut", TRUE },
    { "a.cr2.xmp", "", FALSE },
  };
  char *folder = g_dir_make_tmp("resume-XXXXXX", NULL);
  char *photo = g_build_filename(folder, "a.cr2", NULL);
  for(int i = 0; i < G_N_ELEMENTS(cases); i++)
  {
    char *path = g_build_filename(folder, cases[i].name, NULL);
    g_file_set_contents(path, !strcmp(cases[i].text, "ours") ? ours
                        : !strcmp(cases[i].text, "theirs") ? theirs
                        : !strcmp(cases[i].text, "cut") ? cut : "", -1, NULL);
    assert_int_equal(dt_app_resume_obstacle(photo) != NULL, cases[i].taken);
    g_unlink(path);
    g_free(path);
  }
  assert_null(dt_app_resume_obstacle(photo));
  g_rmdir(folder);
  g_free(photo);
  g_free(folder);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(test_albums),
    cmocka_unit_test(test_crop),
    cmocka_unit_test(test_turned),
    cmocka_unit_test(test_no_crop),
    cmocka_unit_test(test_taken),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
