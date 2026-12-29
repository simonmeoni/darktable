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

#include "gui/app/prereglages/prereglages_apply.h"

#include "common/colorspaces.h"
#include "common/database.h"
#include "common/image.h"
#include "common/image_cache.h"
#include "common/iop_order.h"
#include "common/mipmap_cache.h"
#include "common/tags.h"
#include "gui/app/reglages/reglages_modules.h"
#include "gui/app/versions/versions_hand.h"

#include <math.h>
#include <string.h>

/* what reglages_modules.c does for the photo on screen, for any develop: no
   widget, no signal, no undo */

static dt_iop_module_t *_part_module(const dt_develop_t *dev,
                                     const dt_app_part_t part)
{
  const dt_app_part_info_t *info = dt_app_part_info(part);
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    dt_iop_module_t *module = l->data;
    if(dt_iop_module_is(module, info->op)
       && (info->name ? !g_strcmp0(module->multi_name, info->name) : module->multi_priority == 0))
      return module;
  }
  return NULL;
}

static gboolean _in_history(const dt_develop_t *dev,
                            const dt_iop_module_t *module)
{
  int i = 0;
  for(const GList *l = dev->history; l && i < dev->history_end; l = g_list_next(l), i++)
    if(((const dt_dev_history_item_t *)l->data)->module == module) return TRUE;
  return FALSE;
}

// always in the order of the parts, as reglages_modules.c
static void _put_in_order(dt_develop_t *dev,
                          dt_iop_module_t *module,
                          dt_iop_module_t *base,
                          const dt_app_part_t part)
{
  const char *op = dt_app_part_info(part)->op;
  for(int p = part - 1; p >= 0; p--)
  {
    dt_iop_module_t *before = strcmp(dt_app_part_info(p)->op, op) ? NULL : _part_module(dev, p);
    if(!before) continue;
    dt_ioppr_move_iop_after(dev, module, before);
    return;
  }
  for(int p = part + 1; p < DT_APP_PARTS; p++)
  {
    dt_iop_module_t *after = strcmp(dt_app_part_info(p)->op, op) ? NULL : _part_module(dev, p);
    if(!after) continue;
    dt_ioppr_move_iop_before(dev, module, after);
    return;
  }
  dt_ioppr_move_iop_after(dev, module, base);
}

static dt_iop_module_t *_make(dt_develop_t *dev,
                              const dt_app_part_t part)
{
  const dt_app_part_info_t *info = dt_app_part_info(part);
  dt_iop_module_t *base = dt_iop_get_module_by_op_priority(dev->iop, info->op, 0);
  if(!base || !info->name) return NULL;
  // darktable needs the first instance in the history before another one
  if(!_in_history(dev, base)) dt_dev_add_history_item_ext(dev, base, FALSE, TRUE);
  dt_iop_module_t *module = dt_dev_module_duplicate_ext(dev, base, FALSE);
  if(!module) return NULL;
  dt_iop_reload_defaults(module);
  _put_in_order(dev, module, base, part);
  g_strlcpy(module->multi_name, info->name, sizeof(module->multi_name));
  module->multi_name_hand_edited = TRUE;
  dt_app_negative_order(dev);
  module->enabled = FALSE;
  return module;
}

static void _read_camera(const dt_develop_t *dev,
                         dt_app_camera_t *camera)
{
  dt_image_t img = dev->image_storage;
  double xyz_to_cam[4][3] = { { 0.0 } }, cam_to_xyz[3][4] = { { 0.0 } };
  const gboolean known = dt_image_is_matrix_correction_supported(&img)
    && dt_colorspaces_conversion_matrices_xyz(img.adobe_XYZ_to_CAM, img.d65_color_matrix,
                                              xyz_to_cam, cam_to_xyz);
  const double *as_shot = dev->chroma.as_shot;
  double shot[3] = { 1.0, 1.0, 1.0 };
  if(as_shot[0] > 0.0 && as_shot[1] > 0.0 && as_shot[2] > 0.0)
    for(int c = 0; c < 3; c++) shot[c] = as_shot[c];
  dt_app_camera_init(camera, known ? (const double (*)[3])xyz_to_cam : NULL, shot);
  dt_app_negative_camera(dev, camera);
}

// where a section with a closed eye keeps its white balance, see _keep_balance()
// in reglages_modules.c
static const char *const _kept_name[3] = { "shadows_weight", "white_fulcrum",
                                           "highlights_weight" };
static const float _kept_scale[3] = { 0.25f, 1.0f, 0.25f };

static gboolean _take_kept_balance(const dt_iop_module_t *module,
                                   const dt_app_camera_t *camera,
                                   dt_app_settings_t *s)
{
  gboolean kept = FALSE;
  double m[3];
  for(int c = 0; c < 3; c++)
  {
    const float *place = module->so->get_p(module->params, _kept_name[c]);
    const float *neutral = module->so->get_p(module->default_params, _kept_name[c]);
    if(!place || !neutral) return FALSE;
    kept |= *place != *neutral;
    m[c] = *place / _kept_scale[c];
  }
  if(!kept || module->enabled) return FALSE;
  dt_app_wb_sliders(camera, m, &s->v[DT_APP_SET_TEMPERATURE], &s->v[DT_APP_SET_TINT]);
  for(int i = DT_APP_SET_TEMPERATURE; i <= DT_APP_SET_TINT; i++)
  {
    const dt_app_setting_info_t *info = dt_app_setting_info(i);
    const double near = round(s->v[i] / info->step) * info->step;
    if(fabs(s->v[i] - near) < 0.01 * info->step) s->v[i] = near;
    s->v[i] = CLAMP(s->v[i], info->min, info->max);
  }
  return TRUE;
}

// hidden: the parts whose values wait behind a closed eye
static void _read(const dt_develop_t *dev,
                  const dt_app_camera_t *camera,
                  dt_app_settings_t *s,
                  guint32 *hidden)
{
  *hidden = 0;
  dt_app_settings_neutral(s, camera);
  for(int part = 0; part < DT_APP_PARTS; part++)
  {
    const dt_iop_module_t *module = _part_module(dev, part);
    if(!module) continue;
    if(part == DT_APP_PART_LENS && !module->enabled && !_in_history(dev, module)) continue;
    if(part == DT_APP_PART_WHITE_BALANCE && !module->enabled) continue;
    dt_app_part_from_params(part, module->so, module->params, camera, s);
    if(part == DT_APP_PART_COLOR && !camera->positive && _take_kept_balance(module, camera, s))
      *hidden |= DT_APP_PART_BIT(part) | DT_APP_PART_BIT(DT_APP_PART_WHITE_BALANCE);
    if(!module->enabled && !dt_app_part_is_neutral(part, s, camera))
      *hidden |= DT_APP_PART_BIT(part);
  }
  *hidden &= ~dt_app_group_parts(DT_APP_GROUP_PROFILE);
}

static void _write(dt_develop_t *dev,
                   const dt_app_part_t part,
                   const dt_app_settings_t *s,
                   const dt_app_camera_t *camera)
{
  const gboolean neutral = dt_app_part_is_neutral(part, s, camera);
  dt_iop_module_t *module = _part_module(dev, part);
  if(!module && neutral) return;
  if(!module) module = _make(dev, part);
  if(!module) return;

  dt_iop_params_t *params = malloc(module->params_size);
  memcpy(params, module->params, module->params_size);
  gboolean enabled = !neutral;
  if(part == DT_APP_PART_WHITE_BALANCE && neutral)
  {
    memcpy(params, module->default_params, module->params_size);
    enabled = module->default_enabled;
  }
  else
  {
    if(part == DT_APP_PART_LENS)
    {
      // until this is said, the module takes its own defaults for ours
      gboolean *set = module->so->get_p(params, "has_been_set");
      if(!*set) memcpy(params, module->default_params, module->params_size);
      *set = TRUE;
    }
    dt_app_part_to_params(part, s, camera, module->so, params);
  }
  for(int c = 0; part == DT_APP_PART_COLOR && c < 3; c++)
  {
    float *place = module->so->get_p(params, _kept_name[c]);
    const float *usual = module->so->get_p(module->default_params, _kept_name[c]);
    if(place && usual) *place = *usual;
  }
  if(enabled != module->enabled || memcmp(params, module->params, module->params_size))
  {
    memcpy(module->params, params, module->params_size);
    module->enabled = enabled;
    dt_dev_add_history_item_ext(dev, module, FALSE, TRUE);
  }
  free(params);
}

void dt_app_translation_put(dt_develop_t *dev,
                            const dt_app_translation_t *t,
                            const double amount)
{
  if(amount <= 0.0) return;
  dt_app_camera_t camera;
  dt_app_settings_t base, s;
  guint32 hidden, parts = dt_app_translation_parts(t);
  _read_camera(dev, &camera);
  _read(dev, &camera, &base, &hidden);
  dt_app_translation_mix(t, amount, &base, &camera, &s);
  // a section that is written shows itself again, all of it
  for(int g = 0; g < DT_APP_GROUPS; g++)
  {
    const guint32 all = dt_app_group_parts(g);
    if(parts & all) parts |= hidden & all;
  }
  if(parts & DT_APP_PART_BIT(DT_APP_PART_WHITE_BALANCE)) parts |= DT_APP_PART_BIT(DT_APP_PART_WARMTH);
  for(int part = 0; part < DT_APP_PARTS; part++)
    if(parts & DT_APP_PART_BIT(part)) _write(dev, part, &s, &camera);
  dt_app_negative_order(dev);
}

/* ---- photos of the library ---- */

dt_develop_t *dt_app_develop_prepare(const dt_imgid_t imgid)
{
  dt_develop_t *dev = malloc(sizeof(dt_develop_t));
  dt_dev_init(dev, FALSE);
  const dt_image_t *image = dt_image_cache_get(imgid, 'r');
  dev->image_storage = *image;
  dt_image_cache_read_release(image);
  dev->requested_id = imgid;
  dev->iop = dt_iop_load_modules(dev);
  return dev;
}

void dt_app_develop_read(dt_develop_t *dev)
{
  dt_dev_read_history_ext(dev, dev->image_storage.id, FALSE);
  dt_dev_pop_history_items_ext(dev, dev->history_end);
}

dt_develop_t *dt_app_develop_open(const dt_imgid_t imgid)
{
  // the camera's white balance is only known once the raw is read
  dt_mipmap_buffer_t buf;
  dt_mipmap_cache_get(&buf, imgid, DT_MIPMAP_FULL, DT_MIPMAP_BLOCKING, 'r');
  const gboolean good = buf.buf && buf.width && buf.height;
  dt_mipmap_cache_release(&buf);
  if(!good) return NULL;

  dt_develop_t *dev = malloc(sizeof(dt_develop_t));
  dt_dev_init(dev, FALSE);
  dt_dev_load_image(dev, imgid);
  dt_dev_pop_history_items_ext(dev, dev->history_end);
  return dev;
}

void dt_app_develop_write_rows(dt_develop_t *dev)
{
  const dt_imgid_t imgid = dev->image_storage.id;
  dt_dev_write_history_ext(dev, imgid);
  guint tag = 0;
  if(dt_tag_new("darktable|changed", &tag)) dt_tag_attach(tag, imgid, FALSE, FALSE);
  dt_image_cache_set_change_timestamp(imgid);
}

void dt_app_develop_write(dt_develop_t *dev)
{
  dt_database_start_transaction(darktable.db);
  dt_app_develop_write_rows(dev);
  dt_database_release_transaction(darktable.db);
}

void dt_app_develop_close(dt_develop_t *dev)
{
  dt_dev_cleanup(dev);
  free(dev);
}

gboolean dt_app_preset_put(const dt_imgid_t imgid,
                           gpointer data)
{
  const dt_app_preset_t *preset = data;
  dt_develop_t *dev = dt_app_develop_open(imgid);
  if(!dev) return FALSE;
  dt_app_translation_put(dev, preset->t, 100.0);
  dt_app_hand_pause();
  dt_app_develop_write(dev);
  dt_app_develop_close(dev);
  return TRUE;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
