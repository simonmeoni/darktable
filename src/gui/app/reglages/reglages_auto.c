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

#include "control/signal.h"
#include "develop/develop.h"
#include "develop/frame.h"
#include "develop/pixelpipe_hb.h"

#include <math.h>
#include <string.h>

#define AUTO_PARTS (DT_APP_PART_BIT(DT_APP_PART_EXPOSURE) | DT_APP_PART_BIT(DT_APP_PART_TONES) \
                    | DT_APP_PART_BIT(DT_APP_PART_CONTRAST) | DT_APP_PART_BIT(DT_APP_PART_COLOR))
#define PATIENCE_MS 10000

static struct
{
  gboolean waits;
  dt_imgid_t imgid;
  double vibrance; // before
  guint give_up_id;
} _a;

gboolean dt_app_reglages_auto_waits(void)
{
  return _a.waits;
}

// what the small photo of darktable looks like, in the colors of the screen
static gboolean _look(guint histogram[256],
                      double *saturation)
{
  dt_dev_pixelpipe_t *pipe = darktable.develop->preview_pipe;
  dt_frame_t *frame = pipe->output_imgid == _a.imgid ? dt_dev_pixelpipe_frame(pipe) : NULL;
  cairo_surface_t *surface = dt_frame_device_surface(frame, DT_COLORSPACE_DISPLAY);
  size_t count = 0;
  double sum = 0.0;
  memset(histogram, 0, 256 * sizeof(guint));
  if(surface)
  {
    cairo_surface_flush(surface);
    const uint8_t *data = cairo_image_surface_get_data(surface);
    const int width = cairo_image_surface_get_width(surface);
    const int height = cairo_image_surface_get_height(surface);
    const int stride = cairo_image_surface_get_stride(surface);
    count = (size_t)width * height;
    for(int y = 0; y < height; y++)
    {
      const uint8_t *pixel = data + (size_t)y * stride;
      for(int x = 0; x < width; x++, pixel += 4)
      {
        const int light =
          lroundf(0.0722f * pixel[0] + 0.7152f * pixel[1] + 0.2126f * pixel[2]);
        histogram[MIN(light, 255)]++;
        const int most = MAX(pixel[0], MAX(pixel[1], pixel[2]));
        const int least = MIN(pixel[0], MIN(pixel[1], pixel[2]));
        if(most > 0) sum += (double)(most - least) / most;
      }
    }
  }
  dt_frame_unref(frame);
  *saturation = count ? sum / count : 0.0;
  return count > 0;
}

static void _finish(void)
{
  _a.waits = FALSE;
  if(_a.give_up_id) g_source_remove(_a.give_up_id);
  _a.give_up_id = 0;
  dt_app_photo_settings_t *p = dt_app_reglages_state();
  guint histogram[256];
  double saturation;
  if(p && p->imgid == _a.imgid && _look(histogram, &saturation))
  {
    dt_app_auto(histogram, saturation, &p->s);
    // black and white says nothing of the colors kept behind it
    if(p->s.v[DT_APP_SET_BW] > 0.5) p->s.v[DT_APP_SET_VIBRANCE] = _a.vibrance;
    dt_app_reglages_write(AUTO_PARTS);
  }
  dt_app_reglages_end();
}

static void _computed(gpointer instance,
                      gpointer data)
{
  if(!_a.waits) return;
  const dt_dev_pixelpipe_t *pipe = darktable.develop->preview_pipe;
  // changed again since: another one is coming
  if(pipe->changed == DT_DEV_PIPE_UNCHANGED && pipe->status == DT_DEV_PIXELPIPE_VALID) _finish();
}

static gboolean _give_up(gpointer data)
{
  _a.give_up_id = 0;
  _finish();
  return G_SOURCE_REMOVE;
}

void dt_app_reglages_auto(gpointer data)
{
  dt_app_photo_settings_t *p = dt_app_reglages_state();
  if(!p || _a.waits) return;
  static gboolean connected = FALSE;
  if(!connected)
    DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_PREVIEW_PIPE_FINISHED, _computed, NULL);
  connected = TRUE;

  dt_app_reglages_end();
  _a.imgid = p->imgid;
  _a.vibrance = p->s.v[DT_APP_SET_VIBRANCE];
  p->off[DT_APP_GROUP_LIGHT] = FALSE;
  // the same result whatever these sliders were, and twice in a row
  for(int i = DT_APP_SET_EXPOSURE; i <= DT_APP_SET_BLACKS; i++) p->s.v[i] = 0.0;
  p->s.v[DT_APP_SET_VIBRANCE] = 0.0;
  _a.waits = TRUE;
  dt_app_reglages_write(AUTO_PARTS);
  const dt_dev_pixelpipe_t *pipe = darktable.develop->preview_pipe;
  if(pipe->changed == DT_DEV_PIPE_UNCHANGED && pipe->status == DT_DEV_PIXELPIPE_VALID)
    _finish();
  else
    _a.give_up_id = g_timeout_add(PATIENCE_MS, _give_up, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
