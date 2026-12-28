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
 * cmocka unit tests for gui/app/export/export_file.c, export_check.c and
 * export_pixels.c: exported files get a name once they are whole, and never
 * the one of another file
 */

#include <errno.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <tiffio.h>

#include <cmocka.h>

#include "common/darktable.h"
#include "gui/app/export/export_check.h"
#include "gui/app/export/export_file.h"
#include "gui/app/export/export_pixels.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

static char *_top, *_journal;

static char *_path(const char *name)
{
  return g_build_filename(_top, name, NULL);
}

static void _write(const char *path, const char *text)
{
  assert_true(g_file_set_contents(path, text, -1, NULL));
}

static void _holds(const char *name, const char *expected)
{
  char *path = _path(name), *text = NULL;
  const gboolean there = g_file_get_contents(path, &text, NULL, NULL);
  assert_int_equal(there, expected != NULL);
  if(expected) assert_string_equal(text, expected);
  g_free(text);
  g_free(path);
}

static int _setup(void **state)
{
  _top = g_dir_make_tmp("app-export-XXXXXX", NULL);
  _journal = _path("journal");
  return _top ? 0 : -1;
}

static void _erase(const char *path)
{
  GDir *dir = g_dir_open(path, 0, NULL);
  const char *name;
  while(dir && (name = g_dir_read_name(dir)))
  {
    char *inside = g_build_filename(path, name, NULL);
    _erase(inside);
    g_free(inside);
  }
  if(dir) g_dir_close(dir);
  g_remove(path);
}

static int _teardown(void **state)
{
  _erase(_top);
  g_free(_top);
  g_free(_journal);
  return 0;
}

static char *_publish(const char *folder, const char *name, const gboolean two)
{
  int error = 0;
  char *hidden = dt_app_export_hidden_new(folder, _journal, &error);
  assert_non_null(hidden);
  char *photo = g_build_filename(hidden, "a.tif", NULL), *xmp = g_build_filename(hidden, "a.xmp", NULL);
  _write(photo, "photo");
  _write(xmp, "xmp");
  const char *files[] = { two ? xmp : photo, two ? photo : NULL, NULL };
  const char *endings[] = { two ? ".xmp" : ".tif", two ? ".tif" : NULL, NULL };
  char *found = dt_app_export_publish(files, folder, name, endings, &error);
  dt_app_export_hidden_end(hidden, _journal);
  assert_false(g_file_test(hidden, G_FILE_TEST_EXISTS));
  assert_false(g_file_test(_journal, G_FILE_TEST_EXISTS));
  g_free(photo);
  g_free(xmp);
  g_free(hidden);
  char *base = found ? g_path_get_basename(found) : NULL;
  g_free(found);
  return base;
}

static void _named(const char *folder, const char *name, const gboolean two, const char *expected)
{
  char *found = _publish(folder, name, two);
  assert_string_equal(found, expected);
  g_free(found);
}

static void _test_names(void **state)
{
  char *folder = _path("Exports/Été");
  _named(folder, "MER", FALSE, "MER.tif");
  _holds("Exports/Été/MER.tif", "photo");
  char *mine = _path("Exports/Été/MER_1.tif");
  _write(mine, "a file of the user");
  _named(folder, "MER", FALSE, "MER_2.tif");
  _holds("Exports/Été/MER_1.tif", "a file of the user");
  // both take the same number, though only one of them is taken
  char *other = _path("Exports/Été/VAG.xmp");
  _write(other, "settings of the user");
  _named(folder, "VAG", TRUE, "VAG_1.tif");
  _holds("Exports/Été/VAG.xmp", "settings of the user");
  _holds("Exports/Été/VAG_1.xmp", "xmp");
  _holds("Exports/Été/VAG.tif", NULL);
  // even a link that leads nowhere is not ours to replace
  char *lost = _path("Exports/Été/LIEN.tif");
  assert_int_equal(symlink("nowhere", lost), 0);
  _named(folder, "LIEN", FALSE, "LIEN_1.tif");
  _holds("nowhere", NULL);
  g_free(lost);
  g_free(other);
  g_free(mine);
  g_free(folder);
}

static void _test_refused(void **state)
{
  int error = 0;
  char *file = _path("un fichier"), *folder = g_build_filename(file, "Exports", NULL);
  _write(file, "x");
  assert_null(dt_app_export_hidden_new(folder, _journal, &error));
  assert_int_equal(error, ENOTDIR);
  assert_false(g_file_test(_journal, G_FILE_TEST_EXISTS));
  // a disk that has no such folder yet has room all the same
  char *later = _path("pas/encore");
  assert_true(dt_app_export_space(later) == dt_app_export_space(_top)
              || dt_app_export_space(later) > 0);
  assert_false(g_file_test(later, G_FILE_TEST_EXISTS));
  g_free(later);
  g_free(folder);
  g_free(file);
}

static void _test_killed(void **state)
{
  int error = 0;
  char *folder = _path("tué");
  char *hidden = dt_app_export_hidden_new(folder, _journal, &error);
  char *half = g_build_filename(hidden, "half.tif", NULL);
  _write(half, "half");
  // a journal that lies must not make us erase anything
  char *mine = _path("mes photos"), *photo = g_build_filename(mine, "a.jpg", NULL);
  g_mkdir(mine, 0777);
  _write(photo, "photo of the user");
  char *text = NULL;
  assert_true(g_file_get_contents(_journal, &text, NULL, NULL));
  char *uri = g_filename_to_uri(mine, NULL, NULL);
  char *more = g_strdup_printf("%s%s\nn’importe quoi\n", text, uri);
  _write(_journal, more);
  dt_app_export_clean(_journal);
  assert_false(g_file_test(hidden, G_FILE_TEST_EXISTS));
  _holds("mes photos/a.jpg", "photo of the user");
  g_unlink(_journal);
  g_free(more);
  g_free(uri);
  g_free(text);
  g_free(photo);
  g_free(mine);
  g_free(half);
  g_free(hidden);
  g_free(folder);
}

static gboolean _may_say(const char *text)
{
  char *path = _path("metadata");
  _write(path, text);
  const gboolean may = dt_app_export_may_say_place(path);
  g_free(path);
  return may;
}

static void _test_place(void **state)
{
  assert_true(_may_say("no metadata was written again"));
  assert_false(_may_say("GPSLatitude in the pixels <x:xmpmeta xmlns:x=\"a\">title</x:xmpmeta> GPSL"));
  assert_true(_may_say("<x:xmpmeta exif:GPSLatitude=\"1\"></x:xmpmeta>"));
  assert_true(_may_say("<x:xmpmeta></x:xmpmeta> <x:xmpmeta photoshop:City=\"a\"></x:xmpmeta>"));
  assert_true(_may_say("<x:xmpmeta without its end"));
  assert_true(dt_app_export_may_say_place("/nowhere"));
}

#define W 61
#define H 40

static void _write_tiff(const char *path, const uint16_t *pixels)
{
  TIFF *tiff = TIFFOpen(path, "wl");
  assert_non_null(tiff);
  TIFFSetField(tiff, TIFFTAG_IMAGEWIDTH, W);
  TIFFSetField(tiff, TIFFTAG_IMAGELENGTH, H);
  TIFFSetField(tiff, TIFFTAG_BITSPERSAMPLE, 16);
  TIFFSetField(tiff, TIFFTAG_SAMPLESPERPIXEL, 3);
  TIFFSetField(tiff, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_RGB);
  TIFFSetField(tiff, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
  for(int y = 0; y < H; y++)
  {
    uint16_t row[3 * W];
    for(int x = 0; x < W; x++) memcpy(row + 3 * x, pixels + 4 * (W * y + x), 6);
    TIFFWriteScanline(tiff, row, y, 0);
  }
  TIFFClose(tiff);
}

static char *_find(char *file, const gsize size, const void *what, const gsize length)
{
  for(gsize i = 0; i + length <= size; i++)
    if(!memcmp(file + i, what, length)) return file + i;
  return NULL;
}

static void _test_check(void **state)
{
  uint16_t pixels[4 * W * H];
  for(int i = 0; i < 4 * W * H; i++) pixels[i] = i * 7;
  char *sum = dt_app_export_checksum(pixels, W, H, 16);
  char *path = _path("a.tif"), *detail = NULL;
  _write_tiff(path, pixels);
  assert_true(dt_app_export_check(path, DT_APP_EXPORT_TIFF16, W, H, sum, &detail));
  assert_null(detail);
  assert_false(dt_app_export_check(path, DT_APP_EXPORT_TIFF16, W + 1, H, sum, &detail));
  assert_non_null(detail);
  g_clear_pointer(&detail, g_free);

  // the title does not touch the pixels
  assert_true(dt_app_export_sign(path, DT_APP_EXPORT_TIFF16, "Mer & <vent>", "Zoé"));
  assert_true(dt_app_export_check(path, DT_APP_EXPORT_TIFF16, W, H, sum, &detail));
  char *file = NULL;
  gsize size = 0;
  assert_true(g_file_get_contents(path, &file, &size, NULL));
  assert_non_null(_find(file, size, "Mer &amp; &lt;vent&gt;", 22));

  // one bit of one pixel, then half a file
  char *at = _find(file, size, pixels, 6);
  assert_non_null(at);
  at[3] ^= 1;
  g_file_set_contents(path, file, size, NULL);
  assert_false(dt_app_export_check(path, DT_APP_EXPORT_TIFF16, W, H, sum, &detail));
  g_clear_pointer(&detail, g_free);
  g_file_set_contents(path, file, size / 2, NULL);
  assert_false(dt_app_export_check(path, DT_APP_EXPORT_TIFF16, W, H, sum, &detail));
  g_clear_pointer(&detail, g_free);
  assert_false(dt_app_export_check(path, DT_APP_EXPORT_JPEG85, W, H, NULL, &detail));
  g_clear_pointer(&detail, g_free);
  assert_false(dt_app_export_check(path, DT_APP_EXPORT_PNG, W, H, NULL, &detail));
  g_clear_pointer(&detail, g_free);
  g_free(file);
  g_free(path);
  g_free(sum);
}

static void _test_border(void **state)
{
  uint16_t pixels[4 * W * H];
  for(int i = 0; i < 4 * W * H; i++) pixels[i] = i;
  uint16_t *out = dt_app_export_add_border(pixels, W, H, 16, 5);
  const int row = W + 10;
  assert_int_equal(out[0], 0xffff);
  assert_int_equal(out[4 * (row * (H + 10)) - 2], 0xffff);
  assert_int_equal(out[4 * (row * 5 + 4)], 0xffff);
  assert_memory_equal(out + 4 * (row * 5 + 5), pixels, 8 * W);
  assert_memory_equal(out + 4 * (row * (H + 4) + 5), pixels + 4 * W * (H - 1), 8 * W);
  dt_free_align(out);
}

static void _test_sharpen(void **state)
{
  for(int bpp = 8; bpp <= 16; bpp += 8)
  {
    uint16_t wide[4 * W * H];
    uint8_t *narrow = (uint8_t *)wide;
    const int top = bpp == 8 ? 255 : 65535;
    // a flat half beside another one, darker
    for(int i = 0; i < W * H; i++)
      for(int c = 0; c < 4; c++)
      {
        const int value = (i % W < W / 2 ? 0.3 : 0.6) * top;
        if(bpp == 8) narrow[4 * i + c] = value;
        else wide[4 * i + c] = value;
      }
    assert_true(dt_app_export_sharpen(wide, W, H, bpp, DT_APP_EXPORT_SHARPEN_NONE));
#define AT(x) (bpp == 8 ? narrow[4 * (10 * W + (x))] : wide[4 * (10 * W + (x))])
    const int dark = AT(0), light = AT(W - 1);
    assert_int_equal(AT(W / 2 - 1), dark);
    assert_true(dt_app_export_sharpen(wide, W, H, bpp, DT_APP_EXPORT_SHARPEN_MATTE));
    // the edge is stronger, what is flat did not move, up to the border
    assert_true(AT(W / 2 - 1) < dark);
    assert_true(AT(W / 2) > light);
    assert_int_equal(AT(0), dark);
    assert_int_equal(AT(W - 1), light);
    assert_int_equal(AT(5), dark);
#undef AT
  }
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_names), cmocka_unit_test(_test_refused), cmocka_unit_test(_test_killed),
    cmocka_unit_test(_test_check), cmocka_unit_test(_test_place), cmocka_unit_test(_test_border), cmocka_unit_test(_test_sharpen),
  };
  return cmocka_run_group_tests(tests, _setup, _teardown);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
