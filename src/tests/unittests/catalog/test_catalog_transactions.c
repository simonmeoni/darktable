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
 * cmocka unit tests for the transactions of common/database.c that several
 * threads start and end at the same moment: they share one, and none may write
 * outside of it.
 */
#include <stdarg.h>
#include <stddef.h>
#include <setjmp.h>
#include <cmocka.h>

#include "catalog_fixture.h"
#include "common/database.h"

#define THREADS 8
#define TURNS 4000

static gint _outside;

static gboolean _in_transaction(void)
{
  return !sqlite3_get_autocommit(dt_database_get(darktable.db));
}

static gpointer _write(gpointer data)
{
  sqlite3 *db = dt_database_get(darktable.db);
  for(int i = 0; i < TURNS; i++)
  {
    dt_database_start_transaction(darktable.db);
    // a BEGIN that failed, or a COMMIT that came late, shows between the rows
    for(int row = 0; row < 3; row++)
    {
      if(!_in_transaction()) g_atomic_int_inc(&_outside);
      sqlite3_exec(db, "INSERT INTO memory.trx VALUES (1)", NULL, NULL, NULL);
    }
    dt_database_release_transaction(darktable.db);
  }
  return NULL;
}

static void test_shared(void **state)
{
  sqlite3 *db = dt_database_get(darktable.db);
  assert_int_equal(sqlite3_exec(db, "CREATE TABLE memory.trx (n INTEGER)", NULL, NULL, NULL), SQLITE_OK);
  assert_false(_in_transaction());

  GThread *threads[THREADS];
  for(int i = 0; i < THREADS; i++) threads[i] = g_thread_new("trx", _write, NULL);
  for(int i = 0; i < THREADS; i++) g_thread_join(threads[i]);

  assert_int_equal(g_atomic_int_get(&_outside), 0);
  assert_false(_in_transaction());

  // the counter is back at 0: the next one is the outermost again
  dt_database_start_transaction(darktable.db);
  assert_true(_in_transaction());
  dt_database_release_transaction(darktable.db);
  assert_false(_in_transaction());

  sqlite3_stmt *stmt;
  sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM memory.trx", -1, &stmt, NULL);
  assert_int_equal(sqlite3_step(stmt), SQLITE_ROW);
  assert_int_equal(sqlite3_column_int(stmt, 0), THREADS * TURNS * 3);
  sqlite3_finalize(stmt);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(test_shared),
  };
  return cmocka_run_group_tests(tests, dt_test_catalog_setup, dt_test_catalog_teardown);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
