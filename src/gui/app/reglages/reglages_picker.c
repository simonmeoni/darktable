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

#include "gui/app/reglages/reglages_panel.h"

#include "common/image.h"
#include "common/mipmap_cache.h"
#include "develop/develop.h"
#include "develop/imageop_math.h"
#include "gui/app/app_internal.h"
#include "gui/app/app_shell.h"

#include <math.h>

// side of the square looked at, as a part of the smallest side of the photo
#define SAMPLE 0.008

static gboolean _picking = FALSE;

// the mean of what the sensor has read around that place, before any balance:
// the same click gives the same result whatever the sliders say
static gboolean _sample(const float u,
                        const float v,
                        double rgb[3])
{
  const dt_image_t *img = &darktable.develop->image_storage;
  dt_mipmap_buffer_t buf;
  dt_mipmap_cache_get(&buf, img->id, DT_MIPMAP_FULL, DT_MIPMAP_BLOCKING, 'r');
  if(!buf.buf || !buf.width || !buf.height)
  {
    dt_mipmap_cache_release(&buf);
    return FALSE;
  }

  const int half = MAX(3, (int)(0.5 * SAMPLE * MIN(buf.width, buf.height)));
  const int cx = CLAMP((int)(u * buf.width), half, buf.width - 1 - half);
  const int cy = CLAMP((int)(v * buf.height), half, buf.height - 1 - half);
  const dt_iop_buffer_dsc_t *dsc = &img->buf_dsc;
  double sum[3] = { 0.0 };
  int count[3] = { 0 }, burnt = 0;
  for(int y = cy - half; y <= cy + half; y++)
    for(int x = cx - half; x <= cx + half; x++)
    {
      const size_t at = (size_t)y * buf.width + x;
      if(dsc->channels == 1)
      {
        const int c = dsc->filters == 9u ? FCxtrans(y, x, NULL, dsc->xtrans) : FC(y, x, dsc->filters);
        const int green = c == 3 ? 1 : c;
        const double value = dsc->datatype == TYPE_UINT16 ? ((const uint16_t *)buf.buf)[at]
                                                          : ((const float *)buf.buf)[at];
        const double black = img->raw_black_level_separate[((y & 1) << 1) + (x & 1)];
        const double white = img->raw_white_point;
        const double level = white > black ? (value - black) / (white - black) : value;
        if(level > 0.98) burnt++;
        sum[green] += level;
        count[green]++;
      }
      else
        for(int c = 0; c < 3; c++)
        {
          const double value = dsc->datatype == TYPE_UINT16
            ? ((const uint16_t *)buf.buf)[4 * at + c] / 65535.0 : ((const float *)buf.buf)[4 * at + c];
          if(value > 0.995) burnt++;
          sum[c] += value;
          count[c]++;
        }
    }
  dt_mipmap_cache_release(&buf);
  for(int c = 0; c < 3; c++)
  {
    if(!count[c]) return FALSE;
    rgb[c] = sum[c] / count[c];
  }
  return burnt * 50 < count[0] + count[1] + count[2];
}

static void _balance(dt_app_photo_settings_t *s,
                     const double m[3])
{
  double value[2];
  dt_app_wb_sliders(&s->camera, m, &value[0], &value[1]);
  for(int i = 0; i < 2; i++)
  {
    const dt_app_setting_info_t *info = dt_app_setting_info(DT_APP_SET_TEMPERATURE + i);
    s->s.v[DT_APP_SET_TEMPERATURE + i] =
      CLAMP(round(value[i] / info->step) * info->step, info->min, info->max);
  }
  dt_app_reglages_write(DT_APP_PART_BIT(DT_APP_PART_WHITE_BALANCE));
  dt_app_reglages_end();
  dt_app_reglages_pick(FALSE);
}

#define NOT_HERE "Trop sombre ou trop clair ici : clique ailleurs"

// the positive at that place, before any balance
static void _seen(const dt_imgid_t imgid,
                  const dt_app_negative_seen_t *seen,
                  gpointer data)
{
  dt_app_photo_settings_t *s = dt_app_reglages_state();
  if(!s || s->imgid != imgid || !dt_app_in_darkroom())
  {
    dt_app_toast("Balance des blancs pas réglée : tu as changé de photo");
    return;
  }
  if(!s->camera.positive) return;
  double m[3];
  if(seen->sampled && seen->XYZ[1] < 0.95 && dt_app_warmth_from_gray(seen->XYZ, m))
    _balance(s, m);
  else
    dt_app_toast(NOT_HERE);
}

static gboolean _pressed(const dt_app_pointer_t *p)
{
  if(p->button != GDK_BUTTON_PRIMARY || !p->on_photo) return FALSE;
  dt_app_photo_settings_t *s = dt_app_reglages_state();
  if(!s) return FALSE;
  if(s->camera.positive)
  {
    // what the scanner read there is the negative
    dt_app_reglages_end();
    const dt_app_negative_look_t look = { .sample = TRUE, .at = { p->u, p->v } };
    dt_app_negative_look_start(&look, _seen, NULL);
    return TRUE;
  }
  double rgb[3], m[3];
  if(!_sample(p->u, p->v, rgb) || !dt_app_wb_from_gray(rgb, m))
  {
    dt_app_toast(NOT_HERE);
    return TRUE;
  }
  _balance(s, m);
  return TRUE;
}

static void _released(const dt_app_pointer_t *p)
{
}

static gboolean _key(const guint keyval,
                     const dt_app_key_state_t state,
                     const dt_app_pointer_t *p)
{
  if(keyval != GDK_KEY_Escape) return FALSE;
  if(state == DT_APP_KEY_PRESSED) dt_app_reglages_pick(FALSE);
  return TRUE;
}

static const char *_cursor(const dt_app_pointer_t *p)
{
  return "crosshair";
}

static const dt_app_canvas_t _canvas =
{
  .pressed = _pressed,
  .released = _released,
  .key = _key,
  .cursor = _cursor,
};

void dt_app_reglages_pick(const gboolean on)
{
  if(on == _picking) return;
  if(on && !dt_app_reglages_state()) return;
  _picking = on;
  if(on)
  {
    dt_app_canvas_push(&_canvas);
    dt_app_toast("Clique une zone grise ou blanche de la photo");
  }
  else
    dt_app_canvas_pop(&_canvas);
  dt_app_reglages_picking(on);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
