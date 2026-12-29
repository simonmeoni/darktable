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
 * cmocka unit tests for gui/app/revue/revue_proposals.c: what is proposed from
 * what a search found.
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include "gui/app/revue/revue_proposals.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define W 3000
#define H 2000

static void _add(dt_app_defects_t *d, const float score, const float contrast, const float radius,
                 const int count, const float *points)
{
  d->list = g_renew(dt_app_defect_t, d->list, d->count + 1);
  dt_app_defect_t *one = d->list + d->count++;
  *one = (dt_app_defect_t){ .score = score, .contrast = contrast, .radius = radius / H, .cover = radius / H,
                            .count = count };
  one->points = g_new(float, 2 * count);
  for(int i = 0; i < count; i++)
  {
    one->points[2 * i] = points[2 * i] / W;
    one->points[2 * i + 1] = points[2 * i + 1] / H;
  }
  one->x = one->points[0];
  one->y = one->points[1];
}

static dt_app_proposals_t *_new(const gboolean negative)
{
  dt_app_defects_t *d = g_new0(dt_app_defects_t, 1);
  const float scratch[] = { 500, 100, 501, 900, 500, 1800 };
  const float hair[] = { 1000, 1000, 1100, 1050, 1090, 1150 };
  _add(d, 0.99f, 60, 6, 1, (float[]){ 2000, 300 });
  _add(d, 0.98f, 60, 3, 3, scratch);
  _add(d, 0.97f, -60, 3, 3, hair);
  _add(d, 0.96f, -60, 1.2f, 1, (float[]){ 700, 320 });
  _add(d, 0.001f, 60, 6, 1, (float[]){ 100, 100 });
  return dt_app_proposals_new(d, DT_APP_SEARCH_SCAN, negative, W, H);
}

static const dt_app_filter_t _all = { 0.5f, TRUE, TRUE, { TRUE, TRUE, TRUE }, 0.0f };

static void _test_filter(void **state)
{
  dt_app_proposals_t *p = _new(FALSE);
  dt_app_proposals_update(p, &_all, NULL);
  assert_int_equal(p->shown, 4);
  assert_int_equal(p->shapes[DT_APP_SHAPE_SPOT], 2);
  assert_int_equal(p->shapes[DT_APP_SHAPE_HAIR], 1);
  assert_int_equal(p->shapes[DT_APP_SHAPE_SCRATCH], 1);
  assert_false(p->list[4].shown);

  dt_app_filter_t f = _all;
  f.dark = FALSE;
  dt_app_proposals_update(p, &f, NULL);
  assert_true(p->shown == 2 && p->list[0].shown && p->list[1].shown);
  f = _all;
  f.smallest = 3.0f;
  dt_app_proposals_update(p, &f, NULL);
  assert_true(p->shown == 3 && !p->list[3].shown);
  f = _all;
  f.shapes[DT_APP_SHAPE_SCRATCH] = FALSE;
  dt_app_proposals_update(p, &f, NULL);
  assert_int_equal(p->shown, 3);
  assert_int_equal(p->shapes[DT_APP_SHAPE_SCRATCH], 1);

  // what was refused stays so when the slider goes and comes back
  p->list[0].refused = TRUE;
  f = _all;
  f.light = FALSE;
  dt_app_proposals_update(p, &f, NULL);
  assert_int_equal(p->refused, 0);
  dt_app_proposals_update(p, &_all, NULL);
  assert_int_equal(p->refused, 1);
  dt_app_proposals_free(p);
}

// a light dust is dark on the film
static void _test_negative(void **state)
{
  dt_app_proposals_t *p = _new(TRUE);
  assert_false(p->list[0].light);
  assert_true(p->list[2].light);
  dt_app_proposals_free(p);
  // converted since: what is light on screen is not the same any more
  p = _new(TRUE);
  const gboolean light = p->list[0].light;
  assert_false(dt_app_proposals_turn(p, FALSE));
  assert_true(dt_app_proposals_turn(p, TRUE));
  assert_int_equal(p->list[0].light, !light);
  assert_false(dt_app_proposals_turn(p, TRUE));
  dt_app_proposals_free(p);
}

static void _test_corrected(void **state)
{
  dt_app_proposals_t *p = _new(FALSE);
  dt_app_correction_t c = dt_app_proposal_correction(p, 1);
  assert_true(c.count == 3 && c.auto_source && c.radius * H > 3.9f);
  // it only crosses the scratch
  float at[2] = { 501.0f / W, 900.0f / H };
  dt_app_correction_t crossing = { .count = 1, .points = at, .radius = 10.0f / H };
  GList *list = g_list_append(NULL, &crossing);
  dt_app_proposals_update(p, &_all, list);
  assert_int_equal(p->shown, 4);
  list = g_list_append(list, &c);
  dt_app_proposals_update(p, &_all, list);
  assert_int_equal(p->shown, 3);
  assert_int_equal(p->done, 1);
  assert_int_equal(p->shapes[DT_APP_SHAPE_SCRATCH], 0);
  assert_ptr_equal(dt_app_proposal_covered(p, 1, list), &c);
  g_list_free(list);
  // undone
  dt_app_proposals_cover(p, NULL);
  dt_app_proposals_update(p, &_all, NULL);
  assert_int_equal(p->shown, 4);
  dt_app_proposals_free(p);
}

static void _test_walk(void **state)
{
  dt_app_proposals_t *p = _new(FALSE);
  dt_app_proposals_update(p, &_all, NULL);
  int n = 0;
  int *walk = dt_app_proposals_walk(p, &n);
  assert_int_equal(n, 4);
  // the scratch begins in the first row, the second goes from right to left
  const int expected[] = { 1, 0, 3, 2 };
  for(int i = 0; i < n; i++) assert_int_equal(walk[i], expected[i]);
  g_free(walk);
  dt_app_proposals_free(p);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_filter),
    cmocka_unit_test(_test_negative),
    cmocka_unit_test(_test_corrected),
    cmocka_unit_test(_test_walk),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
