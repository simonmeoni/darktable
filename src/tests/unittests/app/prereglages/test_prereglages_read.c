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
 * cmocka unit tests for gui/app/prereglages/prereglages_read.c: the files of
 * Lightroom, and what is not one. All are made here
 */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include <glib/gstdio.h>

#include "gui/app/prereglages/prereglages_read.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

#define HEAD "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF" \
             " xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
#define CRS " xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\""
#define TAIL "</rdf:RDF></x:xmpmeta>"

static dt_app_lr_file_t *_xmp(const char *text,
                              dt_app_lr_error_t *error)
{
  return dt_app_lr_parse(text, strlen(text), "a.xmp", error);
}

static dt_app_lr_file_t *_lua(const char *text,
                              dt_app_lr_error_t *error)
{
  return dt_app_lr_parse(text, strlen(text), "a.lrtemplate", error);
}

static void _is(const dt_app_lr_file_t *file,
                const char *name,
                const char *value)
{
  const dt_app_lr_entry_t *entry = dt_app_lr_entry(file, name);
  if(!entry) fail_msg("no %s", name);
  assert_string_equal(entry->value, value);
}

static void _refused(const char *text,
                     const char *name,
                     const dt_app_lr_error_t expected)
{
  dt_app_lr_error_t error = DT_APP_LR_OK;
  dt_app_lr_file_t *file = dt_app_lr_parse(text, strlen(text), name, &error);
  if(file || error != expected) fail_msg("%.60s: %d", text, error);
}

static void test_attributes_and_elements(void **state)
{
  dt_app_lr_error_t error;
  dt_app_lr_file_t *f = _xmp(
    HEAD "<rdf:Description rdf:about=\"\"" CRS " crs:Contrast2012=\"+12\" crs:Dehaze=\"0\">"
    "<crs:Shadows2012>-30</crs:Shadows2012>"
    "<crs:Name><rdf:Alt><rdf:li xml:lang=\"fr\">Autre</rdf:li>"
    "<rdf:li xml:lang=\"x-default\">Été &amp; mer</rdf:li></rdf:Alt></crs:Name>"
    "<crs:ToneCurve><rdf:Seq><rdf:li>0, 0</rdf:li><rdf:li>255, 200</rdf:li></rdf:Seq></crs:ToneCurve>"
    "<crs:ToneCurvePV2012><rdf:Seq><rdf:li>0, 14</rdf:li><rdf:li>70, 66</rdf:li>"
    "<rdf:li>255, 246</rdf:li></rdf:Seq></crs:ToneCurvePV2012>"
    "</rdf:Description>"
    "<rdf:Description" CRS " crs:GrainAmount=\"9\"/>" TAIL, &error);
  assert_non_null(f);
  assert_int_equal(error, DT_APP_LR_OK);
  assert_string_equal(f->title, "Été & mer");
  _is(f, "Contrast2012", "+12");
  _is(f, "Shadows2012", "-30");
  _is(f, "GrainAmount", "9");
  // the curve of the recent process, wherever it is in the file
  assert_int_equal(f->curve[DT_APP_LR_CURVE_ALL]->len, 6);
  assert_float_equal(g_array_index(f->curve[DT_APP_LR_CURVE_ALL], float, 1), 14.0f, 0);
  assert_null(f->curve[DT_APP_LR_CURVE_RED]);
  assert_false(f->by_darktable);
  dt_app_lr_file_free(f);
}

static void test_nested_values_stay_inside(void **state)
{
  dt_app_lr_error_t error;
  dt_app_lr_file_t *f = _xmp(
    HEAD "<rdf:Description" CRS " crs:Exposure2012=\"+0.50\">"
    "<crs:Look><rdf:Description crs:Name=\"Adobe Couleur\" crs:Amount=\"1\">"
    "<crs:Parameters><rdf:Description crs:Clarity2012=\"+40\"/></crs:Parameters>"
    "</rdf:Description></crs:Look>"
    "<crs:MaskGroupBasedCorrections><rdf:Seq><rdf:li><rdf:Description crs:LocalExposure2012=\"1\"/>"
    "</rdf:li><rdf:li/></rdf:Seq></crs:MaskGroupBasedCorrections>"
    "</rdf:Description>" TAIL, &error);
  assert_non_null(f);
  assert_int_equal(f->entries->len, 3);
  _is(f, "Look", "Adobe Couleur");
  _is(f, "MaskGroupBasedCorrections", "2 éléments");
  assert_null(dt_app_lr_entry(f, "Clarity2012"));
  assert_null(dt_app_lr_entry(f, "LocalExposure2012"));
  dt_app_lr_file_free(f);
}

static void test_sidecar(void **state)
{
  dt_app_lr_error_t error;
  dt_app_lr_file_t *f = _xmp(
    HEAD "<rdf:Description" CRS " xmlns:photoshop=\"http://ns.adobe.com/photoshop/1.0/\""
    " photoshop:SidecarForExtension=\"CR2\" crs:Tint=\"5\"/>" TAIL, &error);
  assert_non_null(f);
  assert_string_equal(f->extension, "CR2");
  dt_app_lr_file_free(f);
  f = _xmp(HEAD "<rdf:Description" CRS " xmlns:darktable=\"http://darktable.sf.net/\""
           " crs:Tint=\"5\"/>" TAIL, &error);
  assert_true(f && f->by_darktable);
  dt_app_lr_file_free(f);
}

static void test_utf16(void **state)
{
  const char *text = HEAD "<rdf:Description" CRS " crs:Name=\"Été\" crs:Tint=\"5\"/>" TAIL;
  gsize size;
  char *wide = g_convert(text, -1, "UTF-16LE", "UTF-8", NULL, &size, NULL);
  char *marked = g_malloc(size + 2);
  memcpy(marked, "\xff\xfe", 2);
  memcpy(marked + 2, wide, size);
  dt_app_lr_error_t error;
  dt_app_lr_file_t *f = dt_app_lr_parse(marked, size + 2, "A.XMP", &error);
  assert_non_null(f);
  assert_string_equal(f->title, "Été");
  dt_app_lr_file_free(f);
  // cut in the middle of a letter
  assert_null(dt_app_lr_parse(marked, size + 1, "a.xmp", &error));
  assert_int_equal(error, DT_APP_LR_ENCODING);
  g_free(marked);
  g_free(wide);
}

static void test_lrtemplate(void **state)
{
  dt_app_lr_error_t error;
  dt_app_lr_file_t *f = _lua(
    "s = {\r\n\tid = \"0F-1\",\r\n\tinternalName = \"x\",\r\n"
    "\ttitle = \"$$$/AgDevelop/Presets/Voyage=Voyage \\\"doux\\\"\",\r\n\ttype = \"Develop\",\r\n"
    "\tvalue = {\r\n\t\tsettings = {\r\n\t\t\tClarity2012 = -12,\r\n"
    "\t\t\tConvertToGrayscale = false,\r\n\t\t\tEnableDetail = true,\r\n"
    "\t\t\tExposure2012 = 0.35,\r\n\t\t\t[\"Vibrance\"] = 1e1,\r\n\t\t\tNothing = nil,\r\n"
    "\t\t\tToneCurvePV2012 = {\r\n\t\t\t\t0,\r\n\t\t\t\t0,\r\n\t\t\t\t255,\r\n\t\t\t\t240,\r\n\t\t\t},\r\n"
    "\t\t},\r\n\t\tuuid = \"0F-2\",\r\n\t},\r\n\tversion = 0,\r\n}\r\n", &error);
  assert_non_null(f);
  assert_string_equal(f->title, "Voyage \"doux\"");
  _is(f, "Clarity2012", "-12");
  _is(f, "ConvertToGrayscale", "False");
  _is(f, "Exposure2012", "0.35");
  _is(f, "Vibrance", "1e1");
  assert_null(dt_app_lr_entry(f, "Nothing"));
  assert_int_equal(f->curve[0]->len, 4);
  dt_app_lr_file_free(f);
}

#define LUA(settings) "s = { type = \"Develop\", value = { settings = { " settings " } } }"

static void test_code_is_refused(void **state)
{
  assert_non_null(_lua(LUA("Tint = 4"), &(dt_app_lr_error_t){ 0 }));
  const char *const payloads[] =
  {
    LUA("Tint = os.execute(\"touch /tmp/x\")"),
    LUA("Tint = (function() return 4 end)()"),
    LUA("Tint = 2 + 2"),
    LUA("Tint = [[4]]"),
    LUA("[os.exit()] = 4"),
    LUA("Tint = 4") "\nos.execute(\"touch /tmp/x\")",
    LUA("Tint = 4") " -- comment",
    LUA("Tint = -"),
    LUA("Tint = \"\\999\""),
    LUA("Tint = \"a\nb\""),
  };
  for(int i = 0; i < G_N_ELEMENTS(payloads); i++)
    _refused(payloads[i], "a.lrtemplate", DT_APP_LR_FORBIDDEN);
  _refused("os.execute(\"touch /tmp/x\")", "a.lrtemplate", DT_APP_LR_DAMAGED);
  _refused("s = { type = \"Develop\", value = { settings = { Tint = 4", "a.lrtemplate",
           DT_APP_LR_DAMAGED);
  _refused("s = { type = \"Export\", value = { settings = { Tint = 4 } } }", "a.lrtemplate",
           DT_APP_LR_NO_SETTINGS);
  _refused("s = { }", "a.lrtemplate", DT_APP_LR_NO_SETTINGS);
}

static void test_too_deep(void **state)
{
  GString *text = g_string_new("s = ");
  for(int i = 0; i < 200000; i++) g_string_append_c(text, '{');
  _refused(text->str, "a.lrtemplate", DT_APP_LR_FORBIDDEN);
  g_string_assign(text, HEAD "<rdf:Description" CRS " crs:Tint=\"5\">");
  for(int i = 0; i < 100000; i++) g_string_append(text, "<crs:a>");
  _refused(text->str, "a.xmp", DT_APP_LR_DAMAGED);
  g_string_free(text, TRUE);
}

static void test_not_a_preset(void **state)
{
  const char *const good = HEAD "<rdf:Description" CRS " crs:Tint=\"5\"/>" TAIL;
  char *cut = g_strndup(good, strlen(good) - 20);
  _refused(cut, "a.xmp", DT_APP_LR_DAMAGED);
  g_free(cut);
  _refused("", "a.xmp", DT_APP_LR_EMPTY);
  _refused("hello", "a.xmp", DT_APP_LR_DAMAGED);
  _refused("<html/>", "a.xmp", DT_APP_LR_DAMAGED);
  _refused("caf\xe9", "a.xmp", DT_APP_LR_ENCODING);
  _refused(HEAD "<rdf:Description/>" TAIL, "a.xmp", DT_APP_LR_NO_SETTINGS);
  _refused(HEAD "<rdf:Description" CRS "><crs:ToneCurvePV2012><rdf:Seq><rdf:li>0, x</rdf:li>"
           "</rdf:Seq></crs:ToneCurvePV2012></rdf:Description>" TAIL, "a.xmp", DT_APP_LR_DAMAGED);
  _refused("<!DOCTYPE a [<!ENTITY b SYSTEM \"file:///etc/passwd\">]>"
           HEAD "<rdf:Description" CRS " crs:Tint=\"5\"><crs:Name>&b;</crs:Name></rdf:Description>"
           TAIL, "a.xmp", DT_APP_LR_FORBIDDEN);
  dt_app_lr_error_t error;
  assert_null(dt_app_lr_parse("a\0b", 3, "a.xmp", &error));
  assert_int_equal(error, DT_APP_LR_ENCODING);
}

static void test_disk(void **state)
{
  char *folder = g_dir_make_tmp("lr-XXXXXX", NULL);
  char *path = g_build_filename(folder, "a.xmp", NULL);
  dt_app_lr_error_t error;
  assert_null(dt_app_lr_read(path, DT_APP_LR_PRESET_MAX, &error));
  assert_int_equal(error, DT_APP_LR_UNREADABLE);
  assert_null(dt_app_lr_read(folder, DT_APP_LR_PRESET_MAX, &error));
  assert_int_equal(error, DT_APP_LR_UNREADABLE);

  char *big = g_malloc(DT_APP_LR_PRESET_MAX + 1);
  memset(big, ' ', DT_APP_LR_PRESET_MAX + 1);
  g_file_set_contents(path, big, DT_APP_LR_PRESET_MAX + 1, NULL);
  g_free(big);
  assert_null(dt_app_lr_read(path, DT_APP_LR_PRESET_MAX, &error));
  assert_int_equal(error, DT_APP_LR_TOO_BIG);
  g_unlink(path);
  g_rmdir(folder);
  g_free(path);
  g_free(folder);
}

static void _put32(GByteArray *a,
                   const guint32 v)
{
  const guint8 d[4] = { v, v >> 8, v >> 16, v >> 24 };
  g_byte_array_append(a, d, 4);
}

static void test_inside(void **state)
{
  const char *packet = HEAD "<rdf:Description" CRS " crs:Tint=\"5\"/>" TAIL;
  const guint32 size = strlen(packet);
  char *path = NULL;
  g_close(g_file_open_tmp("lr-XXXXXX", &path, NULL), NULL);
  dt_app_lr_error_t error;

  // a JPEG with another segment before
  GByteArray *a = g_byte_array_new();
  g_byte_array_append(a, (const guint8 *)"\xff\xd8\xff\xe0\x00\x04zz\xff\xe1", 10);
  const guint32 length = size + 2 + 29;
  g_byte_array_append(a, (const guint8[]){ length >> 8, length & 255 }, 2);
  g_byte_array_append(a, (const guint8 *)"http://ns.adobe.com/xap/1.0/", 29);
  g_byte_array_append(a, (const guint8 *)packet, size);
  g_byte_array_append(a, (const guint8 *)"\xff\xda", 2);
  g_file_set_contents(path, (char *)a->data, a->len, NULL);
  dt_app_lr_file_t *f = dt_app_lr_read_inside(path, &error);
  assert_non_null(f);
  _is(f, "Tint", "5");
  dt_app_lr_file_free(f);

  // a DNG, then one whose packet would be longer than the file
  for(int bad = 0; bad < 2; bad++)
  {
    g_byte_array_set_size(a, 0);
    g_byte_array_append(a, (const guint8 *)"II\x2a\x00", 4);
    _put32(a, 8);
    g_byte_array_append(a, (const guint8 *)"\x01\x00\xbc\x02\x01\x00", 6);
    _put32(a, bad ? 0x7fffffff : size);
    _put32(a, 26);
    _put32(a, 0);
    g_byte_array_append(a, (const guint8 *)packet, size);
    g_file_set_contents(path, (char *)a->data, a->len, NULL);
    f = dt_app_lr_read_inside(path, &error);
    if(bad)
    {
      assert_null(f);
      assert_int_equal(error, DT_APP_LR_NO_SETTINGS);
    }
    else
    {
      assert_non_null(f);
      _is(f, "Tint", "5");
      dt_app_lr_file_free(f);
    }
  }
  g_byte_array_free(a, TRUE);

  g_file_set_contents(path, "\x89PNG\r\n\x1a\n", 8, NULL);
  assert_null(dt_app_lr_read_inside(path, &error));
  assert_int_equal(error, DT_APP_LR_NOT_LOOKED);
  g_unlink(path);
  g_free(path);
}

// whatever is changed in a good file, it is read or refused, and that is all
static void test_noise(void **state)
{
  const char *const good[] = {
    HEAD "<rdf:Description" CRS " crs:Tint=\"5\"><crs:Name><rdf:Alt><rdf:li>a</rdf:li></rdf:Alt>"
    "</crs:Name></rdf:Description>" TAIL,
    "s = { title = \"a\\\"b\", type = \"Develop\", value = { settings = { Tint = -4.5,"
    " ToneCurve = { 0, 0, 255, 255 }, A = true } } }" };
  GRand *rand = g_rand_new_with_seed(7);
  for(int i = 0; i < 20000; i++)
  {
    char *text = g_strdup(good[i % 2]);
    const int length = strlen(text);
    for(int k = g_rand_int_range(rand, 1, 4); k > 0; k--)
      text[g_rand_int_range(rand, 0, length)] = g_rand_int_range(rand, 1, 128);
    dt_app_lr_error_t error;
    dt_app_lr_file_free(dt_app_lr_parse(text, g_rand_int_range(rand, 1, length + 1),
                                        i % 2 ? "a.lrtemplate" : "a.xmp", &error));
    g_free(text);
  }
  g_rand_free(rand);
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(test_attributes_and_elements),
    cmocka_unit_test(test_nested_values_stay_inside),
    cmocka_unit_test(test_sidecar),
    cmocka_unit_test(test_utf16),
    cmocka_unit_test(test_lrtemplate),
    cmocka_unit_test(test_code_is_refused),
    cmocka_unit_test(test_too_deep),
    cmocka_unit_test(test_not_a_preset),
    cmocka_unit_test(test_disk),
    cmocka_unit_test(test_inside),
    cmocka_unit_test(test_noise),
  };
  return cmocka_run_group_tests(tests, NULL, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
