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
 * cmocka unit tests for common/undo.c in the app: what is kept when a photo is
 * opened, what a refusal is decided on before a step moves, and that nothing
 * of this changes outside the app.
 */

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>

#include <cmocka.h>

#include "common/darktable.h"
#include "common/undo.h"
#include "control/conf.h"
#include "gui/gtk.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static int _freed;

static void _count(gpointer data)
{
  _freed++;
}

static void _nothing(gpointer user_data,
                     const dt_undo_type_t type,
                     const dt_undo_data_t data,
                     const dt_undo_action_t action,
                     GList **imgs)
{
}

// dt_app_shell_active()
static void _set_app(const gboolean app)
{
  dt_conf_set_bool("app/advanced_mode", !app);
}

static int _setup(void **state)
{
  darktable.conf = calloc(1, sizeof(dt_conf_t));
  dt_pthread_mutex_init(&darktable.conf->mutex);
  darktable.conf->table = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
  darktable.conf->override_entries = g_hash_table_new(g_str_hash, g_str_equal);
  darktable.gui = calloc(1, sizeof(dt_gui_gtk_t));
  *state = dt_undo_init();
  _freed = 0;
  return 0;
}

static int _teardown(void **state)
{
  dt_undo_t *undo = *state;
  dt_undo_cleanup(undo);
  free(undo);
  free(darktable.gui);
  darktable.gui = NULL;
  g_hash_table_destroy(darktable.conf->table);
  g_hash_table_destroy(darktable.conf->override_entries);
  dt_pthread_mutex_destroy(&darktable.conf->mutex);
  free(darktable.conf);
  darktable.conf = NULL;
  return 0;
}

static void _add(dt_undo_t *undo,
                 const dt_undo_type_t type)
{
  dt_undo_record(undo, NULL, type, NULL, _nothing, _count);
}

static void _add_group(dt_undo_t *undo,
                       const dt_undo_type_t marker,
                       const dt_undo_type_t type)
{
  dt_undo_start_group(undo, marker);
  _add(undo, type);
  dt_undo_end_group(undo);
}

static dt_undo_type_t _next(dt_undo_t *undo)
{
  return dt_undo_next_type(undo, DT_UNDO_DEVELOP, DT_ACTION_UNDO);
}

static void test_kept_in_the_app(void **state)
{
  dt_undo_t *undo = *state;
  _set_app(TRUE);
  _add_group(undo, DT_UNDO_APP_SETTINGS, DT_UNDO_APP_SETTINGS);
  _add(undo, DT_UNDO_HISTORY);
  assert_int_equal(_next(undo), DT_UNDO_HISTORY);
  dt_undo_clear(undo, DT_UNDO_DEVELOP);
  assert_int_equal(_freed, 1);
  assert_int_equal(_next(undo), DT_UNDO_APP_SETTINGS);
  assert_int_equal(g_list_length(undo->undo_list), 3);
}

static void test_cleared_outside(void **state)
{
  dt_undo_t *undo = *state;
  _set_app(FALSE);
  _add_group(undo, DT_UNDO_APP_SETTINGS, DT_UNDO_APP_SETTINGS);
  dt_undo_clear(undo, DT_UNDO_DEVELOP);
  assert_int_equal(_freed, 1);
  assert_int_equal(_next(undo), DT_UNDO_NONE);
  assert_null(undo->undo_list);
}

static void test_seen_from_both_views(void **state)
{
  assert_true(DT_UNDO_DEVELOP & DT_UNDO_APP_SETTINGS);
  assert_true(DT_UNDO_LIGHTTABLE & DT_UNDO_APP_SETTINGS);
}

// what will move, not what the group was opened for
static void test_type_inside_a_group(void **state)
{
  dt_undo_t *undo = *state;
  _set_app(TRUE);
  _add(undo, DT_UNDO_LT_HISTORY);
  dt_undo_start_group(undo, DT_UNDO_RATINGS);
  _add(undo, DT_UNDO_APP_SETTINGS);
  _add(undo, DT_UNDO_COLORLABELS);
  dt_undo_end_group(undo);
  // the step before the group is not part of it
  assert_int_equal(_next(undo), DT_UNDO_APP_SETTINGS | DT_UNDO_COLORLABELS);
  // one of another kind only
  assert_int_equal(dt_undo_next_type(undo, DT_UNDO_LT_HISTORY, DT_ACTION_UNDO), DT_UNDO_LT_HISTORY);
  assert_int_equal(dt_undo_next_type(undo, DT_UNDO_DEVELOP, DT_ACTION_REDO), DT_UNDO_NONE);
}

static void test_type_of_an_empty_group(void **state)
{
  dt_undo_t *undo = *state;
  _set_app(TRUE);
  _add(undo, DT_UNDO_LT_HISTORY);
  dt_undo_start_group(undo, DT_UNDO_RATINGS);
  dt_undo_end_group(undo);
  assert_int_equal(_next(undo), DT_UNDO_RATINGS);
}

int main(int argc,
         char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test_setup_teardown(test_kept_in_the_app, _setup, _teardown),
    cmocka_unit_test_setup_teardown(test_cleared_outside, _setup, _teardown),
    cmocka_unit_test_setup_teardown(test_seen_from_both_views, _setup, _teardown),
    cmocka_unit_test_setup_teardown(test_type_inside_a_group, _setup, _teardown),
    cmocka_unit_test_setup_teardown(test_type_of_an_empty_group, _setup, _teardown),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
