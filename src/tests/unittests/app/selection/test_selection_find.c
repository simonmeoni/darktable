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
 * cmocka unit tests for gui/app/selection/selection_find.c: is it that photo,
 * and which folder was moved. The library itself is tried by
 * src/tests/gui/test_lot9_tri.py.
 */

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include <cmocka.h>

#include "gui/app/selection/selection_find.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define DATE "2026:12:26 10:11:12"

static void _test_same_photo(void **state)
{
  assert_true(dt_app_same_photo("IMG_1.CR2", DATE, "IMG_1.CR2", DATE));
  assert_true(dt_app_same_photo("IMG_1.CR2", DATE, "mer.cr2", DATE));
  // the counter of the camera went round: another photo of the same name
  assert_false(dt_app_same_photo("IMG_1.CR2", DATE, "IMG_1.CR2", "2027:01:01 00:00:00"));
  assert_false(dt_app_same_photo("IMG_1.CR2", DATE, "IMG_1.JPG", DATE));
  // a scan has no date
  assert_true(dt_app_same_photo("scan 1.tif", DATE, "scan 1.tif", ""));
  assert_false(dt_app_same_photo("scan 1.tif", DATE, "scan 2.tif", ""));
}

static void _roots(const char *from, const char *to, const char *old_root, const char *new_root)
{
  char *found_old = NULL, *found_new = NULL;
  dt_app_moved_roots(from, to, &found_old, &found_new);
  assert_string_equal(found_old, old_root);
  assert_string_equal(found_new, new_root);
  g_free(found_old);
  g_free(found_new);
}

static void _test_roots(void **state)
{
  _roots("/a/b/2026/mer", "/c/2026/mer", "/a/b", "/c");
  _roots("/a/2026/mer", "/a/2026/plage", "/a/2026/mer", "/a/2026/plage");
  _roots("/a/2026/mer", "/a/2027/mer", "/a/2026", "/a/2027");
  _roots("/2026/mer", "/disque/2026/mer", "", "/disque");
  _roots("/a/grande mer", "/b/mer", "/a/grande mer", "/b/mer");
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_same_photo), cmocka_unit_test(_test_roots),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
