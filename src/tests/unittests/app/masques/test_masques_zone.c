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
/* cmocka unit tests for gui/app/masques/masques_zone.c */

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cmocka.h>

#include "control/conf.h"
#include "gui/app/masques/masques_zone.h"
#include "gui/app/reglages/reglages_calc.h"

#ifdef _WIN32
#include "win/main_wrapper.h"
#endif

// defined in the generated conf_gen.h, compiled into lib_darktable
extern void dt_confgen_init(void);

#define NAME "masque de l'app"

static const float _size[2] = { 600.0f, 400.0f };

static void _free_form(gpointer form)
{
  dt_masks_free_form(form);
}

// a shape stands for one number, that its place holds
static float _value(const dt_app_area_t *a)
{
  const dt_masks_point_gradient_t *p = a->form->points->data;
  return p->anchor[0];
}

// what a person expects, one after the other
static float _in_order(const GPtrArray *areas)
{
  float value = 0.0f;
  for(guint i = 0; i < areas->len; i++)
  {
    const dt_app_area_t *a = g_ptr_array_index(areas, i);
    float v = a->strokes ? _in_order(a->strokes) : _value(a);
    if(a->inverse) v = 1.0f - v;
    value = a->factor ? value * v : MAX(value, v);
  }
  return value;
}

// what darktable makes of the groups (_group_get_mask_roi_flexi() of group.c)
static float _of_group(GList *forms,
                       const dt_masks_form_t *group,
                       const int depth)
{
  assert_true(depth < DT_MASKS_NESTING_MAX);
  const dt_masks_point_group_t *marker = dt_masks_group_marker(group);
  assert_non_null(marker);
  assert_non_null(group->points->next);
  const gboolean product = marker->state & DT_MASKS_STATE_FLEXI_PRODUCT;
  float value = product ? 1.0f : 0.0f;
  for(const GList *l = group->points->next; l; l = g_list_next(l))
  {
    const dt_masks_point_group_t *m = l->data;
    const dt_masks_form_t *form = dt_masks_get_from_id_ext(forms, m->formid);
    assert_non_null(form);
    float v;
    if(form->type & DT_MASKS_GROUP)
      v = _of_group(forms, form, depth + 1);
    else
      v = ((dt_masks_point_gradient_t *)form->points->data)->anchor[0];
    if(m->state & DT_MASKS_STATE_INVERSE) v = 1.0f - v;
    v *= m->opacity;
    value = product ? value * v : MAX(value, v);
  }
  return marker->state & DT_MASKS_STATE_OP_INVERT ? 1.0f - value : value;
}

static dt_app_area_t *_add_value(dt_app_zone_t *zone,
                                 const dt_app_combine_t combine,
                                 const float value)
{
  const float n[DT_APP_AREA_NUMBERS] = { value, 0.2f, value, 0.8f };
  return dt_app_zone_add(zone, DT_APP_AREA_LINEAR, combine, n, _size);
}

// strokes that hold a number too
static void _brush_values(GRand *rand,
                          dt_app_area_t *brush)
{
  const int n = g_rand_int_range(rand, 1, 7);
  dt_app_zone_t *strokes = dt_app_zone_new();
  for(int i = 0; i < n; i++)
    _add_value(strokes, g_rand_boolean(rand) ? DT_APP_COMBINE_SUBTRACT : DT_APP_COMBINE_ADD,
               g_rand_double(rand));
  GPtrArray *empty = brush->strokes;
  brush->strokes = strokes->areas;
  strokes->areas = empty;
  dt_app_zone_free(strokes);
}

static void _test_any_list(void **state)
{
  GRand *rand = g_rand_new_with_seed(6);
  for(int t = 0; t < 400; t++)
  {
    dt_app_zone_t *zone = dt_app_zone_new();
    const int n = g_rand_int_range(rand, 1, 8);
    for(int i = 0; i < n; i++)
    {
      if(i && g_rand_int_range(rand, 0, 6) == 0) zone->inverted = !zone->inverted;
      const dt_app_combine_t combine = g_rand_int_range(rand, 0, 3);
      if(g_rand_int_range(rand, 0, 3))
        _add_value(zone, combine, g_rand_double(rand));
      else
        _brush_values(rand, dt_app_zone_add_brush(zone, combine));
    }
    GList *forms = dt_app_zone_write(zone, NULL, 77, NAME);
    assert_non_null(forms);
    const dt_masks_form_t *root = forms->data;
    assert_int_equal(root->formid, 77);
    const float expected = _in_order(zone->areas);
    assert_float_equal(_of_group(forms, root, 0), zone->inverted ? 1.0f - expected : expected, 1e-5);

    dt_app_zone_t *again = dt_app_zone_read(forms, root);
    assert_non_null(again);
    assert_int_equal(again->inverted, zone->inverted);
    assert_int_equal(again->areas->len, zone->areas->len);
    for(guint i = 0; i < zone->areas->len; i++)
    {
      const dt_app_area_t *a = g_ptr_array_index(zone->areas, i);
      const dt_app_area_t *b = g_ptr_array_index(again->areas, i);
      assert_int_equal(a->kind, b->kind);
      assert_int_equal(a->factor, b->factor);
      assert_int_equal(a->inverse, b->inverse);
      if(a->strokes) assert_int_equal(a->strokes->len, b->strokes->len);
    }
    // written again, the shapes keep their ids
    GList *twice = dt_app_zone_write(again, NULL, 77, NAME);
    GArray *before = dt_app_zone_ids(forms, root), *after = dt_app_zone_ids(twice, twice->data);
    assert_int_equal(before->len, g_list_length(forms));
    assert_int_equal(before->len, after->len);
    for(guint i = 0; i < before->len; i++)
    {
      const dt_mask_id_t id = g_array_index(before, dt_mask_id_t, i);
      const dt_masks_form_t *form = dt_masks_get_from_id_ext(forms, id);
      if(!(form->type & DT_MASKS_GROUP)) assert_non_null(dt_masks_get_from_id_ext(twice, id));
    }
    g_array_free(before, TRUE);
    g_array_free(after, TRUE);
    g_list_free_full(twice, _free_form);
    g_list_free_full(forms, _free_form);
    dt_app_zone_free(again);
    dt_app_zone_free(zone);
  }
  g_rand_free(rand);
}

// "add" in an inverted zone adds to what one sees
static void _test_inverted(void **state)
{
  static const float expected[3] = { 0.9f, 0.0f, 0.7f };
  for(int c = DT_APP_COMBINE_ADD; c <= DT_APP_COMBINE_CROSS; c++)
  {
    dt_app_zone_t *zone = dt_app_zone_new();
    _add_value(zone, DT_APP_COMBINE_ADD, 0.0f);
    zone->inverted = TRUE; // all of it: 1
    _add_value(zone, DT_APP_COMBINE_CROSS, 0.7f);
    _add_value(zone, c, c == DT_APP_COMBINE_ADD ? 0.9f : 1.0f);
    const float seen = 1.0f - _in_order(zone->areas);
    // the sum of two halves that fade is not the greater one here
    if(c == DT_APP_COMBINE_ADD)
      assert_true(seen > expected[c]);
    else
      assert_float_equal(seen, expected[c], 1e-5);
    dt_app_zone_free(zone);
  }
}

static void _test_changed_elsewhere(void **state)
{
  dt_app_zone_t *zone = dt_app_zone_new();
  _add_value(zone, DT_APP_COMBINE_ADD, 0.5f);
  _add_value(zone, DT_APP_COMBINE_SUBTRACT, 0.5f);
  GList *forms = dt_app_zone_write(zone, NULL, 5, NAME);
  dt_masks_form_t *root = forms->data;
  dt_masks_point_group_t *member = root->points->next->data;
  member->opacity = 0.5f; // of the group: there is no such thing here
  assert_null(dt_app_zone_read(forms, root));
  member->opacity = 1.0f;
  dt_app_zone_t *read = dt_app_zone_read(forms, root);
  assert_non_null(read);
  dt_app_zone_free(read);
  member->state |= DT_MASKS_STATE_DISABLE;
  assert_null(dt_app_zone_read(forms, root));
  member->state &= ~DT_MASKS_STATE_DISABLE;
  dt_masks_group_marker(root)->state |= DT_MASKS_STATE_FLEXI_SCREEN;
  assert_null(dt_app_zone_read(forms, root));
  g_list_free_full(forms, _free_form);
  dt_app_zone_free(zone);

  zone = dt_app_zone_new();
  dt_app_zone_add_brush(zone, DT_APP_COMBINE_ADD);
  // nothing was painted: darktable would take it for the whole photo
  assert_null(dt_app_zone_write(zone, NULL, 5, NAME));
  dt_app_zone_free(zone);
}

static void _test_numbers(void **state)
{
  const struct { dt_app_area_kind_t kind; float n[DT_APP_AREA_NUMBERS]; } cases[] =
  {
    { DT_APP_AREA_LINEAR, { 0.2f, 0.1f, 0.7f, 0.9f } },
    { DT_APP_AREA_LINEAR, { 0.5f, 0.9f, 0.5f, 0.1f } },
    { DT_APP_AREA_LINEAR, { 0.9f, 0.5f, 0.1f, 0.5f } },
    { DT_APP_AREA_RADIAL, { 0.4f, 0.6f, 0.3f, 0.1f, 50.0f, 0.0f } },
    { DT_APP_AREA_RADIAL, { 0.4f, 0.6f, 0.1f, 0.4f, 20.0f, 30.0f } },
    { DT_APP_AREA_LIGHT, { 60.0f, 100.0f } },
    { DT_APP_AREA_LIGHT, { 0.0f, 100.0f } },
    { DT_APP_AREA_LIGHT, { 0.0f, 25.0f } },
    { DT_APP_AREA_LIGHT, { 3.0f, 98.0f } },
    { DT_APP_AREA_COLOR, { 0.4f, 0.8f, 40.0f } },
    { DT_APP_AREA_COLOR, { 0.01f, 0.8f, 100.0f } },
    { DT_APP_AREA_COLOR, { 0.97f, 1.5f, 1.0f } },
    { DT_APP_AREA_COLOR, { 0.0f, 0.0f, 30.0f } },
  };
  for(int i = 0; i < G_N_ELEMENTS(cases); i++)
  {
    dt_app_zone_t *zone = dt_app_zone_new();
    dt_app_zone_add(zone, cases[i].kind, DT_APP_COMBINE_ADD, cases[i].n, _size);
    GList *forms = dt_app_zone_write(zone, NULL, NO_MASKID, NAME);
    dt_app_zone_t *read = dt_app_zone_read(forms, forms->data);
    assert_non_null(read);
    const dt_app_area_t *a = g_ptr_array_index(read->areas, 0);
    assert_int_equal(a->kind, cases[i].kind);
    float n[DT_APP_AREA_NUMBERS];
    assert_true(dt_app_area_get(a, _size, n));
    for(int k = 0; k < DT_APP_AREA_NUMBERS; k++)
      assert_float_equal(n[k], cases[i].n[k], 1e-3);
    // a range at its full extent must not be taken for one that is not set
    if(a->form->type & DT_MASKS_PARAMETRIC) assert_false(dt_masks_parametric_is_noop(a->form, FALSE));
    g_list_free_full(forms, _free_form);
    dt_app_zone_free(read);
    dt_app_zone_free(zone);
  }
}

static void _test_brush(void **state)
{
  const float line[6] = { 0.1f, 0.1f, 0.2f, 0.2f, 0.4f, 0.2f };
  dt_app_zone_t *zone = dt_app_zone_new();
  dt_app_area_t *brush = dt_app_zone_add_brush(zone, DT_APP_COMBINE_SUBTRACT);
  assert_false(brush->factor);
  dt_app_area_add_stroke(brush, line, 3, 0.05f, 1.0f, TRUE);
  assert_int_equal(brush->strokes->len, 0); // nothing to erase
  dt_app_area_add_stroke(brush, line, 3, 0.05f, 1.0f, FALSE);
  dt_app_area_add_stroke(brush, line, 1, 0.05f, 0.5f, TRUE);
  dt_app_area_add_stroke(brush, line + 2, 1, 0.05f, 0.5f, FALSE);
  GList *forms = dt_app_zone_write(zone, NULL, NO_MASKID, NAME);
  dt_app_zone_t *read = dt_app_zone_read(forms, forms->data);
  assert_non_null(read);
  const dt_app_area_t *a = g_ptr_array_index(read->areas, 0);
  assert_int_equal(a->kind, DT_APP_AREA_BRUSH);
  assert_int_equal(a->strokes->len, 3);
  const dt_app_area_t *first = g_ptr_array_index(a->strokes, 0);
  assert_int_equal(first->form->type, DT_MASKS_BRUSH);
  assert_int_equal(g_list_length(first->form->points), 3);
  const dt_masks_point_brush_t *p = first->form->points->data;
  assert_float_equal(p->corner[0], 0.1f, 1e-6);
  assert_float_equal(p->border[0], 0.1f, 1e-6);
  assert_float_equal(p->hardness, 0.5f, 1e-6);
  assert_true(((dt_app_area_t *)g_ptr_array_index(a->strokes, 1))->inverse);
  g_list_free_full(forms, _free_form);
  dt_app_zone_free(read);
  dt_app_zone_free(zone);
}

static void _test_link(void **state)
{
  GList *forms = dt_app_zone_write_link(NULL, "exposure", 3, 12, NAME);
  assert_int_equal(g_list_length(forms), 2);
  const dt_masks_form_t *root = forms->data;
  const dt_masks_point_raster_t *p = ((dt_masks_form_t *)forms->next->data)->points->data;
  assert_int_equal(root->formid, 12);
  assert_string_equal(p->source, "exposure");
  assert_int_equal(p->instance, 3);
  assert_int_equal(p->id, BLEND_RASTER_ID);
  g_list_free_full(forms, _free_form);
}

static void _test_warmth(void **state)
{
  assert_float_equal(dt_app_warmth_kelvin(100.0), 10000.0, 1.0);
  assert_float_equal(dt_app_warmth_kelvin(0.0), 6504.0, 60.0);
  double before = -1e9;
  for(int w = -100; w <= 100; w += 5)
  {
    double g[3];
    dt_app_warmth_gains(w, g);
    assert_float_equal(g[1], 1.0, 1e-9);
    assert_true(g[0] / g[2] > before); // always warmer
    before = g[0] / g[2];
    assert_float_equal(dt_app_warmth_from_gains(g), w, 0.01);
  }
  double none[3];
  dt_app_warmth_gains(0.0, none);
  for(int c = 0; c < 3; c++) assert_float_equal(none[c], 1.0, 0.0);
}

static void _test_names(void **state)
{
  GList *names = NULL;
  gchar *name = dt_app_mask_new_name("Pinceau", names);
  assert_string_equal(name, "Pinceau");
  names = g_list_append(names, name);
  name = dt_app_mask_new_name("Pinceau", names);
  assert_string_equal(name, "Pinceau 2");
  names = g_list_append(names, name);
  name = dt_app_mask_new_name("Ciel", names);
  assert_string_equal(name, "Ciel");
  g_free(name);
  g_list_free_full(names, g_free);
}

static int _setup(void **state)
{
  // the shapes look at their settings when they are made
  darktable.conf = calloc(1, sizeof(dt_conf_t));
  dt_confgen_init();
  dt_conf_init(darktable.conf, "/nonexistent/darktablerc", FALSE, NULL);
  return 0;
}

int main(int argc, char *argv[])
{
  const struct CMUnitTest tests[] = {
    cmocka_unit_test(_test_any_list),
    cmocka_unit_test(_test_inverted),
    cmocka_unit_test(_test_changed_elsewhere),
    cmocka_unit_test(_test_numbers),
    cmocka_unit_test(_test_brush),
    cmocka_unit_test(_test_link),
    cmocka_unit_test(_test_warmth),
    cmocka_unit_test(_test_names),
  };
  return cmocka_run_group_tests(tests, _setup, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
