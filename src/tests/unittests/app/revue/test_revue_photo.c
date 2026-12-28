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
 * cmocka unit tests for gui/app/revue/revue_photo.c: a photo made here, that
 * darktable reads and develops, and where its defects are found.
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <cmocka.h>

#include "common/darktable.h"
#include "common/file_location.h"
#include "common/film.h"
#include "common/image.h"
#include "develop/develop.h"
#include "develop/imageop.h"
#include "gui/app/revue/revue_photo.h"

#include <glib/gstdio.h>

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define W 1200
#define H 800

static char *_dir, *_build;
static dt_imgid_t _imgid, _lost, _raw;
static uint8_t _rgb[3 * W * H];
static const float _places[][2] = { { 260, 240 }, { 610, 420 }, { 850, 260 }, { 420, 560 }, { 880, 590 } };

static double _uniform(void)
{
  static uint64_t seed = 42;
  seed = seed * 6364136223846793005ull + 1442695040888963407ull;
  return ((seed >> 33) + 0.5) / 2147483648.0;
}

// 16 bits per color, that are all multiples of 257: the same in 8 bits
static void _write_film(const char *path)
{
  GString *file = g_string_new(NULL);
  g_string_printf(file, "P6\n%d %d\n65535\n", W, H);
  for(int y = 0; y < H; y++)
    for(int x = 0; x < W; x++)
    {
      double v = 100.0 + 50.0 * x / W + 5.0 * (_uniform() + _uniform() + _uniform() - 1.5) * 2.0;
      for(int i = 0; i < G_N_ELEMENTS(_places); i++)
        if(hypot(x - _places[i][0], y - _places[i][1]) <= 4.0) v += i % 2 ? -60.0 : 70.0;
      if(y >= 700 && y < 703 && x > 300 && x < 500) v += 60.0;
      for(int c = 0; c < 3; c++)
      {
        const uint8_t byte = CLAMP(v, 0.0, 255.0);
        _rgb[3 * (W * y + x) + c] = byte;
        g_string_append_c(file, byte);
        g_string_append_c(file, byte);
      }
    }
  g_file_set_contents(path, file->str, file->len, NULL);
  g_string_free(file, TRUE);
}

static dt_app_defects_t *_search(const dt_app_search_kind_t kind)
{
  const dt_app_search_order_t order = { .imgid = _imgid, .kind = kind };
  dt_app_defects_t *found = NULL;
  assert_int_equal(dt_app_search_photo(&order, NULL, &found, NULL), DT_APP_SEARCH_DONE);
  assert_non_null(found);
  return found;
}

static const dt_app_defect_t *_nearest(const dt_app_defects_t *d, const float x, const float y,
                                       float *far)
{
  const dt_app_defect_t *found = NULL;
  *far = 1e9f;
  for(int i = 0; i < d->count; i++)
  {
    const float at = hypotf(d->list[i].x * W - x, d->list[i].y * H - y);
    if(at >= *far) continue;
    *far = at;
    found = d->list + i;
  }
  return found;
}

static void _check_places(const dt_app_defects_t *d, const float most)
{
  const int count = dt_app_defects_above(d, dt_app_search_threshold(DT_APP_SEARCH_SCAN, 0.5f));
  for(int i = 0; i < G_N_ELEMENTS(_places); i++)
  {
    float far;
    const dt_app_defect_t *one = _nearest(d, _places[i][0], _places[i][1], &far);
    assert_true(far <= most);
    assert_true(one - d->list < count);
    assert_true((one->contrast > 0.0f) == !(i % 2));
    assert_true(one->cover * H > 3.5f && one->cover * H < 7.0f);
  }
}

// what the module receives is the file: the same is found as in its bytes
static void _test_same_as_the_file(void **state)
{
  assert_int_equal(dt_app_search_kind_for(_imgid), DT_APP_SEARCH_SCAN);
  dt_app_defects_t *a = dt_app_search_scan(_rgb, W, H, NULL), *b = _search(DT_APP_SEARCH_SCAN);
  assert_int_equal(a->count, b->count);
  assert_true(a->count >= 6);
  for(int i = 0; i < a->count; i++)
  {
    float far;
    const dt_app_defect_t *same = _nearest(b, a->list[i].x, a->list[i].y, &far);
    assert_true(far < 0.05f);
    assert_true(fabsf(same->score - a->list[i].score) < 0.005f);
    assert_int_equal(same->count, a->list[i].count);
    assert_true(fabsf(same->cover * H - a->list[i].cover) < 0.05f);
  }
  _check_places(b, 1.0f);
  dt_app_defects_free(a);
  dt_app_defects_free(b);
}

static dt_iop_module_t *_module(dt_develop_t *dev, const char *op)
{
  for(GList *l = dev->iop; l; l = g_list_next(l))
    if(dt_iop_module_is((dt_iop_module_t *)l->data, op)) return l->data;
  return NULL;
}

static void _set(dt_iop_module_t *module, const char *name, const float value)
{
  float *at = module->get_p(module->params, name);
  assert_non_null(at);
  *at = value;
}

// a crop, a rotation, a quarter turn and more light: the places stay those of
// the original
static void _test_places_of_a_developed_photo(void **state)
{
  dt_develop_t dev;
  dt_dev_init(&dev, FALSE);
  dt_dev_load_image(&dev, _imgid);
  dt_iop_module_t *crop = _module(&dev, "crop"), *turn = _module(&dev, "ashift");
  dt_iop_module_t *flip = _module(&dev, "flip"), *light = _module(&dev, "exposure");
  assert_true(crop && turn && flip && light);
  _set(crop, "cx", 0.3f);
  _set(crop, "cy", 0.2f);
  _set(crop, "cw", 0.8f);
  _set(crop, "ch", 0.7f);
  _set(turn, "rotation", 4.0f);
  _set(light, "exposure", 1.5f);
  dt_image_orientation_t *way = flip->get_p(flip->params, "orientation");
  assert_non_null(way);
  *way = ORIENTATION_ROTATE_CW_90_DEG;
  dt_dev_add_history_item_ext(&dev, turn, TRUE, TRUE);
  dt_dev_add_history_item_ext(&dev, flip, TRUE, TRUE);
  dt_dev_add_history_item_ext(&dev, crop, TRUE, TRUE);
  dt_dev_add_history_item_ext(&dev, light, TRUE, TRUE);
  dt_dev_write_history_ext(&dev, _imgid);
  dt_dev_cleanup(&dev);

  dt_app_defects_t *d = _search(DT_APP_SEARCH_SCAN);
  _check_places(d, 1.0f);
  // the scratch, all along
  float far;
  const dt_app_defect_t *line = _nearest(d, 400, 701, &far);
  assert_true(far < 3.0f && line->count > 1);
  float left = 1.0f, right = 0.0f;
  for(int i = 0; i < line->count; i++)
  {
    left = MIN(left, line->points[2 * i]);
    right = MAX(right, line->points[2 * i]);
    assert_true(fabsf(line->points[2 * i + 1] * H - 701.0f) < 5.0f);
  }
  assert_true(fabsf(left * W - 300.0f) < 8.0f && fabsf(right * W - 500.0f) < 8.0f);
  dt_app_defects_free(d);
}

// the pixels that a sensor measured are found again under a quarter turn
static void _test_raw(void **state)
{
  if(!dt_is_valid_imgid(_raw)) skip();
  assert_int_equal(dt_app_search_kind_for(_raw), DT_APP_SEARCH_SENSOR);
  const dt_app_search_order_t order = { .imgid = _raw, .kind = DT_APP_SEARCH_SENSOR };
  dt_app_defects_t *a, *b;
  assert_int_equal(dt_app_search_photo(&order, NULL, &a, NULL), DT_APP_SEARCH_DONE);

  dt_develop_t dev;
  dt_dev_init(&dev, FALSE);
  dt_dev_load_image(&dev, _raw);
  dt_iop_module_t *flip = _module(&dev, "flip");
  dt_image_orientation_t *way = flip->get_p(flip->params, "orientation");
  *way = ORIENTATION_ROTATE_CW_90_DEG;
  dt_dev_add_history_item_ext(&dev, flip, TRUE, TRUE);
  dt_dev_write_history_ext(&dev, _raw);
  const float width = dev.image_storage.width, height = dev.image_storage.height;
  dt_dev_cleanup(&dev);
  assert_int_equal(dt_app_search_photo(&order, NULL, &b, NULL), DT_APP_SEARCH_DONE);

  assert_true(a->count >= 5);
  for(int i = 0; i < 5; i++)
  {
    const dt_app_defect_t *one = a->list + i;
    gboolean same = FALSE;
    for(int k = 0; k < b->count; k++)
      same |= hypotf((b->list[k].x - one->x) * width, (b->list[k].y - one->y) * height) < 2.0f
              && fabsf(b->list[k].score - one->score) < 0.02f;
    assert_true(same);
  }
  dt_app_defects_free(a);
  dt_app_defects_free(b);
}

// after the photo was turned and cropped above: found in what the module now
// receives, whatever it was when it was searched
static void _test_sources(void **state)
{
  const dt_app_search_order_t order = { .imgid = _imgid, .kind = DT_APP_SEARCH_SCAN };
  dt_app_defects_t *d;
  dt_app_picture_t *picture;
  assert_int_equal(dt_app_search_photo(&order, NULL, &d, &picture), DT_APP_SEARCH_DONE);
  assert_non_null(picture);
  assert_false(dt_app_picture_is_negative(picture));
  dt_app_correction_t c[G_N_ELEMENTS(_places)];
  float at[G_N_ELEMENTS(_places)][2];
  for(int turn = 0; turn < 2; turn++)
  {
    if(turn)
    {
      dt_develop_t dev;
      dt_dev_init(&dev, FALSE);
      dt_dev_load_image(&dev, _imgid);
      dt_iop_module_t *ashift = _module(&dev, "ashift");
      _set(ashift, "rotation", -9.0f);
      dt_dev_add_history_item_ext(&dev, ashift, TRUE, TRUE);
      dt_dev_write_history_ext(&dev, _imgid);
      dt_dev_cleanup(&dev);
    }
    const dt_app_picture_t *before = picture;
    for(int i = 0; i < G_N_ELEMENTS(_places); i++)
    {
      at[i][0] = _places[i][0] / W;
      at[i][1] = _places[i][1] / H;
      c[i] = (dt_app_correction_t){ .tool = DT_APP_HEAL, .count = 1, .points = at[i],
                                    .asked_radius = 5.5f / H, .asked_soft = 0.3f, .opacity = 1.0f };
    }
    assert_int_equal(dt_app_search_sources(_imgid, &picture, c, G_N_ELEMENTS(c), NULL, NULL, NULL),
                     DT_APP_SEARCH_DONE);
    assert_true((picture != before) == turn);
    for(int i = 0; i < G_N_ELEMENTS(_places); i++)
    {
      assert_true(c[i].found && c[i].auto_source);
      const float edge = dt_app_correction_edge(c + i) * H;
      assert_true(edge > 4.0f && edge < 25.0f);
      const float x = c[i].source[0] * W, y = c[i].source[1] * H;
      const float far = hypotf(x - _places[i][0], y - _places[i][1]);
      assert_true(far > 1.8f * edge && far < 12.0f * edge);
    }
  }
  dt_app_picture_free(picture);
  dt_app_defects_free(d);
}

static gboolean _left(gpointer data, const float u, const float v)
{
  return u < 0.45f;
}

static void _test_zone(void **state)
{
  const dt_app_search_order_t order = { .imgid = _imgid, .kind = DT_APP_SEARCH_SKIN, .inside = _left };
  dt_app_defects_t *all = _search(DT_APP_SEARCH_SKIN), *found = NULL;
  assert_int_equal(dt_app_search_photo(&order, NULL, &found, NULL), DT_APP_SEARCH_DONE);
  int left = 0;
  for(int i = 0; i < all->count; i++) left += all->list[i].x < 0.45f;
  assert_int_equal(found->count, left);
  assert_true(left < all->count);
  for(int i = 0; i < found->count; i++) assert_true(found->list[i].x < 0.45f);
  dt_app_defects_free(all);
  dt_app_defects_free(found);
}

static gboolean _step(gpointer data, const float done)
{
  gint *left = data;
  return !g_atomic_int_dec_and_test(left) && g_atomic_int_get(left) > 0;
}

static void _test_ends(void **state)
{
  dt_app_search_order_t order = { .imgid = _imgid, .kind = DT_APP_SEARCH_SCAN };
  dt_app_defects_t *found = NULL;
  for(gint n = 1; n < 6; n += 2)
  {
    gint left = n;
    const dt_app_search_watch_t watch = { _step, &left };
    assert_int_equal(dt_app_search_photo(&order, &watch, &found, NULL), DT_APP_SEARCH_STOPPED);
    assert_null(found);
  }
  // a photo that was removed, then one that lost its file
  order.imgid = 4242;
  assert_int_equal(dt_app_search_photo(&order, NULL, &found, NULL), DT_APP_SEARCH_UNREADABLE);
  assert_null(found);
  order.imgid = _lost;
  assert_int_equal(dt_app_search_photo(&order, NULL, &found, NULL), DT_APP_SEARCH_UNREADABLE);
  assert_null(found);
}

static void _remove(const char *path)
{
  GDir *dir = g_dir_open(path, 0, NULL);
  const char *name;
  while(dir && (name = g_dir_read_name(dir)))
  {
    char *child = g_build_filename(path, name, NULL);
    if(g_file_test(child, G_FILE_TEST_IS_DIR)) _remove(child);
    else g_unlink(child);
    g_free(child);
  }
  if(dir) g_dir_close(dir);
  g_rmdir(path);
}

// the build tree, from where the test is in it: it has no data next to it
static char *_find_build(const char *test)
{
  char *here = g_get_current_dir();
  char *dir = g_path_is_absolute(test) ? g_strdup(test) : g_build_filename(here, test, NULL);
  g_free(here);
  while(TRUE)
  {
    char *data = g_build_filename(dir, "share", "darktable", NULL);
    const gboolean found = g_file_test(data, G_FILE_TEST_IS_DIR);
    g_free(data);
    if(found) return dir;
    char *up = g_path_get_dirname(dir);
    const gboolean top = !strcmp(up, dir);
    g_free(dir);
    dir = up;
    if(top) break;
  }
  g_free(dir);
  return NULL;
}

static int _setup(void **state)
{
  _dir = g_dir_make_tmp("dt-revue-test-XXXXXX", NULL);
  if(!_dir) return -1;
  char *data = g_build_filename(_build, "share", "darktable", NULL);
  char *modules = g_build_filename(_build, "lib", "darktable", NULL);
  char *argv[] = { "darktable-test", "--library", ":memory:", "--configdir", _dir, "--cachedir", _dir,
                   "--datadir", data, "--moduledir", modules, "--disable-opencl", "-t", "2",
                   "--conf", "write_sidecar_files=never", NULL };
  if(dt_init(G_N_ELEMENTS(argv) - 1, argv, FALSE, FALSE, NULL)) return -1;
  g_free(data);
  g_free(modules);

  char *photos = g_build_filename(_dir, "photos", NULL);
  g_mkdir(photos, 0755);
  dt_film_t film;
  dt_film_init(&film);
  const dt_filmid_t filmid = dt_film_new(&film, photos);
  dt_film_cleanup(&film);
  char *path = g_build_filename(photos, "lost.ppm", NULL);
  _write_film(path);
  _lost = dt_image_import(filmid, path, TRUE, FALSE);
  g_unlink(path);
  g_free(path);
  path = g_build_filename(photos, "film.ppm", NULL);
  _write_film(path);
  _imgid = dt_image_import(filmid, path, TRUE, FALSE);
  g_free(path);
  // one of the integration tests, that a copy of the code may not have
  char *from = g_build_filename(_build, "..", "src", "tests", "integration", "images", "mire1.cr2", NULL);
  char *bytes = NULL;
  gsize length = 0;
  _raw = NO_IMGID;
  if(g_file_get_contents(from, &bytes, &length, NULL))
  {
    path = g_build_filename(photos, "mire1.cr2", NULL);
    g_file_set_contents(path, bytes, length, NULL);
    _raw = dt_image_import(filmid, path, TRUE, FALSE);
    g_free(path);
    g_free(bytes);
  }
  g_free(from);
  g_free(photos);
  return dt_is_valid_imgid(_imgid) ? 0 : -1;
}

static int _teardown(void **state)
{
  dt_cleanup();
  _remove(_dir);
  g_free(_dir);
  return 0;
}

int main(int argc, char *argv[])
{
  _build = _find_build(argv[0]);
  if(!_build) return 77;
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_same_as_the_file),
    cmocka_unit_test(_test_places_of_a_developed_photo),
    cmocka_unit_test(_test_sources),
    cmocka_unit_test(_test_raw),
    cmocka_unit_test(_test_zone),
    cmocka_unit_test(_test_ends),
  };
  return cmocka_run_group_tests(tests, _setup, _teardown);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
