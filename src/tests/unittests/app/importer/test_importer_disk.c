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
 * cmocka unit tests for gui/app/importer/importer_disk.c: which disks are
 * cards, from what the kernel says of them
 */

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include <glib/gstdio.h>

#include "gui/app/importer/importer_disk.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static char *_top;

static void _write(const char *name, const char *text)
{
  char *path = g_build_filename(_top, name, NULL), *parent = g_path_get_dirname(path);
  assert_int_equal(g_mkdir_with_parents(parent, 0755), 0);
  assert_true(g_file_set_contents(path, text, -1, NULL));
  g_free(parent);
  g_free(path);
}

static dt_app_media_t _media(const char *name)
{
  char *path = g_build_filename(_top, name, NULL);
  const dt_app_media_t media = dt_app_disk_media_of_block(path);
  g_free(path);
  return media;
}

static void _remove(const char *path)
{
  GDir *dir = g_dir_open(path, 0, NULL);
  for(const char *name = dir ? g_dir_read_name(dir) : NULL; name; name = g_dir_read_name(dir))
  {
    char *inside = g_build_filename(path, name, NULL);
    _remove(inside);
    g_free(inside);
  }
  if(dir) g_dir_close(dir);
  g_remove(path);
}

static void _test_blocks(void **state)
{
#ifdef _WIN32
  skip();
#endif
  _top = g_dir_make_tmp("importer-disk-XXXXXX", NULL);
  assert_non_null(_top);
  _write("sda/removable", "0\n");
  _write("sda/sda2/partition", "2\n");
  _write("sdb/removable", "1\n");
  _write("sdb/sdb1/partition", "1\n");
  _write("mmcblk0/removable", "0\n");
  _write("mmcblk0/device/type", "SD\n");
  _write("mmcblk0/mmcblk0p1/partition", "1\n");
  _write("mmcblk1/removable", "0\n");
  _write("mmcblk1/device/type", "MMC\n");
  _write("dm-0/removable", "0\n");
  assert_int_equal(_media("sda/sda2"), DT_APP_MEDIA_FIXED);
  assert_int_equal(_media("sdb"), DT_APP_MEDIA_REMOVABLE);
  assert_int_equal(_media("sdb/sdb1"), DT_APP_MEDIA_REMOVABLE);
  // the card of a built-in reader, and the memory soldered in a computer
  assert_int_equal(_media("mmcblk0/mmcblk0p1"), DT_APP_MEDIA_REMOVABLE);
  assert_int_equal(_media("mmcblk1"), DT_APP_MEDIA_FIXED);
  // an encrypted disk may be on a stick
  assert_int_equal(_media("dm-0"), DT_APP_MEDIA_UNKNOWN);
  assert_int_equal(_media("nothing"), DT_APP_MEDIA_UNKNOWN);
  _remove(_top);
  g_free(_top);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = { cmocka_unit_test(_test_blocks) };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
