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
 * cmocka unit tests for gui/app/prereglages/prereglages_store.c: the copies of
 * the presets, their names, and those put aside
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include <glib/gstdio.h>

#include "gui/app/prereglages/prereglages_store.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define OURS 5
#define LUA(title) "s = { title = \"" title "\", type = \"Develop\"," \
                   " value = { settings = { Contrast2012 = 12 } } }"

static char *_folder;

static int _setup(void **state)
{
  _folder = g_dir_make_tmp("store-XXXXXX", NULL);
  dt_app_presets_open(_folder);
  return 0;
}

static void _clear(const char *folder)
{
  GDir *dir = g_dir_open(folder, 0, NULL);
  const char *name;
  while(dir && (name = g_dir_read_name(dir)))
  {
    char *path = g_build_filename(folder, name, NULL);
    if(g_file_test(path, G_FILE_TEST_IS_DIR)) _clear(path);
    else g_unlink(path);
    g_free(path);
  }
  if(dir) g_dir_close(dir);
  g_rmdir(folder);
}

static int _teardown(void **state)
{
  dt_app_presets_close();
  _clear(_folder);
  g_free(_folder);
  return 0;
}

static char *_add(const char *text,
                  const char *file)
{
  dt_app_lr_error_t error;
  dt_app_preset_t *preset = dt_app_presets_add(text, strlen(text), file, &error);
  if(!preset) fail_msg("%s: %d", file, error);
  char *name = g_strdup(preset->name);
  dt_app_preset_unref(preset);
  return name;
}

static void _added(const char *text,
                   const char *file,
                   const char *expected)
{
  char *name = _add(text, file);
  assert_string_equal(name, expected);
  g_free(name);
}

static int _count(void)
{
  GPtrArray *all = dt_app_presets_list();
  const int count = all->len;
  g_ptr_array_unref(all);
  return count;
}

static void _restart(void)
{
  dt_app_presets_close();
  dt_app_presets_open(_folder);
}

static void test_provided(void **state)
{
  assert_int_equal(_count(), OURS);
  dt_app_preset_t *preset = dt_app_presets_find("Film chaud");
  assert_non_null(preset);
  assert_null(preset->path);
  assert_true(preset->t->has[DT_APP_SET_GRADE_HUE + 2]);
  assert_false(preset->t->has[DT_APP_SET_CONTRAST]);
  assert_false(dt_app_presets_remove(preset));
  dt_app_preset_unref(preset);
}

static void test_names(void **state)
{
  _added(LUA("Mer"), "a.lrtemplate", "Mer");
  _added(LUA("Mer"), "a.lrtemplate", "Mer 2");
  _added(LUA("MER"), "a.lrtemplate", "MER 3");
  _added(LUA("film chaud"), "a.lrtemplate", "film chaud 2");
  _added(LUA("a/b: ../c?"), "a.lrtemplate", "a/b: ../c?");
  _added(LUA("..\\n x  y "), "a.lrtemplate", ".. x y");
  _added(LUA(""), "/tmp/Mon preset.lrtemplate", "Mon preset");
  _added(LUA("éééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééé"),
         "a.lrtemplate", "éééééééééééééééééééééééééééééééééééééééééééééééééééééééééééé");
  assert_int_equal(_count(), OURS + 8);

  // the same ones after a start, under the same names
  GPtrArray *before = dt_app_presets_list();
  _restart();
  GPtrArray *after = dt_app_presets_list();
  assert_int_equal(before->len, after->len);
  for(guint i = 0; i < after->len; i++)
  {
    const dt_app_preset_t *a = g_ptr_array_index(before, i), *b = g_ptr_array_index(after, i);
    assert_string_equal(a->name, b->name);
  }
  g_ptr_array_unref(before);
  g_ptr_array_unref(after);
}

static void test_copy_is_the_original(void **state)
{
  const char *text = LUA("Copie") "\r\n";
  dt_app_lr_error_t error;
  dt_app_preset_t *preset = dt_app_presets_add(text, strlen(text), "x.LRTEMPLATE", &error);
  char *data = NULL;
  gsize size = 0;
  assert_true(g_file_get_contents(preset->path, &data, &size, NULL));
  assert_int_equal(size, strlen(text));
  assert_memory_equal(data, text, size);
  g_free(data);
  dt_app_preset_unref(preset);
}

static void test_refused(void **state)
{
  const int before = _count();
  dt_app_lr_error_t error;
  assert_null(dt_app_presets_add("x", 1, "a.jpg", &error));
  assert_null(dt_app_presets_add("x", 1, "a.xmp", &error));
  assert_int_equal(error, DT_APP_LR_DAMAGED);
  assert_int_equal(_count(), before);
  // the folder of the copies cannot be written: a file is in its place
  dt_app_presets_close();
  char *path = g_build_filename(_folder, "file", NULL);
  g_file_set_contents(path, "x", 1, NULL);
  dt_app_presets_open(path);
  assert_null(dt_app_presets_add(LUA("a"), strlen(LUA("a")), "a.lrtemplate", &error));
  assert_int_equal(error, DT_APP_LR_NOT_WRITTEN);
  g_free(path);
  _restart();
  assert_int_equal(_count(), before);
}

static void test_aside(void **state)
{
  _added(LUA("Rejeté"), "a.lrtemplate", "Rejeté");
  const int before = _count();
  dt_app_preset_t *preset = dt_app_presets_find("Rejeté");
  assert_true(dt_app_presets_remove(preset));
  assert_false(g_file_test(preset->path, G_FILE_TEST_EXISTS));
  assert_int_equal(_count(), before - 1);
  assert_false(dt_app_presets_remove(preset));
  // its name was taken in between
  _added(LUA("Rejeté"), "a.lrtemplate", "Rejeté");
  assert_true(dt_app_presets_bring_back(preset));
  assert_int_equal(_count(), before + 1);
  dt_app_preset_unref(preset);
  preset = dt_app_presets_find("Rejeté 2");
  assert_non_null(preset);
  assert_true(dt_app_presets_remove(preset));
  // too late
  _restart();
  assert_false(dt_app_presets_bring_back(preset));
  dt_app_preset_unref(preset);
}

static void test_pack(void **state)
{
  char *pack = g_dir_make_tmp("pack-XXXXXX", NULL);
  char *deep = g_build_filename(pack, "b", "c", NULL);
  g_mkdir_with_parents(deep, 0755);
  const char *const files[] = { "b/c/1.XMP", "a.lrtemplate", "read me.txt", "._a.xmp" };
  for(int i = 0; i < G_N_ELEMENTS(files); i++)
  {
    char *path = g_build_filename(pack, files[i], NULL);
    g_file_set_contents(path, "x", 1, NULL);
    g_free(path);
  }
  gboolean whole = FALSE;
  GPtrArray *found = dt_app_presets_in_folder(pack, &whole);
  assert_int_equal(found->len, 2);
  assert_true(whole);
  assert_true(g_str_has_suffix(g_ptr_array_index(found, 0), "a.lrtemplate"));
  g_ptr_array_unref(found);
  _clear(pack);
  g_free(deep);
  g_free(pack);
}

// what is left out of a pack is not left out in silence
static void test_huge_pack(void **state)
{
  char *pack = g_dir_make_tmp("pack-XXXXXX", NULL);
  gboolean whole;
  for(int i = 0; i <= 5000; i++)
  {
    char *path = g_strdup_printf("%s/%d.xmp", pack, i);
    g_file_set_contents(path, "x", 1, NULL);
    g_free(path);
    if(i != 4999) continue;
    GPtrArray *found = dt_app_presets_in_folder(pack, &whole);
    assert_int_equal(found->len, 5000);
    assert_true(whole);
    g_ptr_array_unref(found);
  }
  GPtrArray *found = dt_app_presets_in_folder(pack, &whole);
  assert_int_equal(found->len, 5000);
  assert_false(whole);
  g_ptr_array_unref(found);
  _clear(pack);
  g_free(pack);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(test_provided),
    cmocka_unit_test(test_names),
    cmocka_unit_test(test_copy_is_the_original),
    cmocka_unit_test(test_refused),
    cmocka_unit_test(test_aside),
    cmocka_unit_test(test_pack),
    cmocka_unit_test(test_huge_pack),
  };
  return cmocka_run_group_tests(tests, _setup, _teardown);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
