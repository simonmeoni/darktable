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

#include "common/datetime.h"
#include "common/image_cache.h"
#include "common/utility.h"
#include "gui/app/app_format.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"

typedef enum _line_t
{
  _FILE = 0,
  _SIZE,
  _CAMERA,
  _LENS,
  _ISO,
  _EXPOSURE,
  _DATE,
  _LINES
} _line_t;

static const char *const _names[_LINES] =
  { "Fichier", "Taille", "Appareil", "Objectif", "ISO", "Exposition", "Date" };

static GtkWidget *_values[_LINES];

static GtkWidget *_build(void)
{
  GtkWidget *pad = dt_app_pad_new();
  GtkWidget *grid = gtk_grid_new();
  gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
  gtk_grid_set_row_spacing(GTK_GRID(grid), 7);
  for(int i = 0; i < _LINES; i++)
  {
    GtkWidget *name = dt_app_text_new(_names[i], DT_APP_TEXT_MUTED);
    gtk_widget_set_valign(name, GTK_ALIGN_START);
    gtk_widget_set_hexpand(name, FALSE);
    _values[i] = dt_app_text_new("", DT_APP_TEXT_NORMAL);
    // a long file name has no space to break at
    gtk_label_set_line_wrap_mode(GTK_LABEL(_values[i]), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_selectable(GTK_LABEL(_values[i]), TRUE);
    gtk_widget_set_can_focus(_values[i], FALSE);
    gtk_widget_set_hexpand(_values[i], TRUE);
    gtk_grid_attach(GTK_GRID(grid), name, 0, i, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), _values[i], 1, i, 1, 1);
  }
  dt_gui_box_add(pad, grid);
  return pad;
}

static void _set(const _line_t line,
                 gchar *text)
{
  gtk_label_set_text(GTK_LABEL(_values[line]), text && text[0] ? text : "Inconnu");
  g_free(text);
}

static void _photo_changed(const dt_imgid_t imgid)
{
  const dt_image_t *cached = dt_image_cache_get(imgid, 'r');
  if(!cached) return;
  const dt_image_t image = *cached;
  dt_image_cache_read_release(cached);

  // the size once developed is only known after a first computation
  const int width = image.final_width > 0 ? image.final_width : image.width;
  const int height = image.final_height > 0 ? image.final_height : image.height;

  _set(_FILE, g_strdup(image.filename));
  _set(_SIZE, width > 0 ? g_strdup_printf("%d × %d px", width, height) : NULL);
  // darktable writes "(null)" for a file without a camera
  gchar *camera = g_strstrip(g_strdup(image.camera_makermodel));
  if(strstr(camera, "(null)")) camera[0] = '\0';
  _set(_CAMERA, camera);
  _set(_LENS, g_strdup(image.exif_lens));
  _set(_ISO, image.exif_iso > 0.0f ? g_strdup_printf("%.0f", image.exif_iso) : NULL);

  gchar *exposure = NULL;
  if(image.exif_exposure > 0.0f && image.exif_aperture > 0.0f)
  {
    gchar *speed = dt_util_format_exposure(image.exif_exposure);
    char f[DT_APP_FORMAT_MAX];
    dt_app_format_aperture(f, sizeof(f), image.exif_aperture);
    exposure = g_strdup_printf("%s, %s, %.0f mm", speed, f, image.exif_focal_length);
    g_free(speed);
  }
  _set(_EXPOSURE, exposure);

  GTimeZone *utc = g_time_zone_new_utc();
  GDateTime *taken = dt_datetime_img_to_gdatetime(&image, utc);
  _set(_DATE, taken ? g_date_time_format(taken, "%d/%m/%Y %H:%M") : NULL);
  if(taken) g_date_time_unref(taken);
  g_time_zone_unref(utc);
}

static void _describe(GString *json)
{
  g_string_append(json, "\"camera\":");
  dt_app_probe_string(json, _values[_CAMERA]
                            ? gtk_label_get_text(GTK_LABEL(_values[_CAMERA])) : "");
}

void dt_app_infos_register(void)
{
  static const dt_app_tool_t tool =
  {
    .id = "infos",
    .title = "Infos",
    .tooltip = "Infos",
    .icon = DT_APP_ICON_INFO,
    .place = DT_APP_RIGHT_END,
    .build = _build,
    .photo_changed = _photo_changed,
    .describe = _describe,
  };
  dt_app_register_tool(&tool);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
