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
 * cmocka unit tests for gui/app/export/print_names.c and the place of a photo
 * on a page
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include "gui/app/export/print_job.h"
#include "gui/app/export/print_names.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static void _paper(const char *name,
                   const double width,
                   const double height,
                   const char *expected)
{
  char *text = dt_app_print_paper_text(name, width, height);
  assert_string_equal(text, expected);
  g_free(text);
}

static void _test_papers(void **state)
{
  _paper("A4", 210.0, 297.0, "A4 (21 × 29,7 cm)");
  _paper("iso_a3_297x420mm", 297.0, 420.0, "A3 (29,7 × 42 cm)");
  _paper("A3plus", 329.0, 483.0, "32,9 × 48,3 cm");
  _paper("A4.Borderless", 210.0, 297.0, "A4 sans bordure (21 × 29,7 cm)");
  _paper("na_letter_8.5x11in", 215.9, 279.4, "Lettre US (21,6 × 27,9 cm)");
  _paper("4x6 Photo Paper", 101.6, 152.4, "10,2 × 15,2 cm");
  _paper("B5", 182.0, 257.0, "B5 (18,2 × 25,7 cm)");
  _paper("A", 10.0, 10.0, "1 × 1 cm");
  _paper("", 100.0, 150.0, "10 × 15 cm");
}

#ifdef DT_APP_PRINT
static dt_app_print_t _on_a4(const double margin)
{
  dt_app_print_t print = { .imgid = 1 };
  print.info.printer.resolution = 300;
  print.info.paper.width = 210.0;
  print.info.paper.height = 297.0;
  dt_page_setup_t *page = &print.info.page;
  page->margin_top = page->margin_bottom = page->margin_left = page->margin_right = margin;
  return print;
}

// mm on the page, from its bottom left
static void _placed(const dt_images_box *page,
                    const double x,
                    const double y,
                    const double width,
                    const double height)
{
  const dt_image_pos *at = &page->box[0].print;
  const double mm = 25.4 / 300.0;
  assert_true(fabs(at->x * mm - x) < 0.2 && fabs(at->y * mm - y) < 0.2);
  assert_true(fabs(at->width * mm - width) < 0.2 && fabs(at->height * mm - height) < 0.2);
}

static void _test_layout(void **state)
{
  dt_images_box page;
  dt_app_print_t print = _on_a4(10.0);
  // as large as it can be: the page turns with the photo
  assert_true(dt_app_print_layout(&print, 3000, 2000, &page));
  assert_true(print.info.page.landscape);
  _placed(&page, 10.0, (210.0 - 277.0 / 1.5) / 2.0, 277.0, 277.0 / 1.5);
  assert_true(dt_app_print_layout(&print, 2000, 3000, &page));
  assert_false(print.info.page.landscape);
  _placed(&page, (210.0 - 277.0 / 1.5) / 2.0, 10.0, 277.0 / 1.5, 277.0);
  // a size, given in either direction, in the middle
  print.width = 15.0;
  print.height = 10.0;
  assert_true(dt_app_print_layout(&print, 2000, 3000, &page));
  _placed(&page, 55.0, 73.5, 100.0, 150.0);
  assert_true(dt_app_print_layout(&print, 3000, 2000, &page));
  _placed(&page, 73.5, 55.0, 150.0, 100.0);
  // exactly the place that is left, and a little more
  print.width = 27.7;
  print.height = 19.0;
  assert_true(dt_app_print_layout(&print, 3000, 2000, &page));
  print.width = 27.9;
  assert_false(dt_app_print_layout(&print, 3000, 2000, &page));
  // nothing left, no photo, no paper
  print = _on_a4(105.0);
  assert_false(dt_app_print_layout(&print, 3000, 2000, &page));
  print = _on_a4(10.0);
  assert_false(dt_app_print_layout(&print, 0, 0, &page));
  print.info.paper.width = 0.0;
  assert_false(dt_app_print_layout(&print, 3000, 2000, &page));
  // the whole sheet
  print = _on_a4(0.0);
  assert_true(dt_app_print_layout(&print, 2970, 2100, &page));
  _placed(&page, 0.0, 0.0, 297.0, 210.0);
}
#endif

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_papers),
#ifdef DT_APP_PRINT
    cmocka_unit_test(_test_layout),
#endif
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
