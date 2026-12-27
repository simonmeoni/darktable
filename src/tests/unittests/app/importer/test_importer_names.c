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
 * cmocka unit tests for gui/app/importer/importer_names.c: the fields of the
 * import sheet
 */

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include <cmocka.h>

#include "gui/app/importer/importer_names.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define PICTURES "/home/moi/Pictures"

static void _is(char *found, const char *expected)
{
  if(expected)
  {
    assert_non_null(found);
    assert_string_equal(found, expected);
  }
  else
    assert_null(found);
  g_free(found);
}

static void _test_folder_text(void **state)
{
  _is(dt_app_import_folder_text(PICTURES "/2026/2026-12-26", PICTURES),
      "Images / 2026 / 2026-12-26");
  _is(dt_app_import_folder_text(PICTURES, PICTURES), "Images");
  _is(dt_app_import_folder_text(PICTURES "2/a", PICTURES), PICTURES "2/a");
  _is(dt_app_import_folder_text("/Volumes/Photos/été", PICTURES), "/Volumes/Photos/été");
}

static void _test_folder_path(void **state)
{
  _is(dt_app_import_folder_path("Images / 2026 / 2026-12-26", PICTURES),
      PICTURES "/2026/2026-12-26");
  _is(dt_app_import_folder_path(" Images/2026/Noël à la mer ", PICTURES),
      PICTURES "/2026/Noël à la mer");
  _is(dt_app_import_folder_path("Vacances", PICTURES), PICTURES "/Vacances");
  _is(dt_app_import_folder_path("Images", PICTURES), PICTURES);
  _is(dt_app_import_folder_path("/Volumes/Photos/été", PICTURES), "/Volumes/Photos/été");
  char *home = g_strconcat(g_get_home_dir(), "/Photos", NULL);
  _is(dt_app_import_folder_path("~/Photos", PICTURES), home);
  g_free(home);
  _is(dt_app_import_folder_path("  ", PICTURES), NULL);
  _is(dt_app_import_folder_path("/", PICTURES), NULL);
  _is(dt_app_import_folder_path("Images / .. / autre", PICTURES), NULL);
  _is(dt_app_import_folder_path("~autre/x", PICTURES), NULL);
}

static void _test_day(void **state)
{
  _is(dt_app_import_folder_of_day(PICTURES, 2026, 2, 3), PICTURES "/2026/2026-02-03");
  _is(dt_app_import_album_of_day(12, 26), "Import du 26 décembre");
  _is(dt_app_import_album_of_day(1, 1), "Import du 1er janvier");
}

static void _test_album(void **state)
{
  _is(dt_app_import_album_name("  Bord de mer "), "Bord de mer");
  _is(dt_app_import_album_name("a|b, c"), "a-b- c");
  _is(dt_app_import_album_name("   "), NULL);
}

static void _test_preset(void **state)
{
  _is(dt_app_import_preset_text("Film|Été"), "Film / Été");
  _is(dt_app_import_preset_text("_l10n_darktable|_l10n_examples|x"), NULL);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_folder_text), cmocka_unit_test(_test_folder_path),
    cmocka_unit_test(_test_day), cmocka_unit_test(_test_album), cmocka_unit_test(_test_preset),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
