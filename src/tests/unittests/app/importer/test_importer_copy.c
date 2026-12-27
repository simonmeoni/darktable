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
 * cmocka unit tests for gui/app/importer/importer_copy.c: photos are copied,
 * read again and compared; the source and the files already there never change
 */

#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include <errno.h>
#include <fcntl.h>
#include <glib/gstdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gui/app/importer/importer_copy.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define BIG (3 * 1024 * 1024 + 17)

static char *_top, *_card, *_library, *_second;
static dt_app_copy_t _copy;

/* ---- a card, a library, a second disk ---- */

static char *_file(const char *folder, const char *name, const char *text)
{
  char *path = g_build_filename(folder, name, NULL);
  char *parent = g_path_get_dirname(path);
  assert_int_equal(g_mkdir_with_parents(parent, 0755), 0);
  g_free(parent);
  assert_true(g_file_set_contents(path, text, -1, NULL));
  // an old date, to see that the copy keeps it
  struct timespec times[2] = { { 1600000000, 0 }, { 1600000000, 0 } };
  assert_int_equal(utimensat(AT_FDCWD, path, times, 0), 0);
  return path;
}

static char *_big_file(const char *folder, const char *name, const guint32 seed)
{
  char *text = g_malloc(BIG + 1);
  GRand *rand = g_rand_new_with_seed(seed);
  for(int i = 0; i < BIG; i++) text[i] = 'a' + g_rand_int_range(rand, 0, 26);
  text[BIG] = '\0';
  g_rand_free(rand);
  char *path = _file(folder, name, text);
  g_free(text);
  return path;
}

static int _setup(void **state)
{
  _top = g_dir_make_tmp("app-copy-XXXXXX", NULL);
  _card = g_build_filename(_top, "card", NULL);
  _library = g_build_filename(_top, "library", NULL);
  _second = g_build_filename(_top, "second", NULL);
  g_mkdir(_card, 0755);
  g_mkdir(_library, 0755);
  g_mkdir(_second, 0755);
  memset(&_copy, 0, sizeof(_copy));
  _copy.root = _card;
  _copy.folders[0] = _library;
  _copy.folders[1] = _second;
  _copy.n_folders = 1;
  return 0;
}

static void _remove(const char *path)
{
  GDir *dir = g_file_test(path, G_FILE_TEST_IS_SYMLINK) ? NULL : g_dir_open(path, 0, NULL);
  for(const char *name = dir ? g_dir_read_name(dir) : NULL; name; name = g_dir_read_name(dir))
  {
    char *child = g_build_filename(path, name, NULL);
    _remove(child);
    g_free(child);
  }
  if(dir) g_dir_close(dir);
  g_remove(path);
}

static int _teardown(void **state)
{
  dt_app_copy_clear(&_copy);
  _remove(_top);
  g_free(_top);
  g_free(_card);
  g_free(_library);
  g_free(_second);
  return 0;
}

static gint _by_name(gconstpointer a, gconstpointer b)
{
  return strcmp(*(char *const *)a, *(char *const *)b);
}

// every name, size, date and content under a folder, hidden files too
static char *_all(const char *folder)
{
  GPtrArray *lines = g_ptr_array_new_with_free_func(g_free);
  GDir *dir = g_dir_open(folder, 0, NULL);
  assert_non_null(dir);
  for(const char *name = g_dir_read_name(dir); name; name = g_dir_read_name(dir))
  {
    char *path = g_build_filename(folder, name, NULL);
    struct stat st;
    assert_int_equal(lstat(path, &st), 0);
    char *content = S_ISDIR(st.st_mode) ? _all(path) : dt_app_copy_checksum(path);
    g_ptr_array_add(lines, g_strdup_printf("%s %ld %ld %s\n", name,
                                           S_ISDIR(st.st_mode) ? 0L : (long)st.st_size,
                                           (long)st.st_mtime, content));
    g_free(content);
    g_free(path);
  }
  g_dir_close(dir);
  g_ptr_array_sort(lines, _by_name);
  GString *all = g_string_new(NULL);
  for(guint i = 0; i < lines->len; i++) g_string_append(all, lines->pdata[i]);
  g_ptr_array_free(lines, TRUE);
  return g_string_free(all, FALSE);
}

static int _count(const char *folder)
{
  int n = 0;
  GDir *dir = g_dir_open(folder, 0, NULL);
  while(g_dir_read_name(dir)) n++;
  g_dir_close(dir);
  return n;
}

static void _same(const char *a, const char *b)
{
  char *ca = dt_app_copy_checksum(a), *cb = dt_app_copy_checksum(b);
  assert_non_null(ca);
  assert_non_null(cb);
  assert_string_equal(ca, cb);
  g_free(ca);
  g_free(cb);
}

static void _is_named(const int folder, const char *name)
{
  assert_non_null(_copy.paths[folder]);
  char *base = g_path_get_basename(_copy.paths[folder]);
  assert_string_equal(base, name);
  g_free(base);
}

/* ---- tests ---- */

static void _test_checksum(void **state)
{
  char *path = _file(_card, "a", "abc");
  char *sum = dt_app_copy_checksum(path);
  // the example of the standard, FIPS 180
  assert_string_equal(sum, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  g_free(sum);
  g_free(path);
  assert_null(dt_app_copy_checksum("/no/such/file"));
}

static void _test_two_copies(void **state)
{
  char *source = _big_file(_card, "IMG_0001.CR2", 1);
  char *card = _all(_card);
  _copy.n_folders = 2;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  _is_named(0, "IMG_0001.CR2");
  _is_named(1, "IMG_0001.CR2");
  assert_false(_copy.found[0] || _copy.found[1]);
  _same(source, _copy.paths[0]);
  _same(source, _copy.paths[1]);
  char *sum = dt_app_copy_checksum(source);
  assert_string_equal(_copy.checksum, sum);
  g_free(sum);
  // nothing else is left there
  assert_int_equal(_count(_library), 1);
  assert_int_equal(_count(_second), 1);
  struct stat st;
  assert_int_equal(stat(_copy.paths[0], &st), 0);
  assert_int_equal(st.st_mtime, 1600000000);
  char *after = _all(_card);
  assert_string_equal(card, after);
  g_free(after);
  g_free(card);
  g_free(source);
}

static void _test_same_name_other_content(void **state)
{
  char *source = _file(_card, "IMG_0001.CR2", "new");
  char *old = _file(_library, "IMG_0001.CR2", "old");
  char *old1 = _file(_library, "IMG_0001_1.CR2", "older");
  char *before = _all(_library);
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  _is_named(0, "IMG_0001_2.CR2");
  _same(source, _copy.paths[0]);
  g_remove(_copy.paths[0]);
  char *after = _all(_library);
  assert_string_equal(before, after);
  g_free(before);
  g_free(after);
  g_free(old);
  g_free(old1);
  g_free(source);
}

static void _test_already_there(void **state)
{
  char *source = _file(_card, "IMG_0001.CR2", "same");
  char *there = _file(_library, "IMG_0001.CR2", "same");
  char *before = _all(_library);
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  assert_true(_copy.found[0]);
  assert_string_equal(_copy.paths[0], there);
  char *after = _all(_library);
  assert_string_equal(before, after);
  // the second copy is made all the same
  _copy.n_folders = 2;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  assert_true(_copy.found[0]);
  assert_false(_copy.found[1]);
  _same(source, _copy.paths[1]);
  g_free(before);
  g_free(after);
  g_free(there);
  g_free(source);
}

// a copy renamed the last time is found again, not made twice
static void _test_already_there_renamed(void **state)
{
  char *source = _file(_card, "IMG_0001.CR2", "aaaa");
  g_free(_file(_library, "IMG_0001.CR2", "bbbb"));
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  _is_named(0, "IMG_0001_1.CR2");
  dt_app_copy_clear(&_copy);
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  _is_named(0, "IMG_0001_1.CR2");
  assert_true(_copy.found[0]);
  assert_int_equal(_count(_library), 2);
  g_free(source);
}

// darktable puts photos of the same stem together and reads name.xmp: a raw
// and its jpeg stay together, and never join another photo
static void _test_pairs_and_sidecars(void **state)
{
  char *raw = _file(_card, "IMG_0001.CR2", "raw");
  char *jpeg = _file(_card, "IMG_0001.JPG", "jpeg");
  g_free(_file(_library, "img_0001.jpg", "another photo"));
  assert_int_equal(dt_app_copy_photo(&_copy, raw), DT_APP_COPY_DONE);
  _is_named(0, "IMG_0001_1.CR2");
  assert_int_equal(dt_app_copy_photo(&_copy, jpeg), DT_APP_COPY_DONE);
  _is_named(0, "IMG_0001_1.JPG");

  char *other = _file(_card, "IMG_0002.CR2", "other");
  g_free(_file(_library, "IMG_0002.CR2.xmp", "settings of a photo that is gone"));
  assert_int_equal(dt_app_copy_photo(&_copy, other), DT_APP_COPY_DONE);
  _is_named(0, "IMG_0002_1.CR2");

  // the same number in two folders of the card: two photos
  char *twin = _file(_card, "101/IMG_0001.CR2", "twin");
  assert_int_equal(dt_app_copy_photo(&_copy, twin), DT_APP_COPY_DONE);
  _is_named(0, "IMG_0001_2.CR2");
  g_free(twin);
  g_free(other);
  g_free(raw);
  g_free(jpeg);
}

static void _test_accents(void **state)
{
  // composed, as most systems write it, and decomposed, as old Macs did
  const char *names[] = { "Été à Nîmes – n°1.CR2", "E\xcc\x81te\xcc\x81 2.CR2",
                          "photo sans extension", "nom.avec.points.TIF", "日本 😀.jpg" };
  for(int i = 0; i < G_N_ELEMENTS(names); i++)
  {
    char *source = _file(_card, names[i], names[i]);
    assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
    _is_named(0, names[i]);
    _same(source, _copy.paths[0]);
    g_free(source);
  }
  char *source = _file(_card, "autre/Été à Nîmes – n°1.CR2", "other");
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  _is_named(0, "Été à Nîmes – n°1_1.CR2");
  g_free(source);
}

/* ---- a disk that does not do what it is asked ---- */

static size_t _room;
static int _reason;

static ssize_t _write_until_full(int fd, const void *buffer, size_t count)
{
  if(!_room)
  {
    errno = _reason;
    return -1;
  }
  const ssize_t n = write(fd, buffer, MIN(count, _room));
  _room -= n;
  return n;
}

static ssize_t _write_wrong(int fd, const void *buffer, size_t count)
{
  char *copy = g_malloc(count);
  memcpy(copy, buffer, count);
  copy[count / 2] ^= 1;
  const ssize_t n = write(fd, copy, count);
  g_free(copy);
  return n;
}

static void _test_disk_full(void **state)
{
  char *first = _file(_card, "IMG_0001.CR2", "first");
  char *source = _big_file(_card, "IMG_0002.CR2", 2);
  char *card = _all(_card);
  assert_int_equal(dt_app_copy_photo(&_copy, first), DT_APP_COPY_DONE);
  char *before = _all(_library);
  _copy.write = _write_until_full;
  _reason = ENOSPC;
  _room = BIG / 2;
  _copy.need[0] = BIG;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_FULL);
  assert_true(_copy.missing > 0);
  assert_null(_copy.paths[0]);
  // what was copied before stays, the half of a photo does not
  char *after = _all(_library);
  assert_string_equal(before, after);
  // room was made: it goes on
  _copy.write = NULL;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  _is_named(0, "IMG_0002.CR2");
  _same(source, _copy.paths[0]);
  char *card_after = _all(_card);
  assert_string_equal(card, card_after);
  g_free(card_after);
  g_free(card);
  g_free(after);
  g_free(before);
  g_free(first);
  g_free(source);
}

static void _test_full_before_it_starts(void **state)
{
  char *source = _file(_card, "IMG_0001.CR2", "photo");
  _copy.n_folders = 2;
  // both folders are on the same disk: what counts is the sum
  _copy.need[0] = _copy.need[1] = (uint64_t)1 << 60;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_FULL);
  assert_true(_copy.missing > (uint64_t)1 << 60);
  assert_true(_copy.missing < (uint64_t)1 << 61);
  assert_int_equal(_count(_library), 0);
  assert_int_equal(_count(_second), 0);
  g_free(source);
}

static void _test_folder_refuses(void **state)
{
  char *source = _file(_card, "IMG_0001.CR2", "photo");
  _copy.n_folders = 2;
  g_rmdir(_second);
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_NOT_WRITTEN);
  assert_int_equal(_copy.failed_folder, 1);
  // the folder of a disk that was taken out is not made again elsewhere
  assert_false(g_file_test(_second, G_FILE_TEST_EXISTS));
  assert_int_equal(_count(_library), 0);
  g_mkdir(_second, 0755);
  _copy.write = _write_until_full;
  _reason = EIO;
  _room = 0;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_NOT_WRITTEN);
  assert_int_equal(_count(_library), 0);
  assert_int_equal(_count(_second), 0);
  g_free(source);
}

static void _test_wrong_bytes_are_seen(void **state)
{
  char *source = _file(_card, "IMG_0001.CR2", "photo");
  _copy.write = _write_wrong;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DIFFERENT);
  assert_null(_copy.paths[0]);
  assert_int_equal(_count(_library), 0);
  g_free(source);
}

/* ---- a source that goes away ---- */

static void _take_card_out(const double fraction, gpointer data)
{
  if(g_file_test(_card, G_FILE_TEST_EXISTS)) _remove(_card);
}

static void _shorten(const double fraction, gpointer data)
{
  assert_int_equal(truncate(data, 100), 0);
}

static void _test_card_taken_out(void **state)
{
  char *first = _file(_card, "IMG_0001.CR2", "first");
  char *second = _file(_card, "IMG_0002.CR2", "second");
  assert_int_equal(dt_app_copy_photo(&_copy, first), DT_APP_COPY_DONE);
  _remove(_card);
  assert_int_equal(dt_app_copy_photo(&_copy, second), DT_APP_COPY_SOURCE_GONE);
  // some systems leave the empty folder the card was in
  g_mkdir(_card, 0755);
  assert_int_equal(dt_app_copy_photo(&_copy, second), DT_APP_COPY_SOURCE_GONE);
  assert_int_equal(_count(_library), 1);
  // the card is back
  g_free(_file(_card, "IMG_0002.CR2", "second"));
  assert_int_equal(dt_app_copy_photo(&_copy, second), DT_APP_COPY_DONE);
  g_free(first);
  g_free(second);
}

static void _test_source_cut_while_read(void **state)
{
  char *source = _big_file(_card, "IMG_0001.CR2", 3);
  _copy.progress = _shorten;
  _copy.data = source;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_UNREADABLE);
  assert_int_equal(_count(_library), 0);
  // out for good: never a success, whatever could still be read
  g_free(_big_file(_card, "IMG_0001.CR2", 3));
  _copy.progress = _take_card_out;
  const dt_app_copy_status_t status = dt_app_copy_photo(&_copy, source);
  assert_true(status == DT_APP_COPY_SOURCE_GONE || status == DT_APP_COPY_DONE);
  assert_int_equal(_count(_library), status == DT_APP_COPY_DONE ? 1 : 0);
  g_free(source);
}

static void _test_unreadable(void **state)
{
  g_free(_file(_card, "IMG_0002.CR2", "good"));
  char *source = g_build_filename(_card, "IMG_0001.CR2", NULL);
  assert_int_equal(symlink("/no/such/file", source), 0);
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_UNREADABLE);
  assert_non_null(_copy.detail);
  g_remove(source);
#ifdef __linux__
  // opens, then every read fails: a bad sector
  assert_int_equal(symlink("/proc/self/mem", source), 0);
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_UNREADABLE);
  g_remove(source);
#endif
  // not a photo, and nothing to wait for
  assert_int_equal(mkfifo(source, 0644), 0);
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_UNREADABLE);
  assert_int_equal(_count(_library), 0);
  g_free(source);
}

static int _asked;

static gboolean _stop_soon(gpointer data)
{
  return ++_asked > 2;
}

static void _test_stop(void **state)
{
  char *source = _big_file(_card, "IMG_0001.CR2", 4);
  _copy.stop = _stop_soon;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_STOPPED);
  assert_int_equal(_count(_library), 0);
  _copy.stop = NULL;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  g_free(source);
}

static double _last;

static void _grows(const double fraction, gpointer data)
{
  assert_true(fraction >= _last && fraction <= 1.0);
  _last = fraction;
}

static void _test_progress(void **state)
{
  char *source = _big_file(_card, "IMG_0001.CR2", 5);
  _copy.n_folders = 2;
  _copy.progress = _grows;
  _last = 0.0;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  assert_true(_last == 1.0);
  g_free(source);
}

static void _test_bytes(void **state)
{
  char *source = _file(_card, "IMG_0001.CR2", "12345");
  assert_int_equal(dt_app_copy_bytes(source, _library), 5);
  g_free(_file(_library, "IMG_0001.CR2", "abcd"));
  assert_int_equal(dt_app_copy_bytes(source, _library), 5);
  g_free(_file(_library, "IMG_0001.CR2", "12345"));
  assert_int_equal(dt_app_copy_bytes(source, _library), 0);
  g_free(source);
}

static void _test_is_inside(void **state)
{
  char *deep = g_build_filename(_card, "a", "b", NULL);
  assert_true(dt_app_copy_is_inside(_card, _card));
  // also a folder that is still to be made
  assert_true(dt_app_copy_is_inside(deep, _card));
  assert_false(dt_app_copy_is_inside(_card, deep));
  assert_false(dt_app_copy_is_inside(_library, _card));
  char *beside = g_strconcat(_card, "-2", NULL);
  assert_false(dt_app_copy_is_inside(beside, _card));
  g_free(beside);
  g_free(deep);
  deep = g_build_filename(_library, "link", NULL);
  assert_int_equal(symlink(_card, deep), 0);
  assert_true(dt_app_copy_is_inside(deep, _card));
  g_free(deep);
}

static void _is_written(const uint64_t bytes, const char *expected)
{
  char *text = dt_app_copy_size_text(bytes);
  assert_string_equal(text, expected);
  g_free(text);
}

static void _test_size_text(void **state)
{
  _is_written(3200000000, "3,2 Go");
  _is_written(3210000000, "3,3 Go"); // never less than what is missing
  _is_written(12000000, "12 Mo");
  _is_written(12000001, "13 Mo");
  _is_written(1, "1 Mo");
  _is_written(1500000000000, "1 500 Go");
}

static gboolean _stop_at_once(gpointer data)
{
  return TRUE;
}

static void _test_compare(void **state)
{
  char *source = _big_file(_card, "a.raw", 1), *same = _big_file(_library, "b.raw", 1);
  char *other = _big_file(_library, "c.raw", 2), *shorter = _file(_library, "d.raw", "x");
  char *link = g_build_filename(_library, "e.raw", NULL);
  assert_int_equal(symlink(source, link), 0);
  char *none[] = { NULL }, *wrong[] = { other, shorter, "/nowhere", NULL };
  char *right[] = { other, same, NULL }, *itself[] = { link, source, NULL };
#define COMPARE(from, list, stop) dt_app_copy_compare(from, list, stop, NULL, NULL)
  assert_int_equal(COMPARE(source, right, NULL), DT_APP_COPY_DONE);
  assert_int_equal(COMPARE(source, wrong, NULL), DT_APP_COPY_DIFFERENT);
  assert_int_equal(COMPARE(source, none, NULL), DT_APP_COPY_DIFFERENT);
  assert_int_equal(COMPARE(source, NULL, NULL), DT_APP_COPY_DIFFERENT);
  // the photo of the card is no copy of itself
  assert_int_equal(COMPARE(source, itself, NULL), DT_APP_COPY_DIFFERENT);
  assert_int_equal(COMPARE("/nowhere", right, NULL), DT_APP_COPY_UNREADABLE);
  assert_int_equal(COMPARE(source, right, _stop_at_once), DT_APP_COPY_STOPPED);
#undef COMPARE
  g_free(link);
  g_free(shorter);
  g_free(other);
  g_free(same);
  g_free(source);
}

static void _test_link_is_no_copy(void **state)
{
  char *source = _file(_card, "a.raw", "a"), *link = g_build_filename(_library, "a.raw", NULL);
  assert_int_equal(symlink(source, link), 0);
  assert_int_equal(dt_app_copy_bytes(source, _library), 1);
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  assert_false(_copy.found[0]);
  assert_string_not_equal(_copy.paths[0], link);
  assert_false(g_file_test(_copy.paths[0], G_FILE_TEST_IS_SYMLINK));
  g_free(link);
  g_free(source);
}

static void _test_leftovers(void **state)
{
  char *journal = g_build_filename(_top, "journal", NULL);
  char *ours = _file(_library, ".é a.raw.0123456789abcdef.import", "half");
  char *theirs = _file(_library, ".b.raw.0123456789abcdef.import", "theirs");
  char *photo = _file(_library, "c.raw", "photo");
  char *elsewhere = _file(_card, ".d.raw.0123456789abcdef.import", "not now");
  char *lines[] = { ours, photo, elsewhere, "/nowhere/.e.import" };
  // names that were being taken: one still empty, one that is the photo now
  char *empty = _file(_second, "g.raw", ""), *whole = _file(_second, "h.raw", "photo");
  char *not_ours = _file(_second, "i.raw", "");
  GString *text = g_string_new("not a path\n");
  for(int i = 0; i < 4; i++)
  {
    char *uri = g_filename_to_uri(lines[i], NULL, NULL);
    g_string_append_printf(text, "%s\n", uri);
    g_free(uri);
  }
  char *taken[] = { empty, whole };
  for(int i = 0; i < 2; i++)
  {
    char *uri = g_filename_to_uri(taken[i], NULL, NULL);
    g_string_append_printf(text, "vide %s\n", uri);
    g_free(uri);
  }
  assert_true(g_file_set_contents(journal, text->str, -1, NULL));
  g_string_free(text, TRUE);

  _copy.journal = journal;
  dt_app_copy_clean(&_copy);
  assert_false(g_file_test(ours, G_FILE_TEST_EXISTS));
  assert_true(g_file_test(theirs, G_FILE_TEST_EXISTS));
  assert_true(g_file_test(photo, G_FILE_TEST_EXISTS));
  // whatever folder the import goes to
  assert_false(g_file_test(elsewhere, G_FILE_TEST_EXISTS));
  assert_false(g_file_test(empty, G_FILE_TEST_EXISTS));
  assert_true(g_file_test(whole, G_FILE_TEST_EXISTS));
  assert_true(g_file_test(not_ours, G_FILE_TEST_EXISTS));

  // a disk that is not there may come back: its line is kept
  char *source = _file(_card, "f.raw", "f"), *left = NULL;
  assert_int_equal(dt_app_copy_photo(&_copy, source), DT_APP_COPY_DONE);
  dt_app_copy_clear(&_copy);
  assert_true(g_file_get_contents(journal, &left, NULL, NULL));
  assert_string_equal(left, "file:///nowhere/.e.import\n");
  g_free(left);
  g_free(not_ours);
  g_free(whole);
  g_free(empty);
  g_free(source);
  g_free(elsewhere);
  g_free(photo);
  g_free(theirs);
  g_free(ours);
  g_free(journal);
}

int main(int argc, char *argv[])
{
#define TEST(name) cmocka_unit_test_setup_teardown(name, _setup, _teardown)
  const struct CMUnitTest tests[] = {
    TEST(_test_checksum), TEST(_test_two_copies), TEST(_test_same_name_other_content),
    TEST(_test_already_there), TEST(_test_already_there_renamed), TEST(_test_pairs_and_sidecars),
    TEST(_test_accents), TEST(_test_disk_full), TEST(_test_full_before_it_starts),
    TEST(_test_folder_refuses), TEST(_test_wrong_bytes_are_seen), TEST(_test_card_taken_out),
    TEST(_test_source_cut_while_read), TEST(_test_unreadable), TEST(_test_stop),
    TEST(_test_progress), TEST(_test_bytes), TEST(_test_is_inside), TEST(_test_size_text),
    TEST(_test_compare), TEST(_test_link_is_no_copy),
    TEST(_test_leftovers),
  };
#undef TEST
  return cmocka_run_group_tests(tests, NULL, NULL);
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
