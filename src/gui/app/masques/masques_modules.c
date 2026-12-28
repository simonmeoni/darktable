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
#include "gui/app/masques/masques_modules.h"

#include "common/iop_order.h"
#include "control/control.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "develop/pixelpipe_hb.h"
#include "gui/accelerators.h"
#include "gui/app/app_module.h"
#include "gui/app/app_shell.h"
#include "gui/app/masques/masques.h"
#include "gui/app/reglages/negatif_modules.h"
#include "gui/app/reglages/reglages_modules.h"

#include <math.h>
#include <string.h>

#define ZONE "masque de l'app"     // name of the group that has the zone
#define SKIN "peau de l'app"        // the same for the skin
#define PREFIX DT_APP_MASK_PREFIX   // name of the instances, for darktable's panel

typedef enum _part_t
{
  _EXPOSURE = 0, // the one with the zone
  _TONES,
  _TEMPERATURE,
  _CONTRAST,
  _SATURATION,
  _TEXTURE,
  _CLARITY,
  _PARTS, // of a mask
  _SKIN = _PARTS,
  _PARTS_AND_SKIN
} _part_t;

#define NO_PART DT_APP_PARTS

// dt_adaptation_t and dt_illuminant_t of common/: their headers hold functions
// that only one file of the library can have
#define LINEAR_BRADFORD 0
#define ILLUMINANT_PIPE 0

static const struct
{
  const char *op;
  const char *group;  // name of the group of its mask
  const char *suffix; // two instances of one module are told apart
  dt_app_part_t part; // the same one for the whole photo
} _parts[_PARTS_AND_SKIN] =
{
  [_EXPOSURE] = { "exposure", ZONE, "", DT_APP_PART_EXPOSURE },
  [_TONES] = { "toneequal", ZONE ", tons", "", DT_APP_PART_TONES },
  [_TEMPERATURE] = { "channelmixerrgb", ZONE ", température", "", NO_PART },
  [_CONTRAST] = { "colorbalancergb", ZONE ", contraste", " (contraste)", DT_APP_PART_CONTRAST },
  [_SATURATION] = { "colorbalancergb", ZONE ", saturation", " (saturation)", DT_APP_PART_COLOR },
  [_TEXTURE] = { "diffuse", ZONE ", texture", "", DT_APP_PART_TEXTURE },
  [_CLARITY] = { "bilat", ZONE ", clarté", "", DT_APP_PART_CLARITY },
  [_SKIN] = { "atrous", SKIN, "", NO_PART },
};

static const struct { _part_t part; dt_app_setting_t setting; } _locals[DT_APP_LOCALS] =
{
  [DT_APP_LOCAL_EXPOSURE] = { _EXPOSURE, DT_APP_SET_EXPOSURE },
  [DT_APP_LOCAL_CONTRAST] = { _CONTRAST, DT_APP_SET_CONTRAST },
  [DT_APP_LOCAL_HIGHLIGHTS] = { _TONES, DT_APP_SET_HIGHLIGHTS },
  [DT_APP_LOCAL_SHADOWS] = { _TONES, DT_APP_SET_SHADOWS },
  [DT_APP_LOCAL_TEMPERATURE] = { _TEMPERATURE, DT_APP_SETTINGS },
  [DT_APP_LOCAL_SATURATION] = { _SATURATION, DT_APP_SET_SATURATION },
  [DT_APP_LOCAL_TEXTURE] = { _TEXTURE, DT_APP_SET_TEXTURE },
  [DT_APP_LOCAL_CLARITY] = { _CLARITY, DT_APP_SET_CLARITY },
};

static struct
{
  int level;         // of begin()
  gboolean recorded;
  GSList *written;   // instances whose controls in darktable are to be updated
} _m;

/* ---- what is there ---- */

static dt_develop_t *_dev(void)
{
  dt_develop_t *dev = darktable.develop;
  return dt_app_view() == DT_APP_PHOTO && dev && !dev->gui_leaving && dev->iop
         && dt_is_valid_imgid(dev->image_storage.id) ? dev : NULL;
}

/* a pipe that reads the history sets each module back to its defaults for some
   milliseconds (dt_dev_pixelpipe_synch_all()), its mask included. It has this
   lock then, which the same thread may take again. */
static void _lock(dt_develop_t *dev) ACQUIRE(dev->history_mutex)
{
  dt_pthread_mutex_lock(&dev->history_mutex);
}

static void _unlock(dt_develop_t *dev) RELEASE(dev->history_mutex)
{
  dt_pthread_mutex_unlock(&dev->history_mutex);
}

static dt_masks_form_t *_root(const dt_develop_t *dev,
                              const dt_iop_module_t *module)
{
  const dt_develop_blend_params_t *b = module->blend_params;
  if(!b || !(module->flags() & IOP_FLAGS_SUPPORTS_BLENDING)
     || !(b->mask_mode & DEVELOP_MASK_FLEXI) || !dt_is_valid_maskid(b->mask_id))
    return NULL;
  dt_masks_form_t *root = dt_masks_get_from_id(dev, b->mask_id);
  return root && (g_str_has_prefix(root->name, ZONE) || !strcmp(root->name, SKIN)) ? root : NULL;
}

static gboolean _is_part(const dt_develop_t *dev,
                         const dt_iop_module_t *module,
                         const _part_t part)
{
  if(!dt_iop_module_is(module, _parts[part].op)) return FALSE;
  const dt_masks_form_t *root = _root(dev, module);
  return root && !strcmp(root->name, _parts[part].group);
}

gboolean dt_app_masques_is_ours(const dt_iop_module_t *module)
{
  dt_develop_t *dev = _dev();
  if(!dev) return FALSE;
  gboolean ours = FALSE;
  _lock(dev);
  for(int p = 0; p < _PARTS_AND_SKIN && !ours; p++) ours = _is_part(dev, module, p);
  _unlock(dev);
  return ours;
}

static dt_iop_module_t *_carrier(const dt_develop_t *dev,
                                 const dt_mask_id_t id)
{
  if(!dt_is_valid_maskid(id)) return NULL;
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    dt_iop_module_t *module = l->data;
    if(_is_part(dev, module, _EXPOSURE) && module->blend_params->mask_id == id) return module;
  }
  return NULL;
}

static dt_iop_module_t *_instance(const dt_develop_t *dev,
                                  const dt_iop_module_t *carrier,
                                  const _part_t part)
{
  if(part == _EXPOSURE) return (dt_iop_module_t *)carrier;
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    dt_iop_module_t *module = l->data;
    if(_is_part(dev, module, part)
       && dt_masks_group_find_raster_of(dev->forms, _root(dev, module), carrier, NO_MASKID, TRUE))
      return module;
  }
  return NULL;
}

dt_iop_module_t *dt_app_mask_module(const dt_mask_id_t id)
{
  dt_develop_t *dev = _dev();
  if(!dev) return NULL;
  _lock(dev);
  dt_iop_module_t *module = _carrier(dev, id);
  _unlock(dev);
  return module;
}

gboolean dt_app_mask_photo_size(float size[2])
{
  const dt_develop_t *dev = _dev();
  const dt_dev_pixelpipe_t *pipe = dev ? dev->full.pipe : NULL;
  if(!pipe || pipe->iwidth < 1 || pipe->iheight < 1) return FALSE;
  size[0] = pipe->iwidth;
  size[1] = pipe->iheight;
  return TRUE;
}

/* ---- the numbers ---- */

// only the white balance of the whole photo needs a camera
static const dt_app_camera_t *_camera(void)
{
  static dt_app_camera_t camera;
  if(camera.shown == 0.0)
    dt_app_camera_init(&camera, NULL, (const double[3]){ 1.0, 1.0, 1.0 });
  return &camera;
}

static float *_real(const dt_iop_module_t *module,
                    const void *params,
                    const char *name)
{
  float *place = module->so->get_p(params, name);
  if(!place)
    dt_print(DT_DEBUG_ALWAYS, "[app] module %s has no parameter %s", module->op, name);
  return place;
}

static const char *const _cones[3] = { "red", "green", "blue" };

static void _to_params(const dt_iop_module_t *module,
                       const _part_t part,
                       const double v[DT_APP_LOCALS],
                       dt_iop_params_t *params)
{
  if(_parts[part].part != NO_PART)
  {
    dt_app_settings_t s;
    dt_app_settings_neutral(&s, _camera());
    for(int i = 0; i < DT_APP_LOCALS; i++)
      if(_locals[i].part == part) s.v[_locals[i].setting] = v[i];
    dt_app_part_to_params(_parts[part].part, &s, _camera(), module->so, params);
    return;
  }
  // the three cones of Bradford, each by its own number: a balance as that of
  // the whole photo, but not on the colors of the sensor, that are gone here
  double gains[3];
  dt_app_warmth_gains(v[DT_APP_LOCAL_TEMPERATURE], gains);
  *(int *)_real(module, params, "adaptation") = LINEAR_BRADFORD;
  *(int *)_real(module, params, "illuminant") = ILLUMINANT_PIPE;
  *_real(module, params, "gamut") = 0.0f;
  *(int *)_real(module, params, "clip") = FALSE;
  for(int c = 0; c < 3; c++)
  {
    float *row = _real(module, params, _cones[c]);
    for(int k = 0; k < 3; k++) row[k] = k == c ? gains[c] : 0.0f;
  }
}

static gboolean _from_params(const dt_iop_module_t *module,
                             const _part_t part,
                             double v[DT_APP_LOCALS])
{
  gboolean ours = TRUE;
  if(_parts[part].part != NO_PART)
  {
    dt_app_settings_t s;
    dt_app_settings_neutral(&s, _camera());
    ours = dt_app_part_from_params(_parts[part].part, module->so, module->params, _camera(), &s);
    for(int i = 0; i < DT_APP_LOCALS; i++)
      if(_locals[i].part == part)
      {
        const dt_app_setting_info_t *info = dt_app_setting_info(_locals[i].setting);
        const double near = round(s.v[_locals[i].setting] / info->step) * info->step;
        v[i] = fabs(near - s.v[_locals[i].setting]) < 0.01 * info->step
          ? near : s.v[_locals[i].setting];
      }
    return ours;
  }
  double gains[3], again[3];
  for(int c = 0; c < 3; c++) gains[c] = _real(module, module->params, _cones[c])[c];
  v[DT_APP_LOCAL_TEMPERATURE] = round(dt_app_warmth_from_gains(gains) * 100.0) / 100.0;
  dt_app_warmth_gains(v[DT_APP_LOCAL_TEMPERATURE], again);
  for(int c = 0; c < 3; c++)
  {
    const float *row = _real(module, module->params, _cones[c]);
    for(int k = 0; k < 3; k++) ours = ours && fabs(row[k] - (k == c ? again[c] : 0.0)) < 1e-3;
  }
  return ours;
}

static gboolean _is_neutral(const _part_t part,
                            const double v[DT_APP_LOCALS])
{
  for(int i = 0; i < DT_APP_LOCALS; i++)
    if(_locals[i].part == part && v[i] != 0.0) return FALSE;
  return TRUE;
}

/* ---- the list ---- */

void dt_app_mask_free(dt_app_mask_t *mask)
{
  if(!mask) return;
  dt_app_zone_free(mask->zone);
  g_free(mask);
}

static void _free_mask(gpointer mask)
{
  dt_app_mask_free(mask);
}

void dt_app_masks_free(GList *masks)
{
  g_list_free_full(masks, _free_mask);
}

GList *dt_app_masks_list(void)
{
  dt_develop_t *dev = _dev();
  if(!dev) return NULL;
  GList *masks = NULL;
  _lock(dev);
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    const dt_iop_module_t *carrier = l->data;
    if(!_is_part(dev, carrier, _EXPOSURE)) continue;
    dt_app_mask_t *m = g_new0(dt_app_mask_t, 1);
    m->id = carrier->blend_params->mask_id;
    g_strlcpy(m->name, g_str_has_prefix(carrier->multi_name, PREFIX)
              ? carrier->multi_name + strlen(PREFIX) : carrier->multi_name, sizeof(m->name));
    m->off = !carrier->enabled;
    m->zone = dt_app_zone_read(dev->forms, _root(dev, carrier));
    for(int p = 0; p < _PARTS; p++)
    {
      const dt_iop_module_t *module = _instance(dev, carrier, p);
      if(!module) continue;
      // one that is off while the mask is on was brought back to zero by its
      // slider, or switched off in darktable: either way it does nothing
      const gboolean ours = _from_params(module, p, m->v);
      const gboolean idle = !module->enabled && carrier->enabled;
      for(int i = 0; i < DT_APP_LOCALS; i++)
        if(_locals[i].part == p)
        {
          m->elsewhere[i] = !ours || (idle && m->v[i] != 0.0);
          if(idle) m->v[i] = 0.0;
        }
    }
    masks = g_list_append(masks, m);
  }
  _unlock(dev);
  return masks;
}

gboolean dt_app_masks_any(void)
{
  dt_develop_t *dev = _dev();
  if(!dev) return FALSE;
  gboolean any = FALSE;
  _lock(dev);
  for(const GList *l = dev->iop; l && !any; l = g_list_next(l))
    any = _is_part(dev, l->data, _EXPOSURE);
  _unlock(dev);
  return any;
}

/* ---- the history ---- */

void dt_app_masks_begin(void)
{
  _m.level++;
}

void dt_app_masks_end(void)
{
  if(!_m.level || --_m.level) return;
  dt_develop_t *dev = darktable.develop;
  // the controls of darktable follow once, not at every move of the hand
  for(GSList *l = _m.written; dev && l; l = g_slist_next(l))
    if(g_list_find(dev->iop, l->data)) dt_iop_gui_update(l->data);
  g_slist_free(_m.written);
  _m.written = NULL;
  if(_m.recorded && dev) dt_dev_undo_end_record(dev);
  _m.recorded = FALSE;
}

gboolean dt_app_masks_editing(void)
{
  return _m.level > 0;
}

// what was there is only copied once something changes
static void _record(dt_develop_t *dev)
{
  if(!_m.recorded) dt_dev_undo_start_record(dev);
  _m.recorded = TRUE;
}

static void _was_written(dt_iop_module_t *module)
{
  if(!g_slist_find(_m.written, module)) _m.written = g_slist_prepend(_m.written, module);
}

static void _set_name(dt_iop_module_t *module,
                      const char *name,
                      const _part_t part)
{
  g_snprintf(module->multi_name, sizeof(module->multi_name), PREFIX "%s%s", name,
             _parts[part].suffix);
  // cut in the middle of a letter, it would not be text any more
  char *end = NULL;
  if(!g_utf8_validate(module->multi_name, -1, (const char **)&end)) *end = '\0';
  // or darktable would replace it by the name of a preset
  module->multi_name_hand_edited = TRUE;
}

static dt_iop_module_t *_last_of(const dt_develop_t *dev,
                                 const dt_iop_module_so_t *so)
{
  dt_iop_module_t *last = NULL;
  for(const GList *l = dev->iop; l; l = g_list_next(l))
  {
    dt_iop_module_t *module = l->data;
    if(module->so == so && module->iop_order != INT_MAX) last = module;
  }
  return last;
}

// as dt_iop_gui_duplicate() does, without giving it the focus nor opening it
static dt_iop_module_t *_make(dt_develop_t *dev,
                              const _part_t part,
                              const char *name)
{
  dt_iop_module_t *base = dt_app_module(_parts[part].op);
  if(!base) return NULL;
  dt_iop_module_t *last = _last_of(dev, base->so);
  // darktable needs the first instance in the history before another one
  dt_dev_add_history_item(dev, base, FALSE);

  DT_ENTER_GUI_UPDATE();
  dt_iop_module_t *module = dt_dev_module_duplicate_ext(dev, base, FALSE);
  DT_LEAVE_GUI_UPDATE();
  if(!module) return NULL;
  dt_ioppr_move_iop_after(dev, module, last);
  _set_name(module, name, part);
  dt_app_negative_order(dev);

  dt_iop_gui_init(module);
  dt_iop_gui_set_expander(module);
  dt_iop_gui_set_expanded(module, FALSE, FALSE);
  dt_iop_reload_defaults(module);
  module->enabled = FALSE;
  dt_dev_reorder_gui_module_list(dev);
  dt_dev_pixelpipe_rebuild(dev);
  dt_dev_modulegroups_update_visibility(dev);
  return module;
}

static void _set_enabled(dt_iop_module_t *module,
                         const gboolean enabled)
{
  if(module->enabled == enabled) return;
  module->enabled = enabled;
  if(!module->off) return;
  DT_ENTER_GUI_UPDATE();
  dt_iop_gui_set_enable_button(module);
  DT_LEAVE_GUI_UPDATE();
}

/* What a pipe keeps of its last run is found by the parameters of the modules,
   and by the shapes of those that are on: a shape that moved in one that was
   just switched on would show the photo of before. With the lock. */
static void _outdate(dt_develop_t *dev,
                     const dt_iop_module_t *module)
{
  dt_dev_pixelpipe_t *pipes[] = { dev->full.pipe, dev->preview_pipe, dev->preview2.pipe };
  for(int i = 0; i < G_N_ELEMENTS(pipes); i++)
    if(pipes[i]) pipes[i]->cache_obsolete_order =
      MIN(pipes[i]->cache_obsolete_order, (uint32_t)MAX(0, module->iop_order));
}

static void _show(dt_develop_t *dev)
{
  dt_dev_pipe_synch_all(dev);
  dt_dev_invalidate_all(dev);
  dt_control_queue_redraw_center();
}

// the forms of one mask, by those given; with the lock. The old ones may still
// be looked at by darktable: it frees them with the photo
static void _replace_forms(dt_develop_t *dev,
                           const dt_mask_id_t root,
                           GList *forms)
{
  GArray *ids = dt_app_zone_ids(dev->forms, dt_masks_get_from_id(dev, root));
  for(guint i = 0; i < ids->len; i++)
  {
    dt_masks_form_t *form = dt_masks_get_from_id(dev, g_array_index(ids, dt_mask_id_t, i));
    if(!form) continue;
    dev->forms = g_list_remove(dev->forms, form);
    dev->allforms = g_list_append(dev->allforms, form);
  }
  g_array_free(ids, TRUE);
  dev->forms = g_list_concat(dev->forms, forms);
}

// a new instance takes its group for mask; with the lock
static void _give_mask(dt_iop_module_t *module,
                       const dt_mask_id_t root)
{
  dt_develop_blend_params_t *b = module->blend_params;
  memcpy(b, module->default_blendop_params, sizeof(*b));
  b->mask_mode = DEVELOP_MASK_ENABLED | DEVELOP_MASK_FLEXI;
  b->mask_id = root;
  // the ranges are written for these colors
  if(dt_iop_module_is(module, _parts[_EXPOSURE].op))
  {
    dt_develop_blend_init_blendif_parameters(b, DEVELOP_BLEND_CS_RGB_SCENE);
    b->blend_cst = DEVELOP_BLEND_CS_RGB_SCENE;
  }
}

static void _commit_masks(dt_develop_t *dev,
                          dt_iop_module_t *module)
{
  dt_dev_add_masks_history_item_ext(dev, module, module->enabled, FALSE);
  _outdate(dev, module);
  _was_written(module);
}

static void _skin_to_params(const dt_iop_module_t *module,
                            const double v[DT_APP_SKIN_SETTINGS],
                            dt_iop_params_t *params)
{
  float size[2] = { 1.0f, 1.0f };
  dt_app_mask_photo_size(size);
  dt_app_skin_to_curves(v, MAX(size[0], size[1]), _real(module, params, "x[0][0]"),
                        _real(module, params, "y[0][0]"));
}

// an instance with a zone of its own
static dt_mask_id_t _add(const _part_t part,
                         const char *name,
                         const dt_app_zone_t *zone)
{
  dt_develop_t *dev = _dev();
  if(!dev) return NO_MASKID;
  GList *forms = dt_app_zone_write(zone, dev->forms, NO_MASKID, _parts[part].group);
  if(!forms) return NO_MASKID;
  const dt_mask_id_t id = ((dt_masks_form_t *)forms->data)->formid;
  dt_app_masks_begin();
  _record(dev);
  dt_iop_module_t *carrier = _make(dev, part, name);
  if(!carrier)
  {
    dt_app_masks_end();
    for(GList *l = forms; l; l = g_list_next(l)) dt_masks_free_form(l->data);
    g_list_free(forms);
    return NO_MASKID;
  }
  _lock(dev);
  _replace_forms(dev, id, forms);
  _give_mask(carrier, id);
  if(part == _SKIN)
    _skin_to_params(carrier, (const double[DT_APP_SKIN_SETTINGS])DT_APP_SKIN_START, carrier->params);
  else
  {
    const double none[DT_APP_LOCALS] = { 0.0 };
    _to_params(carrier, part, none, carrier->params);
  }
  // the smoothing starts at 0
  _set_enabled(carrier, part != _SKIN);
  _commit_masks(dev, carrier);
  _unlock(dev);
  _show(dev);
  dt_app_masks_end();
  return id;
}

dt_mask_id_t dt_app_mask_add(const char *name,
                             const dt_app_zone_t *zone)
{
  return _add(_EXPOSURE, name, zone);
}

static gboolean _change_zone(dt_iop_module_t *carrier,
                             const dt_app_zone_t *zone,
                             const _part_t part)
{
  dt_develop_t *dev = _dev();
  if(!dev || !carrier) return FALSE;
  const dt_mask_id_t id = carrier->blend_params->mask_id;
  GList *forms = dt_app_zone_write(zone, dev->forms, id, _parts[part].group);
  if(!forms) return FALSE;
  dt_app_masks_begin();
  _record(dev);
  _lock(dev);
  _replace_forms(dev, id, forms);
  _commit_masks(dev, carrier);
  _unlock(dev);
  _show(dev);
  dt_app_masks_end();
  return TRUE;
}

gboolean dt_app_mask_set_zone(const dt_mask_id_t id,
                              const dt_app_zone_t *zone)
{
  return _change_zone(dt_app_mask_module(id), zone, _EXPOSURE);
}

static void _values(dt_develop_t *dev,
                    const dt_iop_module_t *carrier,
                    double v[DT_APP_LOCALS])
{
  _lock(dev);
  for(int p = 0; p < _PARTS; p++)
  {
    const dt_iop_module_t *module = _instance(dev, carrier, p);
    if(!module || (!module->enabled && carrier->enabled)) continue;
    _from_params(module, p, v);
  }
  _unlock(dev);
}

gboolean dt_app_mask_set(const dt_mask_id_t id,
                         const dt_app_local_t setting,
                         const double value)
{
  dt_develop_t *dev = _dev();
  dt_iop_module_t *carrier = dt_app_mask_module(id);
  if(!dev || !carrier) return FALSE;
  const _part_t part = _locals[setting].part;
  double v[DT_APP_LOCALS] = { 0.0 };
  _values(dev, carrier, v);
  v[setting] = value;
  const gboolean neutral = _is_neutral(part, v);
  _lock(dev);
  dt_iop_module_t *module = _instance(dev, carrier, part);
  _unlock(dev);
  if(!module && neutral) return FALSE;

  dt_app_masks_begin();
  if(!module)
  {
    _record(dev);
    char name[128];
    g_strlcpy(name, g_str_has_prefix(carrier->multi_name, PREFIX)
              ? carrier->multi_name + strlen(PREFIX) : carrier->multi_name, sizeof(name));
    module = _make(dev, part, name);
    // it can only read the zone after it was drawn
    if(module && module->iop_order < carrier->iop_order)
      dt_ioppr_move_iop_after(dev, module, carrier);
    if(!module)
    {
      dt_app_masks_end();
      return FALSE;
    }
    _lock(dev);
    GList *forms = dt_app_zone_write_link(dev->forms, carrier->op, carrier->multi_priority,
                                          NO_MASKID, _parts[part].group);
    const dt_mask_id_t root = ((dt_masks_form_t *)forms->data)->formid;
    dev->forms = g_list_concat(dev->forms, forms);
    _give_mask(module, root);
    _to_params(module, part, v, module->params);
    _set_enabled(module, carrier->enabled);
    _commit_masks(dev, module);
    _unlock(dev);
    _show(dev);
    dt_app_masks_end();
    return TRUE;
  }

  dt_iop_params_t *params = malloc(module->params_size);
  memcpy(params, module->params, module->params_size);
  _to_params(module, part, v, params);
  const gboolean enabled = carrier->enabled && (!neutral || part == _EXPOSURE);
  const gboolean changed =
    enabled != module->enabled || memcmp(params, module->params, module->params_size);
  if(changed)
  {
    _record(dev);
    memcpy(module->params, params, module->params_size);
    _set_enabled(module, enabled);
    dt_dev_add_history_item(dev, module, FALSE);
    _was_written(module);
  }
  free(params);
  dt_app_masks_end();
  return changed;
}

gboolean dt_app_mask_set_off(const dt_mask_id_t id,
                             const gboolean off)
{
  dt_develop_t *dev = _dev();
  dt_iop_module_t *carrier = dt_app_mask_module(id);
  if(!dev || !carrier || carrier->enabled == !off) return FALSE;
  double v[DT_APP_LOCALS] = { 0.0 };
  _values(dev, carrier, v);
  dt_app_masks_begin();
  _record(dev);
  for(int p = 0; p < _PARTS; p++)
  {
    _lock(dev);
    dt_iop_module_t *module = _instance(dev, carrier, p);
    _unlock(dev);
    const gboolean enabled = !off && (p == _EXPOSURE || !_is_neutral(p, v));
    if(!module || module->enabled == enabled) continue;
    // what is off at zero must not come back with the others
    if(off && p != _EXPOSURE && _is_neutral(p, v)) continue;
    _set_enabled(module, enabled);
    dt_dev_add_history_item(dev, module, FALSE);
    _was_written(module);
  }
  _lock(dev);
  _outdate(dev, carrier);
  _unlock(dev);
  _show(dev);
  dt_app_masks_end();
  return TRUE;
}

gboolean dt_app_mask_rename(const dt_mask_id_t id,
                            const char *name)
{
  dt_develop_t *dev = _dev();
  dt_iop_module_t *carrier = dt_app_mask_module(id);
  gchar *text = g_strstrip(g_strdup(name));
  if(!dev || !carrier || !text[0])
  {
    g_free(text);
    return FALSE;
  }
  dt_app_masks_begin();
  for(int p = 0; p < _PARTS; p++)
  {
    _lock(dev);
    dt_iop_module_t *module = _instance(dev, carrier, p);
    _unlock(dev);
    if(!module) continue;
    char before[sizeof(module->multi_name)];
    g_strlcpy(before, module->multi_name, sizeof(before));
    _set_name(module, text, p);
    if(!strcmp(before, module->multi_name)) continue;
    g_strlcpy(before, module->multi_name, sizeof(before));
    // the record is of what was there
    dt_app_masks_begin();
    _record(dev);
    dt_dev_add_new_history_item(dev, module, FALSE);
    dt_iop_gui_update_header(module);
    dt_app_masks_end();
  }
  dt_app_masks_end();
  g_free(text);
  return TRUE;
}

// as _gui_delete_callback() of develop/imageop.c does, but for the focus. Never
// the first instance of a module: a mask has only others
static void _remove_instance(dt_develop_t *dev,
                             dt_iop_module_t *module)
{
  _m.written = g_slist_remove(_m.written, module);
  if(dev->gui_module == module) dt_iop_request_focus(NULL);
  DT_ENTER_GUI_UPDATE();
  // their threads may use what goes away with the controls
  dt_dev_pixelpipe_stop_and_lock_all(dev);
  if(!dt_iop_is_hidden(module)) dt_iop_gui_cleanup_module(module);
  dt_dev_module_remove(dev, module);
  dt_iop_connect_accels_multi(module->so);
  dt_action_cleanup_instance_iop(module);
  // a pipe may still have it: freed with the photo
  dev->alliop = g_list_append(dev->alliop, module);
  dt_dev_pixelpipe_rebuild(dev);
  dt_dev_pixelpipe_unlock_all(dev);
  DT_LEAVE_GUI_UPDATE();
}

gboolean dt_app_mask_remove(const dt_mask_id_t id)
{
  dt_develop_t *dev = _dev();
  dt_iop_module_t *carrier = dt_app_mask_module(id);
  if(!dev || !carrier || carrier->multi_priority == 0) return FALSE;
  dt_app_masks_begin();
  _record(dev);
  // the zone goes last: the others read it
  for(int p = _PARTS - 1; p >= 0; p--)
  {
    _lock(dev);
    dt_iop_module_t *module = _instance(dev, carrier, p);
    const dt_mask_id_t root = module ? module->blend_params->mask_id : NO_MASKID;
    _unlock(dev);
    if(!module || module->multi_priority == 0) continue;
    _remove_instance(dev, module);
    _lock(dev);
    _replace_forms(dev, root, NULL);
    _unlock(dev);
  }
  _show(dev);
  dt_app_masks_end();
  return TRUE;
}

/* ---- the skin ---- */

static dt_iop_module_t *_skin(const dt_develop_t *dev)
{
  for(const GList *l = dev->iop; l; l = g_list_next(l))
    if(_is_part(dev, l->data, _SKIN)) return l->data;
  return NULL;
}

dt_iop_module_t *dt_app_skin_module(void)
{
  dt_develop_t *dev = _dev();
  if(!dev) return NULL;
  _lock(dev);
  dt_iop_module_t *module = _skin(dev);
  _unlock(dev);
  return module;
}

dt_app_skin_t *dt_app_skin_get(void)
{
  dt_develop_t *dev = _dev();
  float size[2] = { 1.0f, 1.0f };
  if(!dev) return NULL;
  dt_app_mask_photo_size(size);
  dt_app_skin_t *skin = NULL;
  _lock(dev);
  const dt_iop_module_t *module = _skin(dev);
  if(module)
  {
    skin = g_new0(dt_app_skin_t, 1);
    skin->zone = dt_app_zone_read(dev->forms, _root(dev, module));
    skin->elsewhere = !dt_app_skin_from_curves(_real(module, module->params, "x[0][0]"),
                                               _real(module, module->params, "y[0][0]"),
                                               MAX(size[0], size[1]), skin->v);
    // off is a smoothing of 0, here or in darktable
    if(!module->enabled) skin->v[DT_APP_SKIN_SMOOTH] = 0.0;
  }
  _unlock(dev);
  return skin;
}

void dt_app_skin_free(dt_app_skin_t *skin)
{
  if(!skin) return;
  dt_app_zone_free(skin->zone);
  g_free(skin);
}

gboolean dt_app_skin_set_zone(const dt_app_zone_t *zone)
{
  dt_iop_module_t *module = dt_app_skin_module();
  return module ? _change_zone(module, zone, _SKIN)
                : dt_is_valid_maskid(_add(_SKIN, "Peau", zone));
}

gboolean dt_app_skin_set(const dt_app_skin_setting_t setting,
                         const double value)
{
  dt_develop_t *dev = _dev();
  dt_iop_module_t *module = dt_app_skin_module();
  dt_app_skin_t *skin = module ? dt_app_skin_get() : NULL;
  if(!skin) return FALSE;
  skin->v[setting] = value;
  dt_iop_params_t *params = malloc(module->params_size);
  memcpy(params, module->params, module->params_size);
  _skin_to_params(module, skin->v, params);
  const gboolean enabled = skin->v[DT_APP_SKIN_SMOOTH] >= 1.0;
  const gboolean changed =
    enabled != module->enabled || memcmp(params, module->params, module->params_size);
  if(changed)
  {
    dt_app_masks_begin();
    _record(dev);
    memcpy(module->params, params, module->params_size);
    _set_enabled(module, enabled);
    dt_dev_add_history_item(dev, module, FALSE);
    _was_written(module);
    dt_app_masks_end();
  }
  free(params);
  dt_app_skin_free(skin);
  return changed;
}

gboolean dt_app_skin_remove(void)
{
  dt_develop_t *dev = _dev();
  dt_iop_module_t *module = dt_app_skin_module();
  if(!module || module->multi_priority == 0) return FALSE;
  dt_app_masks_begin();
  _record(dev);
  const dt_mask_id_t root = module->blend_params->mask_id;
  _remove_instance(dev, module);
  _lock(dev);
  _replace_forms(dev, root, NULL);
  _unlock(dev);
  _show(dev);
  dt_app_masks_end();
  return TRUE;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
