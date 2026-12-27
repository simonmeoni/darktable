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
 * cmocka unit tests for gui/app/export/export_names.c: names, sizes and
 * weights of what is exported
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include "gui/app/export/export_names.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static void _folders(const char *const *names, const char *const *expected, const int n)
{
  char **found = dt_app_export_folder_names(names, n);
  assert_int_equal(g_strv_length(found), n);
  for(int i = 0; i < n; i++) assert_string_equal(found[i], expected[i]);
  g_strfreev(found);
}

static void _test_folders(void **state)
{
  const char *names[] = { "Été", "a/b", "a:b", "été", "Mer", "Mer (2)", "mer", "Mer.", "..", ".x", "" };
  const char *expected[] = { "Été", "a-b", "a-b (2)", "été (2)", "Mer", "Mer (2)", "mer (3)",
                             "Mer (4)", "Album", "x", "Album (2)" };
  _folders(names, expected, G_N_ELEMENTS(names));
  // "\n" would break the lines of our own files too
  const char *odd[] = { "a\nb", "E\xcc\x81te\xcc\x81", "a\\b" };
  const char *clean[] = { "a-b", "Été", "a\\b" };
  _folders(odd, clean, G_N_ELEMENTS(odd));
}

static void _test_long_names(void **state)
{
  GString *text = g_string_new(NULL);
  for(int i = 0; i < 300; i++) g_string_append(text, "é");
  const char *names[] = { text->str, text->str };
  char **found = dt_app_export_folder_names(names, 2);
  for(int i = 0; i < 2; i++)
  {
    assert_true(strlen(found[i]) <= 200);
    assert_true(g_utf8_validate(found[i], -1, NULL));
  }
  assert_string_not_equal(found[0], found[1]);
  g_strfreev(found);
  char *name = dt_app_export_file_name("{nom}_web", text->str, 12, 300);
  assert_true(strlen(name) <= 200);
  assert_true(g_utf8_validate(name, -1, NULL));
  assert_true(g_str_has_prefix(name, "012_é"));
  g_free(name);
  g_string_free(text, TRUE);
}

static void _file(const char *pattern, const char *photo, const int rank, const int count,
                  const char *expected)
{
  char *name = dt_app_export_file_name(pattern, photo, rank, count);
  assert_string_equal(name, expected);
  g_free(name);
}

static void _test_files(void **state)
{
  _file("{nom}_tirage", "MER_0412.CR2", 0, 4, "MER_0412_tirage");
  _file("{nom}_tirage", "MER_0412.CR2", 3, 4, "03_MER_0412_tirage");
  _file("{nom}", "a.b.jpg", 12, 1200, "0012_a.b");
  _file("Mer {nom} {nom}", "x.jpg", 0, 1, "Mer x x");
  _file("Mer", "x.jpg", 0, 1, "Mer");
  // never a folder, never hidden, never without a name
  _file("../{nom}", "x.jpg", 0, 1, "-x");
  _file("", "x.jpg", 0, 1, "x");
  _file("  ", "sans", 0, 1, "sans");
  _file(".{nom}", "x.jpg", 0, 1, "x");
}

static void _test_sizes(void **state)
{
  int w = -1, h = -1;
  dt_app_export_size_t size = { .unit = DT_APP_EXPORT_ORIGINAL };
  dt_app_export_box(&size, FALSE, &w, &h);
  assert_int_equal(w, 0);
  assert_int_equal(h, 0);
  size = (dt_app_export_size_t){ .unit = DT_APP_EXPORT_PIXELS, .pixels = 2048, .border = 1 };
  dt_app_export_box(&size, TRUE, &w, &h);
  assert_int_equal(w, 2048);
  assert_int_equal(h, 2048);
  assert_int_equal(dt_app_export_border(&size), 0);
  size = (dt_app_export_size_t){ .unit = DT_APP_EXPORT_CM, .width = 30, .height = 20, .dpi = 300 };
  dt_app_export_box(&size, FALSE, &w, &h);
  assert_int_equal(w, 3543);
  assert_int_equal(h, 2362);
  dt_app_export_box(&size, TRUE, &w, &h);
  assert_int_equal(w, 2362);
  assert_int_equal(h, 3543);
  size.border = 1;
  assert_int_equal(dt_app_export_border(&size), 118);
  dt_app_export_box(&size, FALSE, &w, &h);
  assert_int_equal(w, 3543 - 236);
  assert_int_equal(h, 2362 - 236);
  // a border as wide as the paper leaves something to print
  size.border = 15;
  dt_app_export_box(&size, FALSE, &w, &h);
  assert_true(w > 0 && h > 0);
}

static void _test_weights(void **state)
{
  dt_app_export_size_t size = { .unit = DT_APP_EXPORT_ORIGINAL };
  assert_true(dt_app_export_weight(&size, DT_APP_EXPORT_TIFF16, 6000, 4000) == 144000000);
  size = (dt_app_export_size_t){ .unit = DT_APP_EXPORT_CM, .width = 30, .height = 20, .dpi = 300 };
  // 3 x 2 on a paper of 3 x 2: the whole paper
  const uint64_t paper = dt_app_export_weight(&size, DT_APP_EXPORT_TIFF16, 6000, 4000);
  assert_true(paper > 49000000 && paper < 51000000);
  assert_true(dt_app_export_weight(&size, DT_APP_EXPORT_TIFF16, 600, 400) == paper);
  size = (dt_app_export_size_t){ .unit = DT_APP_EXPORT_PIXELS, .pixels = 2048 };
  const uint64_t web = dt_app_export_weight(&size, DT_APP_EXPORT_JPEG85, 6000, 4000);
  assert_true(web > 500000 && web < 1500000);
  // never enlarged for the web
  assert_true(dt_app_export_weight(&size, DT_APP_EXPORT_TIFF16, 600, 400) == 600 * 400 * 6);
  assert_true(dt_app_export_weight(&size, DT_APP_EXPORT_JPEG85, 0, 0) == 0);
}

static void _test_folder_text(void **state)
{
  char *text = dt_app_export_folder_text("/home/moi/Pictures/Exports/Mer", "/home/moi/Pictures");
  assert_string_equal(text, "Exports / Mer");
  g_free(text);
  text = dt_app_export_folder_text("/home/moi/Pictures/2026", "/home/moi/Pictures");
  assert_string_equal(text, "Images / 2026");
  g_free(text);
  text = dt_app_export_folder_text("/Volumes/Cle", "/home/moi/Pictures");
  assert_string_equal(text, "/Volumes/Cle");
  g_free(text);
}

static void _test_size_parse(void **state)
{
  dt_app_export_size_t size = { .border = 1.0 };
  assert_true(dt_app_export_size_parse("60 × 40 cm à 240 dpi", &size));
  assert_true(size.unit == DT_APP_EXPORT_CM && size.width == 60.0 && size.height == 40.0
              && size.dpi == 240 && size.border == 1.0);
  assert_true(dt_app_export_size_parse("29,7x21", &size));
  assert_true(fabs(size.width - 29.7) < 1e-9 && size.height == 21.0 && size.dpi == 300);
  assert_true(dt_app_export_size_parse("3000 px", &size));
  assert_true(size.unit == DT_APP_EXPORT_PIXELS && size.pixels == 3000);
  static const char *const bad[] = { "", "grand", "0", "3", "30 cm", "0 x 20", "4000 x 3000 px",
                                     "30 x 20 x 300 x 2", "30 x 20, 9000 dpi", "900 x 600",
                                     "99999999999999999999999" };
  for(int i = 0; i < G_N_ELEMENTS(bad); i++) assert_false(dt_app_export_size_parse(bad[i], &size));
  assert_int_equal(size.pixels, 3000);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_size_parse), cmocka_unit_test(_test_folders), cmocka_unit_test(_test_long_names),
    cmocka_unit_test(_test_files), cmocka_unit_test(_test_sizes),
    cmocka_unit_test(_test_weights), cmocka_unit_test(_test_folder_text),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
