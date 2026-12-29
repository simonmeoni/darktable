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

#include "gui/app/versions/versions_dev.h"
#include "common/colorspaces.h"
#include "common/image.h"
#include "common/iop_order.h"
#include "common/mipmap_cache.h"
#include "develop/blend.h"
#include "develop/develop.h"
#include "gui/app/reglages/reglages_panel.h"
#include "gui/app/versions/versions_calc.h"
#include "gui/app/versions/versions_hand.h"
#include "gui/app/versions/versions_state.h"

#include <math.h>
#include <string.h>

/* ---- the photo and its modules ---- */

static gboolean _open(dt_develop_t *dev,
                      const dt_imgid_t imgid)
{
  // darktable develops a photo that it cannot read all the same, as a skull
  dt_mipmap_buffer_t buffer;
  dt_mipmap_cache_get(&buffer, imgid, DT_MIPMAP_FULL, DT_MIPMAP_BLOCKING, 'r');
  const gboolean read = buffer.buf && buffer.width > 0 && buffer.height > 0;
  dt_mipmap_cache_release(&buffer);
  if(!read) return FALSE;
  dt_dev_init(dev, FALSE);
  dt_dev_load_image(dev, imgid);
  dt_dev_pop_history_items_ext(dev, dev->history_end);
  return TRUE;
}

static dt_iop_module_t *_module(const dt_develop_t *dev,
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
    if(((dt_dev_history_item_t *)l->data)->module == module) return TRUE;
  return FALSE;
}

static gboolean _is_masked(const dt_iop_module_t *module)
{
  if(!module || !module->enabled || !(module->flags() & IOP_FLAGS_SUPPORTS_BLENDING))
    return FALSE;
  const dt_develop_blend_params_t *own = module->blend_params;
  const dt_develop_blend_params_t *usual = module->default_blendop_params;
  return (own->mask_mode & ~DEVELOP_MASK_ENABLED)
         || ((own->mask_mode & DEVELOP_MASK_ENABLED)
             && (own->opacity != usual->opacity || own->blend_mode != usual->blend_mode));
}

static guint32 _masked(const dt_develop_t *dev)
{
  guint32 parts = 0;
  for(int part = 0; part < DT_APP_PARTS; part++)
    if(_is_masked(_module(dev, part))) parts |= DT_APP_PART_BIT(part);
  return parts;
}

guint32 dt_app_masked_parts(void)
{
  return darktable.develop ? _masked(darktable.develop) : 0;
}

static dt_app_camera_t _camera(dt_develop_t *dev)
{
  dt_image_t *img = &dev->image_storage;
  double xyz_to_cam[4][3] = { { 0.0 } }, cam_to_xyz[3][4] = { { 0.0 } };
  const gboolean known = dt_image_is_matrix_correction_supported(img)
    && dt_colorspaces_conversion_matrices_xyz(img->adobe_XYZ_to_CAM, img->d65_color_matrix,
                                              xyz_to_cam, cam_to_xyz);
  const double *seen = dev->chroma.as_shot;
  double shot[3] = { 1.0, 1.0, 1.0 };
  if(seen[0] > 0.0 && seen[1] > 0.0 && seen[2] > 0.0)
    for(int c = 0; c < 3; c++) shot[c] = seen[c];
  dt_app_camera_t camera;
  dt_app_camera_init(&camera, known ? (const double (*)[3])xyz_to_cam : NULL, shot);
  dt_app_negative_camera(dev, &camera);
  return camera;
}

/* ---- the balance of a closed section ---- */

// it waits in three parameters of our color balance, see _keep_balance() of
// reglages_modules.c
static const char *const _kept_name[3] = { "shadows_weight", "white_fulcrum",
                                           "highlights_weight" };
static const float _kept_scale[3] = { 0.25f, 1.0f, 0.25f };

static gboolean _kept_balance(const dt_iop_module_t *module,
                              double m[3])
{
  gboolean kept = FALSE;
  for(int c = 0; module && c < 3; c++)
  {
    const float *place = module->so->get_p(module->params, _kept_name[c]);
    const float *neutral = module->so->get_p(module->default_params, _kept_name[c]);
    if(!place || !neutral) return FALSE;
    kept |= *place != *neutral;
    m[c] = *place / _kept_scale[c];
  }
  return kept && !module->enabled;
}

static void _keep_balance(const dt_iop_module_t *module,
                          dt_iop_params_t *params,
                          const dt_app_photo_settings_t *p,
                          const gboolean keep)
{
  double m[3];
  dt_app_wb_multipliers(&p->camera, p->s.v[DT_APP_SET_TEMPERATURE], p->s.v[DT_APP_SET_TINT], m);
  for(int c = 0; c < 3; c++)
  {
    float *place = module->so->get_p(params, _kept_name[c]);
    const float *neutral = module->so->get_p(module->default_params, _kept_name[c]);
    if(place && neutral) *place = keep ? m[c] * _kept_scale[c] : *neutral;
  }
}

/* ---- read ---- */

static void _read(dt_develop_t *dev,
                  const dt_imgid_t imgid,
                  dt_app_photo_settings_t *p)
{
  memset(p, 0, sizeof(*p));
  p->imgid = imgid;
  p->camera = _camera(dev);
  dt_app_settings_neutral(&p->s, &p->camera);
  dt_app_negative_read(dev, &p->negative);
  gboolean on[DT_APP_GROUPS] = { FALSE }, off[DT_APP_GROUPS] = { FALSE };
  for(int part = 0; part < DT_APP_PARTS; part++)
  {
    const dt_app_group_t group = dt_app_part_info(part)->group;
    const dt_iop_module_t *module = _module(dev, part);
    if(!module) continue;
    if(part == DT_APP_PART_LENS && !module->enabled && !_in_history(dev, module)) continue;
    if(part == DT_APP_PART_WHITE_BALANCE && !module->enabled) continue;
    p->elsewhere[part] =
      !dt_app_part_from_params(part, module->so, module->params, &p->camera, &p->s);
    double kept[3];
    const gboolean waits = part == DT_APP_PART_COLOR && !p->camera.positive
                           && _kept_balance(module, kept);
    if(waits)
      for(int i = DT_APP_SET_TEMPERATURE; i <= DT_APP_SET_TINT; i++)
      {
        dt_app_wb_sliders(&p->camera, kept, &p->s.v[DT_APP_SET_TEMPERATURE],
                          &p->s.v[DT_APP_SET_TINT]);
        const dt_app_setting_info_t *info = dt_app_setting_info(i);
        p->s.v[i] = CLAMP(round(p->s.v[i] / info->step) * info->step, info->min, info->max);
      }
    if(!waits && dt_app_part_is_neutral(part, &p->s, &p->camera)) continue;
    (module->enabled ? on : off)[group] = TRUE;
  }
  for(int g = 0; g < DT_APP_GROUPS; g++)
    p->off[g] = off[g] && !on[g] && g != DT_APP_GROUP_PROFILE;
}

typedef struct _open_t
{
  dt_app_photo_settings_t *p;
  guint32 *masked;
} _open_t;

static gboolean _read_open(gpointer data)
{
  _open_t *open = data;
  dt_app_reglages_end();
  if(!dt_app_photo_settings_read(open->p)) return FALSE;
  *open->masked = dt_app_masked_parts();
  return TRUE;
}

gboolean dt_app_dev_read(const dt_imgid_t imgid,
                         dt_app_photo_settings_t *p,
                         guint32 *masked)
{
  // opened since it was asked for
  _open_t open = { p, masked };
  if(dt_app_hand_wait(imgid, _read_open, &open) == DT_APP_HAND_OPEN) return TRUE;
  // reading a photo that was never opened gives it darktable's first modules
  dt_app_state_t before = dt_app_state_read(imgid);
  dt_develop_t dev;
  const gboolean read = _open(&dev, imgid);
  if(read)
  {
    _read(&dev, imgid, p);
    *masked = _masked(&dev);
    dt_dev_cleanup(&dev);
    dt_app_hand_pause();
    if(before.settings != dt_app_state_hash(imgid)) dt_app_state_write(imgid, &before);
  }
  dt_app_state_clear(imgid, &before);
  dt_app_hand_back(imgid);
  return read;
}

/* ---- write ---- */

static void _add(dt_develop_t *dev,
                 dt_iop_module_t *module)
{
  dt_dev_add_history_item_ext(dev, module, FALSE, TRUE);
}

// always in the same order, whatever the one that was used first
static void _put_in_order(dt_develop_t *dev,
                          dt_iop_module_t *module,
                          dt_iop_module_t *base,
                          const dt_app_part_t part)
{
  const char *op = dt_app_part_info(part)->op;
  for(int p = part - 1; p >= 0; p--)
  {
    dt_iop_module_t *before = strcmp(dt_app_part_info(p)->op, op) ? NULL : _module(dev, p);
    if(!before) continue;
    dt_ioppr_move_iop_after(dev, module, before);
    return;
  }
  for(int p = part + 1; p < DT_APP_PARTS; p++)
  {
    dt_iop_module_t *after = strcmp(dt_app_part_info(p)->op, op) ? NULL : _module(dev, p);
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
  if(!_in_history(dev, base)) _add(dev, base);
  dt_iop_module_t *module = dt_dev_module_duplicate_ext(dev, base, FALSE);
  if(!module) return NULL;
  _put_in_order(dev, module, base, part);
  g_strlcpy(module->multi_name, info->name, sizeof(module->multi_name));
  dt_app_negative_order(dev);
  // or darktable would replace the name by the one of a preset
  module->multi_name_hand_edited = TRUE;
  dt_iop_reload_defaults(module);
  memcpy(module->params, module->default_params, module->params_size);
  module->enabled = FALSE;
  return module;
}

static void _write_part(dt_develop_t *dev,
                        const dt_app_photo_settings_t *p,
                        const dt_app_part_t part)
{
  const gboolean neutral = dt_app_part_is_neutral(part, &p->s, &p->camera);
  const gboolean off = p->off[dt_app_part_info(part)->group];
  const gboolean keep = part == DT_APP_PART_COLOR && off
    && !dt_app_part_is_neutral(DT_APP_PART_WHITE_BALANCE, &p->s, &p->camera);

  dt_iop_module_t *module = _module(dev, part);
  if(!module)
  {
    if(neutral && !keep) return;
    module = _make(dev, part);
    if(!module) return;
  }

  dt_iop_params_t *params = g_memdup(module->params, module->params_size);
  gboolean enabled = !neutral && !off;
  if(part == DT_APP_PART_WHITE_BALANCE && !enabled)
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
      if(set && !*set) memcpy(params, module->default_params, module->params_size);
      if(set) *set = TRUE;
    }
    dt_app_part_to_params(part, &p->s, &p->camera, module->so, params);
  }
  if(part == DT_APP_PART_COLOR) _keep_balance(module, params, p, keep);

  if(enabled != module->enabled || memcmp(params, module->params, module->params_size))
  {
    memcpy(module->params, params, module->params_size);
    module->enabled = enabled;
    _add(dev, module);
  }
  g_free(params);
}

// it converts it too, for good
static void _look_for_roll(dt_develop_t *dev,
                           const dt_app_negative_state_t *from,
                           dt_app_negative_seen_t *seen)
{
  const dt_app_negative_state_t turned = { .converted = TRUE };
  if(dt_app_negative_needs_place(dev, &turned)) _make(dev, DT_APP_PART_WARMTH);
  const dt_app_negative_look_t look = dt_app_negative_roll(from);
  dt_app_negative_look(dev, &look, seen);
}

/* the photos of a roll share their film: the base, the balance and the sliders
   are those of the photo copied. How dense each one is belongs to it alone, and
   is looked for again. TRUE: this is no negative */
static gboolean _paste_negative(dt_develop_t *dev,
                                const dt_app_negative_state_t *from)
{
  dt_app_negative_seen_t seen;
  _look_for_roll(dev, from, &seen);
  dt_app_negative_state_t to;
  dt_app_negative_read(dev, &to);
  to.converted = TRUE;
  to.off = from->off;
  to.n = dt_app_negative_for_roll(from, &seen);
  dt_app_negative_write(dev, &to);
  return seen.positive;
}

static void _turn(dt_develop_t *dev,
                  const dt_app_copied_t *copied)
{
  dt_app_negative_state_t to;
  dt_app_negative_read(dev, &to);
  if(!dt_app_negative_apply(&to, copied->reason, &copied->seen)) return;
  if(dt_app_negative_needs_place(dev, &to)) _make(dev, DT_APP_PART_WARMTH);
  dt_app_negative_write(dev, &to);
}

gboolean dt_app_dev_look(const dt_imgid_t imgid,
                         const dt_app_negative_state_t *from,
                         dt_app_negative_seen_t *seen)
{
  dt_develop_t dev;
  if(!_open(&dev, imgid)) return FALSE;
  _look_for_roll(&dev, from, seen);
  dt_dev_cleanup(&dev);
  return TRUE;
}

gboolean dt_app_dev_write(const dt_imgid_t imgid,
                          const dt_app_copied_t *copied,
                          gboolean *positive)
{
  *positive = FALSE;
  dt_develop_t dev;
  if(!_open(&dev, imgid)) return FALSE;
  if(copied->turned)
    _turn(&dev, copied);
  else if(copied->parts & DT_APP_NEGATIVE_BIT)
    *positive = _paste_negative(&dev, &copied->negative);
  dt_app_photo_settings_t p;
  _read(&dev, imgid, &p);
  dt_app_copy_onto(&copied->s, &copied->camera, copied->parts, &p.camera, &p.s);
  guint32 parts = copied->parts;
  if(parts & DT_APP_PART_BIT(DT_APP_PART_WHITE_BALANCE)) parts |= DT_APP_PART_BIT(DT_APP_PART_WARMTH);
  for(int part = 0; part < DT_APP_PARTS; part++)
    if(parts & DT_APP_PART_BIT(part)) _write_part(&dev, &p, part);
  dt_app_negative_order(&dev);
  dt_app_hand_pause();
  dt_database_start_transaction(darktable.db);
  dt_dev_write_history_ext(&dev, imgid);
  dt_database_release_transaction(darktable.db);
  dt_dev_cleanup(&dev);
  return TRUE;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
