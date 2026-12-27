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
 * cmocka unit tests for gui/app/albums/albums_names.c: albums as tags
 */

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include <cmocka.h>

#include "gui/app/albums/albums_names.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static void _tag(const char *text, const char *beside, const char *expected)
{
  const char *why = NULL;
  char *found = dt_app_album_tag(text, beside, &why);
  if(expected)
  {
    assert_non_null(found);
    assert_string_equal(found, expected);
    assert_null(why);
  }
  else
  {
    assert_null(found);
    assert_non_null(why);
  }
  g_free(found);
}

static void _test_shown(void **state)
{
  assert_null(dt_app_album_folder("albums|Mer"));
  assert_null(dt_app_album_folder("places|France|Mer"));
  char *folder = dt_app_album_folder("albums|Séries|Mer");
  assert_string_equal(folder, "Séries");
  g_free(folder);
  folder = dt_app_album_folder("albums|Séries|2026|Mer");
  assert_string_equal(folder, "Séries / 2026");
  g_free(folder);
  assert_string_equal(dt_app_album_title("albums|Séries|Mer d’hiver"), "Mer d’hiver");
}

static void _test_typed(void **state)
{
  _tag("Été à la mer", NULL, "albums|Été à la mer");
  _tag("  Mer ", "albums|Séries|Autre", "albums|Séries|Mer");
  _tag("Mer", "albums|Autre", "albums|Mer");
  _tag("Séries / Mer", "albums|Tirages|Autre", "albums|Séries|Mer");
  _tag("Mes albums / Mer", "albums|Séries|Mer", "albums|Mer");
  // the characters that mean something to tags or to files
  _tag("a|b, c", NULL, "albums|a-b- c");
  _tag("10/12", NULL, "albums|10/12");
  _tag("..", NULL, "albums|..");
  // e and its accent, two characters, as the Finder writes them
  _tag("E\xcc\x81te\xcc\x81", NULL, "albums|Été");
}

static void _test_refused(void **state)
{
  _tag("", NULL, NULL);
  _tag("   ", NULL, NULL);
  _tag("Séries /  / Mer", NULL, NULL);
  _tag("Séries / ", NULL, NULL);
  _tag("Soldes 100%", NULL, NULL);
  _tag("Tout*", NULL, NULL);
  _tag("\xff", NULL, NULL);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_shown), cmocka_unit_test(_test_typed), cmocka_unit_test(_test_refused),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
