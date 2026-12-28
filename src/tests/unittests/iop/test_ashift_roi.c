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
 * cmocka unit tests for the areas iop/ashift.c computes: one that is a single
 * pixel wide or high must come to an end, and the others stay what they were.
 */

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <unistd.h>

#include <cmocka.h>

#include "iop/ashift.c"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static dt_iop_ashift_data_t data = { .rotation = 5.0f, .lensshift_v = 0.1f,
                                     .f_length_kb = DEFAULT_F_LENGTH, .orthocorr = 100.0f,
                                     .aspect = 1.0f, .cr = 1.0f, .cb = 1.0f };

static dt_dev_pixelpipe_iop_t _piece(const int width,
                                     const int height)
{
  dt_dev_pixelpipe_iop_t piece = { .data = &data };
  piece.buf_in = (dt_iop_roi_t){ 0, 0, width, height, 1.0f };
  modify_roi_out(NULL, &piece, &piece.buf_out, &piece.buf_in);
  return piece;
}

static void test_one_pixel(void **state)
{
#ifndef _WIN32
  // a loop without an end is a failure, not a wait
  alarm(20);
#endif
  dt_dev_pixelpipe_iop_t piece = _piece(300, 200);
  const dt_iop_roi_t asked[] = { { 40, 30, 1, 50, 1.0f }, { 40, 30, 50, 1, 1.0f }, { 40, 30, 1, 1, 1.0f } };
  for(int i = 0; i < 3; i++)
  {
    dt_iop_roi_t got = { 0 };
    modify_roi_in(NULL, &piece, &asked[i], &got);
    assert_true(got.width >= 4 && got.width <= 300);
    assert_true(got.height >= 4 && got.height <= 200);
  }
#ifndef _WIN32
  alarm(0);
#endif
}

static void test_other_areas(void **state)
{
  // the corners decide: an area and the one a pixel larger differ by a pixel
  dt_dev_pixelpipe_iop_t piece = _piece(300, 200);
  dt_iop_roi_t last = { 0 };
  for(int size = 2; size < 60; size++)
  {
    const dt_iop_roi_t asked = { 60, 60, size, size, 1.0f };
    dt_iop_roi_t got = { 0 };
    modify_roi_in(NULL, &piece, &asked, &got);
    assert_true(got.width >= size && got.width >= last.width && got.width < size + 20);
    last = got;
  }
}

int main(int argc, char *argv[])
{
  // the interpolation is a preference
  darktable.conf = calloc(1, sizeof(dt_conf_t));
  dt_conf_init(darktable.conf, "/nonexistent/darktablerc", FALSE, NULL);
  const struct CMUnitTest tests[] = { cmocka_unit_test(test_one_pixel),
                                      cmocka_unit_test(test_other_areas) };
  return cmocka_run_group_tests(tests, NULL, NULL);
}
// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
