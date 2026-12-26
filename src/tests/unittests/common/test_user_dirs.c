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
 * cmocka unit tests for the default user directories: the app must never
 * share its library, settings or cache with an installed darktable.
 */

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include <cmocka.h>

#include <glib/gstdio.h>

#include "common/darktable.h"
#include "common/file_location.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static void test_config_dir_is_separate(void **state)
{
  assert_true(dt_loc_init_user_config_dir(NULL));
  char *name = g_path_get_basename(darktable.configdir);
  assert_string_equal(name, "darktable-retouche");
  g_free(name);
}

static void test_cache_dir_is_separate(void **state)
{
  assert_true(dt_loc_init_user_cache_dir(NULL));
  char *name = g_path_get_basename(darktable.cachedir);
  assert_string_equal(name, "darktable-retouche");
  g_free(name);
}

static void test_darktable_dirs_are_untouched(void **state)
{
  char *config = g_build_filename(g_get_user_config_dir(), "darktable", NULL);
  char *cache = g_build_filename(g_get_user_cache_dir(), "darktable", NULL);
  assert_false(g_file_test(config, G_FILE_TEST_EXISTS));
  assert_false(g_file_test(cache, G_FILE_TEST_EXISTS));
  g_free(config);
  g_free(cache);
}

int main(int argc, char *argv[])
{
  // glib reads these once, so set them before any other call
  char *root = g_dir_make_tmp("dt-user-dirs-XXXXXX", NULL);
  char *config = g_build_filename(root, "config", NULL);
  char *cache = g_build_filename(root, "cache", NULL);
  g_setenv("XDG_CONFIG_HOME", config, TRUE);
  g_setenv("XDG_CACHE_HOME", cache, TRUE);

  const struct CMUnitTest tests[] = {
    cmocka_unit_test(test_config_dir_is_separate),
    cmocka_unit_test(test_cache_dir_is_separate),
    cmocka_unit_test(test_darktable_dirs_are_untouched),
  };
  const int failed = cmocka_run_group_tests(tests, NULL, NULL);

  g_rmdir(darktable.configdir);
  g_rmdir(darktable.cachedir);
  g_rmdir(config);
  g_rmdir(cache);
  g_rmdir(root);
  g_free(config);
  g_free(cache);
  g_free(root);
  return failed;
}
