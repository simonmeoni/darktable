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

#include "gui/app/reglages/reglages_calc.h"

#include "common/colorspaces_inline_conversions.h"
#include "common/curve_tools.h"

#include <float.h>
#include <lcms2.h>
#include <math.h>
#include <string.h>

// for the color of the light at a temperature, as iop/temperature.c does
#include "external/cie_colorimetric_tables.c"

/* ---- the contract ---- */

#define MIX_HUE(n)   { "h" #n, "Teinte", DT_APP_GROUP_MIXER, -100, 100, 1, 0, NULL }
#define MIX_SAT(n)   { "s" #n, "Saturation", DT_APP_GROUP_MIXER, -100, 100, 1, 0, NULL }
#define MIX_LIGHT(n) { "l" #n, "Luminosité", DT_APP_GROUP_MIXER, -100, 100, 1, 0, NULL }
#define EIGHT(m) m(0), m(1), m(2), m(3), m(4), m(5), m(6), m(7)

static const dt_app_setting_info_t _info[DT_APP_SETTINGS] =
{
  { "prof", "Profil", DT_APP_GROUP_PROFILE, 0, DT_APP_PROFILES - 1, 1, 0, NULL },
  { "nb", "N&B", DT_APP_GROUP_PROFILE, 0, 1, 1, 0, NULL },
  { "exp", "Exposition", DT_APP_GROUP_LIGHT, -4, 4, 0.05, 2, NULL },
  { "con", "Contraste", DT_APP_GROUP_LIGHT, -100, 100, 1, 0, NULL },
  { "hl", "Hautes lumières", DT_APP_GROUP_LIGHT, -100, 100, 1, 0, NULL },
  { "sh", "Ombres", DT_APP_GROUP_LIGHT, -100, 100, 1, 0, NULL },
  { "wh", "Blancs", DT_APP_GROUP_LIGHT, -100, 100, 1, 0, NULL },
  { "bl", "Noirs", DT_APP_GROUP_LIGHT, -100, 100, 1, 0, NULL },
  { "tmp", "Température", DT_APP_GROUP_COLOR, 2500, 10000, 50, 0, "K" },
  { "tin", "Teinte", DT_APP_GROUP_COLOR, -100, 100, 1, 0, NULL },
  { "vib", "Vibrance", DT_APP_GROUP_COLOR, -100, 100, 1, 0, NULL },
  { "sat", "Saturation", DT_APP_GROUP_COLOR, -100, 100, 1, 0, NULL },
  EIGHT(MIX_HUE),
  EIGHT(MIX_SAT),
  EIGHT(MIX_LIGHT),
  { "gh0", "Teinte", DT_APP_GROUP_GRADING, 0, 360, 1, 0, NULL },
  { "gh1", "Teinte", DT_APP_GROUP_GRADING, 0, 360, 1, 0, NULL },
  { "gh2", "Teinte", DT_APP_GROUP_GRADING, 0, 360, 1, 0, NULL },
  { "gs0", "Force", DT_APP_GROUP_GRADING, 0, 100, 1, 0, NULL },
  { "gs1", "Force", DT_APP_GROUP_GRADING, 0, 100, 1, 0, NULL },
  { "gs2", "Force", DT_APP_GROUP_GRADING, 0, 100, 1, 0, NULL },
  { "tex", "Texture", DT_APP_GROUP_EFFECTS, -100, 100, 1, 0, NULL },
  { "cla", "Clarté", DT_APP_GROUP_EFFECTS, -100, 100, 1, 0, NULL },
  { "haz", "Correction du voile", DT_APP_GROUP_EFFECTS, -100, 100, 1, 0, NULL },
  { "vig", "Vignetage", DT_APP_GROUP_EFFECTS, -100, 100, 1, 0, NULL },
  { "gra", "Grain", DT_APP_GROUP_EFFECTS, 0, 100, 1, 0, NULL },
  { "net", "Netteté", DT_APP_GROUP_DETAIL, 0, 150, 1, 0, NULL },
  { "bru", "Réduction du bruit", DT_APP_GROUP_DETAIL, 0, 100, 1, 0, NULL },
  { "len", "Corriger l’objectif", DT_APP_GROUP_OPTICS, 0, 1, 1, 0, NULL },
  { "fra", "Retirer les franges colorées", DT_APP_GROUP_OPTICS, 0, 1, 1, 0, NULL },
};

static const dt_app_part_info_t _parts[DT_APP_PARTS] =
{
  [DT_APP_PART_PROFILE] = { DT_APP_GROUP_PROFILE, "colorbalancergb", "Profil" },
  [DT_APP_PART_EXPOSURE] = { DT_APP_GROUP_LIGHT, "exposure", "Lumière" },
  [DT_APP_PART_TONES] = { DT_APP_GROUP_LIGHT, "toneequal", "Lumière" },
  [DT_APP_PART_CONTRAST] = { DT_APP_GROUP_LIGHT, "colorbalancergb", "Lumière" },
  [DT_APP_PART_CURVE] = { DT_APP_GROUP_CURVE, "rgbcurve", "Courbe" },
  [DT_APP_PART_CURVES_RGB] = { DT_APP_GROUP_CURVE, "rgbcurve", "Courbes RVB" },
  [DT_APP_PART_WHITE_BALANCE] = { DT_APP_GROUP_COLOR, "temperature", NULL },
  [DT_APP_PART_WARMTH] = { DT_APP_GROUP_COLOR, "channelmixerrgb", "Couleur" },
  [DT_APP_PART_COLOR] = { DT_APP_GROUP_COLOR, "colorbalancergb", "Couleur" },
  [DT_APP_PART_MIXER] = { DT_APP_GROUP_MIXER, "colorequal", "Mélangeur" },
  [DT_APP_PART_GRADING] = { DT_APP_GROUP_GRADING, "colorbalancergb", "Étalonnage" },
  [DT_APP_PART_TEXTURE] = { DT_APP_GROUP_EFFECTS, "diffuse", "Effets" },
  [DT_APP_PART_CLARITY] = { DT_APP_GROUP_EFFECTS, "bilat", "Effets" },
  [DT_APP_PART_HAZE] = { DT_APP_GROUP_EFFECTS, "hazeremoval", "Effets" },
  [DT_APP_PART_VIGNETTE] = { DT_APP_GROUP_EFFECTS, "vignette", "Effets" },
  [DT_APP_PART_GRAIN] = { DT_APP_GROUP_EFFECTS, "grain", "Effets" },
  [DT_APP_PART_SHARPNESS] = { DT_APP_GROUP_DETAIL, "sharpen", "Détail" },
  [DT_APP_PART_NOISE] = { DT_APP_GROUP_DETAIL, "denoiseprofile", "Détail" },
  [DT_APP_PART_LENS] = { DT_APP_GROUP_OPTICS, "lens", NULL },
};

const dt_app_setting_info_t *dt_app_setting_info(const dt_app_setting_t setting)
{
  return &_info[setting];
}

dt_app_setting_t dt_app_setting_from_key(const char *key)
{
  for(int i = 0; i < DT_APP_SETTINGS; i++)
    if(!g_strcmp0(_info[i].key, key)) return i;
  return DT_APP_SETTINGS;
}

const dt_app_part_info_t *dt_app_part_info(const dt_app_part_t part)
{
  return &_parts[part];
}

dt_app_part_t dt_app_setting_part(const dt_app_setting_t setting)
{
  switch(setting)
  {
    case DT_APP_SET_PROFILE:
    case DT_APP_SET_BW:          return DT_APP_PART_PROFILE;
    case DT_APP_SET_EXPOSURE:    return DT_APP_PART_EXPOSURE;
    case DT_APP_SET_CONTRAST:    return DT_APP_PART_CONTRAST;
    case DT_APP_SET_HIGHLIGHTS:
    case DT_APP_SET_SHADOWS:
    case DT_APP_SET_WHITES:
    case DT_APP_SET_BLACKS:      return DT_APP_PART_TONES;
    case DT_APP_SET_TEMPERATURE:
    case DT_APP_SET_TINT:        return DT_APP_PART_WHITE_BALANCE;
    case DT_APP_SET_VIBRANCE:
    case DT_APP_SET_SATURATION:  return DT_APP_PART_COLOR;
    case DT_APP_SET_TEXTURE:     return DT_APP_PART_TEXTURE;
    case DT_APP_SET_CLARITY:     return DT_APP_PART_CLARITY;
    case DT_APP_SET_HAZE:        return DT_APP_PART_HAZE;
    case DT_APP_SET_VIGNETTE:    return DT_APP_PART_VIGNETTE;
    case DT_APP_SET_GRAIN:       return DT_APP_PART_GRAIN;
    case DT_APP_SET_SHARPNESS:   return DT_APP_PART_SHARPNESS;
    case DT_APP_SET_NOISE:       return DT_APP_PART_NOISE;
    case DT_APP_SET_LENS:
    case DT_APP_SET_FRINGES:     return DT_APP_PART_LENS;
    default:
      return setting < DT_APP_SET_GRADE_HUE ? DT_APP_PART_MIXER : DT_APP_PART_GRADING;
  }
}

dt_app_part_t dt_app_curve_part(const dt_app_channel_t channel)
{
  return channel == DT_APP_CURVE_ALL ? DT_APP_PART_CURVE : DT_APP_PART_CURVES_RGB;
}

/* ---- curves ---- */

// between two points, so that the curve can still be drawn
#define CURVE_GAP 0.02f

void dt_app_curve_reset(dt_app_curve_t *c)
{
  memset(c, 0, sizeof(*c));
  c->count = 2;
  c->x[1] = c->y[1] = 1.0f;
}

gboolean dt_app_curve_is_straight(const dt_app_curve_t *c)
{
  for(int i = 0; i < c->count; i++)
    if(fabsf(c->x[i] - c->y[i]) > 1e-6f) return FALSE;
  return TRUE;
}

int dt_app_curve_add(dt_app_curve_t *c,
                     const float x,
                     const float y)
{
  if(c->count >= DT_APP_CURVE_POINTS || c->count < 2) return -1;
  int at = 1;
  while(at < c->count - 1 && c->x[at] < x) at++;
  if(x - c->x[at - 1] < CURVE_GAP || c->x[at] - x < CURVE_GAP) return -1;
  for(int i = c->count; i > at; i--)
  {
    c->x[i] = c->x[i - 1];
    c->y[i] = c->y[i - 1];
  }
  c->x[at] = x;
  c->y[at] = CLAMP(y, 0.0f, 1.0f);
  c->count++;
  return at;
}

void dt_app_curve_move(dt_app_curve_t *c,
                       const int point,
                       const float x,
                       const float y)
{
  if(point < 0 || point >= c->count) return;
  c->y[point] = CLAMP(y, 0.0f, 1.0f);
  if(point > 0 && point < c->count - 1)
    c->x[point] = CLAMP(x, c->x[point - 1] + CURVE_GAP, c->x[point + 1] - CURVE_GAP);
}

gboolean dt_app_curve_remove(dt_app_curve_t *c,
                             const int point)
{
  if(point <= 0 || point >= c->count - 1) return FALSE;
  for(int i = point; i < c->count - 1; i++)
  {
    c->x[i] = c->x[i + 1];
    c->y[i] = c->y[i + 1];
  }
  c->count--;
  c->x[c->count] = c->y[c->count] = 0.0f;
  return TRUE;
}

float dt_app_curve_value(const dt_app_curve_t *c,
                         const float x)
{
  dt_app_curve_t copy = *c;
  float *tangents = interpolate_set(copy.count, copy.x, copy.y, MONOTONE_HERMITE);
  const float y = interpolate_val(copy.count, copy.x, x, copy.y, tangents, MONOTONE_HERMITE);
  free(tangents);
  return CLAMP(y, 0.0f, 1.0f);
}

/* ---- white balance ---- */

// the light of a black body and the one of the day are two curves that do not
// meet: darktable jumps from one to the other at 4000 K, a slider cannot
#define DAYLIGHT_FROM 4000.0
#define DAYLIGHT_FULL 5000.0

// what a full slider does to the green, in stops: less for a photo that is not
// raw, or its multipliers would go over the 8 of the module
#define TINT_STOPS 0.75
#define TINT_STOPS_NOT_RAW 0.5

static void _light(const double kelvin,
                   double XYZ[3])
{
  const double day = CLAMP((kelvin - DAYLIGHT_FROM) / (DAYLIGHT_FULL - DAYLIGHT_FROM), 0.0, 1.0);
  double m1 = 0.0, m2 = 0.0;
  if(day > 0.0)
  {
    cmsCIExyY white = { 0.3127, 0.3290, 1.0 };
    cmsWhitePointFromTemp(&white, CLAMP(kelvin, DAYLIGHT_FROM, 25000.0));
    const double m = 0.0241 + 0.2562 * white.x - 0.7341 * white.y;
    m1 = (-1.3515 - 1.7703 * white.x + 5.9114 * white.y) / m;
    m2 = (0.0300 - 31.4424 * white.x + 30.0717 * white.y) / m;
  }

  double body[3] = { 0.0 }, sky[3] = { 0.0 };
  const cmsCIEXYZ *eye = NULL;
  for(size_t i = 0; i < cie_1931_std_colorimetric_observer_count; i++)
  {
    const unsigned long int nm = cie_1931_std_colorimetric_observer[i].wavelength;
    eye = &cie_1931_std_colorimetric_observer[i].xyz;
    if(day < 1.0)
    {
      // Planck's law, without the constant factor
      const double um = nm * 1e-3;
      const double p = 1.0 / (pow(um, 5.0) * (exp(14387.7696 / (um * kelvin)) - 1.0));
      body[0] += p * eye->X;
      body[1] += p * eye->Y;
      body[2] += p * eye->Z;
    }
    if(day > 0.0)
    {
      const size_t j = (nm - cie_daylight_components[0].wavelength)
                       / (cie_daylight_components[1].wavelength
                          - cie_daylight_components[0].wavelength);
      const double p = cie_daylight_components[j].S[0] + m1 * cie_daylight_components[j].S[1]
                       + m2 * cie_daylight_components[j].S[2];
      sky[0] += p * eye->X;
      sky[1] += p * eye->Y;
      sky[2] += p * eye->Z;
    }
  }
  for(int c = 0; c < 3; c++)
    XYZ[c] = (day < 1.0 ? (1.0 - day) * body[c] / body[1] : 0.0)
             + (day > 0.0 ? day * sky[c] / sky[1] : 0.0);
}

static void _multipliers(const dt_app_camera_t *camera,
                         const double kelvin,
                         const double tint,
                         double multipliers[3])
{
  double XYZ[3], cam[3];
  _light(kelvin, XYZ);
  XYZ[1] /= tint;
  for(int c = 0; c < 3; c++)
  {
    cam[c] = 0.0;
    for(int k = 0; k < 3; k++) cam[c] += camera->xyz_to_cam[c][k] * XYZ[k];
    // a color this camera cannot see
    cam[c] = fmax(cam[c], 1e-6);
  }
  for(int c = 0; c < 3; c++) multipliers[c] = CLAMP(cam[1] / cam[c], 0.0, 8.0);
}

static void _kelvin(const dt_app_camera_t *camera,
                    const double multipliers[3],
                    double *kelvin,
                    double *tint)
{
  double XYZ[3] = { 0.0 }, light[3];
  for(int c = 0; c < 3; c++)
    for(int k = 0; k < 3; k++)
      XYZ[c] += camera->cam_to_xyz[c][k] / fmax(multipliers[k], 1e-6);
  const double ratio = XYZ[2] / XYZ[0];
  double low = 1500.0, high = 25000.0;
  while(high - low > 0.01)
  {
    const double middle = 0.5 * (low + high);
    _light(middle, light);
    if(light[2] / light[0] > ratio)
      high = middle;
    else
      low = middle;
  }
  *kelvin = 0.5 * (low + high);
  _light(*kelvin, light);
  *tint = CLAMP((light[1] / light[0]) / (XYZ[1] / XYZ[0]), 0.05, 20.0);
}

static gboolean _invert(const double m[4][3],
                        double inverse[3][3])
{
  const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
                     - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                     + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
  if(!(fabs(det) > 1e-9)) return FALSE;
  for(int i = 0; i < 3; i++)
    for(int j = 0; j < 3; j++)
    {
      const int a = (j + 1) % 3, b = (j + 2) % 3, c = (i + 1) % 3, d = (i + 2) % 3;
      inverse[i][j] = (m[a][c] * m[b][d] - m[a][d] * m[b][c]) / det;
    }
  return TRUE;
}

void dt_app_camera_init(dt_app_camera_t *camera,
                        const double (*xyz_to_cam)[3],
                        const double as_shot[3])
{
  // Bradford's cones, at 1 for the white of the day. Not the matrix of sRGB,
  // which has no positive blue left for the light of a candle
  static const double cones[4][3] = { { 0.951253, 0.283112, -0.171525 },
                                      { -0.721131, 1.647101, 0.035278 },
                                      { 0.035739, -0.062935, 0.945916 },
                                      { 0.0, 0.0, 0.0 } };
  const gboolean raw = xyz_to_cam && _invert(xyz_to_cam, camera->cam_to_xyz);
  memcpy(camera->xyz_to_cam, raw ? xyz_to_cam : cones, sizeof(camera->xyz_to_cam));
  if(!raw) _invert(cones, camera->cam_to_xyz);
  camera->raw = raw;
  camera->positive = FALSE;
  camera->tint_stops = raw ? TINT_STOPS : TINT_STOPS_NOT_RAW;
  for(int c = 0; c < 3; c++) camera->as_shot[c] = as_shot[c] / as_shot[1];
  _kelvin(camera, camera->as_shot, &camera->kelvin, &camera->tint);
  const dt_app_setting_info_t *info = &_info[DT_APP_SET_TEMPERATURE];
  camera->shown = CLAMP(round(camera->kelvin / info->step) * info->step, info->min, info->max);
}

void dt_app_camera_positive(dt_app_camera_t *camera)
{
  dt_app_camera_init(camera, NULL, (const double[3]){ 1.0, 1.0, 1.0 });
  camera->positive = TRUE;
}

void dt_app_wb_multipliers(const dt_app_camera_t *camera,
                           const double temperature,
                           const double tint,
                           double multipliers[3])
{
  // the camera's own numbers, not those of its rounded temperature
  if(fabs(temperature - camera->shown) < 1e-6 && fabs(tint) < 1e-6)
  {
    memcpy(multipliers, camera->as_shot, sizeof(camera->as_shot));
    return;
  }
  _multipliers(camera, fmax(1500.0, temperature + camera->kelvin - camera->shown),
               camera->tint * exp2(-tint / 100.0 * camera->tint_stops), multipliers);
}

void dt_app_wb_sliders(const dt_app_camera_t *camera,
                       const double multipliers[3],
                       double *temperature,
                       double *tint)
{
  double kelvin, t;
  _kelvin(camera, multipliers, &kelvin, &t);
  *temperature = kelvin - camera->kelvin + camera->shown;
  *tint = -100.0 / camera->tint_stops * log2(t / camera->tint);
}

gboolean dt_app_wb_from_gray(const double rgb[3],
                             double multipliers[3])
{
  for(int c = 0; c < 3; c++)
    if(!(rgb[c] > 0.001)) return FALSE;
  for(int c = 0; c < 3; c++) multipliers[c] = CLAMP(rgb[1] / rgb[c], 0.0, 8.0);
  return TRUE;
}

// how much each cone of Bradford counts in the luminance of a D50 white
static const double _cone_light[3] = { 0.4307, 0.5290, 0.0403 };

gboolean dt_app_warmth_from_gray(const double XYZ[3],
                                 double multipliers[3])
{
  static const double bradford[3][3] = { { 0.8951, 0.2664, -0.1614 },
                                         { -0.7502, 1.7135, 0.0367 },
                                         { 0.0389, -0.0685, 1.0296 } };
  static const double white[3] = { 0.9642, 1.0, 0.8249 };
  double cones[3];
  for(int c = 0; c < 3; c++)
  {
    double seen = 0.0, usual = 0.0;
    for(int k = 0; k < 3; k++)
    {
      seen += bradford[c][k] * XYZ[k];
      usual += bradford[c][k] * white[k];
    }
    cones[c] = seen / usual;
  }
  return dt_app_wb_from_gray(cones, multipliers);
}

/* ---- the hues of the grading ---- */

// the module counts its hues in a space of its own. Ours are those of the
// colored rail: 0 red, 120 green, 240 blue
static double _hue_to_module(const double hue)
{
  const double h = hue / 60.0;
  dt_aligned_pixel_t rgb = { CLAMP(fabs(h - 3.0) - 1.0, 0.0, 1.0),
                             CLAMP(2.0 - fabs(h - 2.0), 0.0, 1.0),
                             CLAMP(2.0 - fabs(h - 4.0), 0.0, 1.0), 0.0f };
  dt_aligned_pixel_t XYZ = { 0.4124564f * rgb[0] + 0.3575761f * rgb[1] + 0.1804375f * rgb[2],
                             0.2126729f * rgb[0] + 0.7151522f * rgb[1] + 0.0721750f * rgb[2],
                             0.0193339f * rgb[0] + 0.1191920f * rgb[1] + 0.9503041f * rgb[2],
                             0.0f };
  dt_aligned_pixel_t Ych;
  XYZ_to_Ych(XYZ, Ych);
  // the module turns its slider by 30 degrees (ANGLE_SHIFT in colorbalancergb.c)
  const double module = rad2degf(get_hue_angle_from_Ych(Ych)) + 30.0;
  return module < 0.0 ? module + 360.0 : module >= 360.0 ? module - 360.0 : module;
}

static double _hue_from_module(const double module)
{
  // both turn the same way: look for the place between 0 and a full turn
  const double start = _hue_to_module(0.0);
  double turned = fmod(module - start + 720.0, 360.0);
  if(turned > 359.999) turned = 0.0;
  double low = 0.0, high = 360.0;
  for(int i = 0; i < 40; i++)
  {
    const double middle = 0.5 * (low + high);
    if(fmod(_hue_to_module(middle) - start + 720.0, 360.0) > turned)
      high = middle;
    else
      low = middle;
  }
  return 0.5 * (low + high);
}

/* ---- parameters ---- */

// how far the module goes at the end of the slider
#define CONTRAST_FULL 0.5
#define VIBRANCE_FULL 0.6
#define SATURATION_FULL 0.6  // to the right; to the left, down to gray
#define MIX_HUE_FULL 30.0    // degrees, two colors of the mixer are 45 apart
#define MIX_LIGHT_FULL 0.6
#define TEXTURE_FULL 0.35
#define CLARITY_FULL 1.2
#define CLARITY_FULL_LEFT 0.8
#define HAZE_FULL 0.8
#define VIGNETTE_FULL 0.8
#define GRAIN_FULL 60.0
#define NOISE_FULL 1.5

// strongest color of the shadows, the mid-tones and the highlights
static const double _grade_full[3] = { 0.4, 0.08, 0.16 };

static const double _profiles[DT_APP_PROFILES][2] = // contrast, saturation
{
  [DT_APP_PROFILE_NEUTRAL] = { 0.0, 0.0 },
  [DT_APP_PROFILE_VIVID] = { 22.0, 18.0 },
  [DT_APP_PROFILE_PORTRAIT] = { -8.0, 4.0 },
  [DT_APP_PROFILE_FILM] = { -18.0, -14.0 },
};

// the bands of the tone equalizer, from -8 to 0 EV, for a full slider. The
// middle gray is near -2.5. No two neighbors differ by more than their
// distance, or light and dark would change places
#define BANDS 9
#define TONES 4
static const char *const _bands[BANDS] = { "noise", "ultra_deep_blacks", "deep_blacks", "blacks",
                                           "shadows", "midtones", "highlights", "whites",
                                           "speculars" };
static const dt_app_setting_t _tones[TONES] = { DT_APP_SET_HIGHLIGHTS, DT_APP_SET_SHADOWS,
                                                DT_APP_SET_WHITES, DT_APP_SET_BLACKS };
static const double _tone_weights[TONES][BANDS] =
{
  { 0.00, 0.00, 0.00, 0.00, 0.00, 0.10, 0.60, 1.20, 1.00 },
  { 0.00, 0.20, 0.70, 1.30, 1.30, 0.60, 0.10, 0.00, 0.00 },
  { 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.30, 0.90 },
  { 1.20, 1.00, 0.70, 0.30, 0.00, 0.00, 0.00, 0.00, 0.00 },
};

static const char *const _mix_names[3][DT_APP_MIX_COLORS] =
{
  { "hue_red", "hue_orange", "hue_yellow", "hue_green",
    "hue_cyan", "hue_blue", "hue_lavender", "hue_magenta" },
  { "sat_red", "sat_orange", "sat_yellow", "sat_green",
    "sat_cyan", "sat_blue", "sat_lavender", "sat_magenta" },
  { "bright_red", "bright_orange", "bright_yellow", "bright_green",
    "bright_cyan", "bright_blue", "bright_lavender", "bright_magenta" },
};

static const char *const _grade_names[2][3] = { { "shadows_H", "midtones_H", "highlights_H" },
                                                { "shadows_C", "midtones_C", "highlights_C" } };

// of iop/rgbcurve.c
#define MODULE_NODES 20
#define MODULE_LINKED 0
#define MODULE_INDEPENDENT 1
// of iop/bilat.c
#define MODULE_LOCAL_LAPLACIAN 1
// of iop/lens.cc
#define MODULE_LENS_FRINGES 1
#define MODULE_LENS_SHAPE (2 | 4) // vignetting and distortion
// of iop/temperature.c
#define MODULE_WB_AS_SHOT 0
#define MODULE_WB_USER 2
// dt_adaptation_t and dt_illuminant_t of common/
#define MODULE_LINEAR_BRADFORD 0
#define MODULE_ILLUMINANT_PIPE 0
static const char *const _cone_names[3] = { "red", "green", "blue" };

static double _two_sides(const double v,
                         const double left,
                         const double right)
{
  return v / 100.0 * (v < 0.0 ? left : right);
}

static double _two_sides_back(const double x,
                              const double left,
                              const double right)
{
  return x * 100.0 / (x < 0.0 ? left : right);
}

typedef struct _writer_t
{
  dt_app_field_t *fields;
  int n;
} _writer_t;

static void _put(_writer_t *w,
                 const char *name,
                 const int index,
                 const gboolean integer,
                 const double value)
{
  w->fields[w->n++] = (dt_app_field_t){ name, index, integer, value };
}

static void _real(_writer_t *w, const char *name, const double value)
{
  _put(w, name, 0, FALSE, value);
}

static void _whole(_writer_t *w, const char *name, const int value)
{
  _put(w, name, 0, TRUE, value);
}

static void _put_curve(_writer_t *w,
                       const dt_app_curve_t *c,
                       const int channel)
{
  _put(w, "curve_num_nodes", channel, TRUE, c->count);
  _put(w, "curve_type", channel, TRUE, MONOTONE_HERMITE);
  for(int i = 0; i < DT_APP_CURVE_POINTS; i++)
  {
    const int at = 2 * (channel * MODULE_NODES + i);
    _put(w, "curve_nodes", at, FALSE, i < c->count ? c->x[i] : 0.0);
    _put(w, "curve_nodes", at + 1, FALSE, i < c->count ? c->y[i] : 0.0);
  }
}

int dt_app_part_encode(const dt_app_part_t part,
                       const dt_app_settings_t *s,
                       const dt_app_camera_t *camera,
                       dt_app_field_t fields[DT_APP_FIELDS])
{
  _writer_t w = { fields, 0 };
  const double *v = s->v;
  switch(part)
  {
    case DT_APP_PART_PROFILE:
    {
      const double *p = _profiles[CLAMP((int)v[DT_APP_SET_PROFILE], 0, DT_APP_PROFILES - 1)];
      _real(&w, "contrast", p[0] / 100.0 * CONTRAST_FULL);
      _real(&w, "saturation_global", v[DT_APP_SET_BW] > 0.5
            ? -1.0 : _two_sides(p[1], 1.0, SATURATION_FULL));
      _real(&w, "chroma_global", v[DT_APP_SET_BW] > 0.5 ? -1.0 : 0.0);
      break;
    }
    case DT_APP_PART_EXPOSURE:
      _real(&w, "exposure", v[DT_APP_SET_EXPOSURE]);
      // these are for the instance of darktable, once is enough
      _real(&w, "black", 0.0);
      _whole(&w, "mode", 0);
      _whole(&w, "compensate_exposure_bias", FALSE);
      _whole(&w, "compensate_hilite_pres", FALSE);
      break;
    case DT_APP_PART_TONES:
      for(int b = 0; b < BANDS; b++)
      {
        double sum = 0.0;
        for(int t = 0; t < TONES; t++) sum += v[_tones[t]] / 100.0 * _tone_weights[t][b];
        _real(&w, _bands[b], sum);
      }
      // the mask follows the edges closely, or dark things in front of a light
      // wall would be taken for light ones
      _real(&w, "blending", 2.0);
      _real(&w, "feathering", 20.0);
      _whole(&w, "iterations", 3);
      // its measure sees a gray 0.8 EV too light: middle gray at -2.5 EV
      _real(&w, "exposure_boost", -0.86);
      break;
    case DT_APP_PART_CONTRAST:
      _real(&w, "contrast", v[DT_APP_SET_CONTRAST] / 100.0 * CONTRAST_FULL);
      break;
    case DT_APP_PART_CURVE:
      _whole(&w, "curve_autoscale", MODULE_LINKED);
      // so that the middle of the drawing is the middle gray
      _whole(&w, "compensate_middle_grey", TRUE);
      _put_curve(&w, &s->curve[DT_APP_CURVE_ALL], 0);
      break;
    case DT_APP_PART_CURVES_RGB:
      _whole(&w, "curve_autoscale", MODULE_INDEPENDENT);
      _whole(&w, "compensate_middle_grey", TRUE);
      for(int c = 0; c < 3; c++) _put_curve(&w, &s->curve[DT_APP_CURVE_RED + c], c);
      break;
    case DT_APP_PART_WHITE_BALANCE:
    {
      double m[3];
      dt_app_wb_multipliers(camera, v[DT_APP_SET_TEMPERATURE], v[DT_APP_SET_TINT], m);
      _real(&w, "red", m[0]);
      _real(&w, "green", m[1]);
      _real(&w, "blue", m[2]);
      _whole(&w, "preset", dt_app_part_is_neutral(part, s, camera) ? MODULE_WB_AS_SHOT
                                                                  : MODULE_WB_USER);
      break;
    }
    case DT_APP_PART_WARMTH:
    {
      // each cone by its own number, and a gray stays as light as it was
      double m[3] = { 1.0, 1.0, 1.0 }, light = 0.0;
      if(camera->positive)
        dt_app_wb_multipliers(camera, v[DT_APP_SET_TEMPERATURE], v[DT_APP_SET_TINT], m);
      for(int c = 0; c < 3; c++) light += _cone_light[c] * m[c];
      _whole(&w, "adaptation", MODULE_LINEAR_BRADFORD);
      _whole(&w, "illuminant", MODULE_ILLUMINANT_PIPE);
      _real(&w, "gamut", 0.0);
      _whole(&w, "clip", FALSE);
      for(int c = 0; c < 3; c++)
        for(int k = 0; k < 3; k++)
          _put(&w, _cone_names[c], k, FALSE, k == c ? m[c] / light : 0.0);
      break;
    }
    case DT_APP_PART_COLOR:
      _real(&w, "vibrance", v[DT_APP_SET_VIBRANCE] / 100.0 * VIBRANCE_FULL);
      _real(&w, "saturation_global",
            _two_sides(v[DT_APP_SET_SATURATION], 1.0, SATURATION_FULL));
      // the strongest colors resist the one above: this one ends the work
      _real(&w, "chroma_global", -pow(fmin(v[DT_APP_SET_SATURATION], 0.0) / 100.0, 4.0));
      break;
    case DT_APP_PART_MIXER:
      for(int c = 0; c < DT_APP_MIX_COLORS; c++)
      {
        _real(&w, _mix_names[0][c], v[DT_APP_SET_MIX_HUE + c] / 100.0 * MIX_HUE_FULL);
        _real(&w, _mix_names[1][c], 1.0 + v[DT_APP_SET_MIX_SATURATION + c] / 100.0);
        _real(&w, _mix_names[2][c], 1.0 + v[DT_APP_SET_MIX_LIGHT + c] / 100.0 * MIX_LIGHT_FULL);
      }
      break;
    case DT_APP_PART_GRADING:
      for(int r = 0; r < 3; r++)
      {
        // a full turn is red again: kept a little short of it, to come back at
        // the same end of the slider
        _real(&w, _grade_names[0][r], _hue_to_module(fmin(v[DT_APP_SET_GRADE_HUE + r], 359.9)));
        _real(&w, _grade_names[1][r],
              v[DT_APP_SET_GRADE_STRENGTH + r] / 100.0 * _grade_full[r]);
      }
      break;
    case DT_APP_PART_TEXTURE:
    {
      // one short pass on the finest details: more would not follow the hand
      const double speed = -v[DT_APP_SET_TEXTURE] / 100.0 * TEXTURE_FULL;
      _real(&w, "first", speed);
      _real(&w, "second", speed);
      _real(&w, "third", speed);
      _real(&w, "fourth", speed);
      _real(&w, "anisotropy_first", 1.0);
      _real(&w, "anisotropy_second", 1.0);
      _real(&w, "anisotropy_third", 1.0);
      _real(&w, "anisotropy_fourth", 1.0);
      _real(&w, "regularization", 1.0);
      _whole(&w, "iterations", 1);
      _whole(&w, "radius", 8);
      break;
    }
    case DT_APP_PART_CLARITY:
      _real(&w, "detail", _two_sides(v[DT_APP_SET_CLARITY], CLARITY_FULL_LEFT, CLARITY_FULL));
      _whole(&w, "mode", MODULE_LOCAL_LAPLACIAN);
      // neither compress nor lift anything: Lumière does it
      _real(&w, "sigma_r", 1.0);
      _real(&w, "sigma_s", 1.0);
      _real(&w, "midtone", 0.5);
      break;
    case DT_APP_PART_HAZE:
      _real(&w, "strength", v[DT_APP_SET_HAZE] / 100.0 * HAZE_FULL);
      break;
    case DT_APP_PART_VIGNETTE:
      _real(&w, "brightness", v[DT_APP_SET_VIGNETTE] / 100.0 * VIGNETTE_FULL);
      _real(&w, "saturation", 0.0);
      _real(&w, "scale", 60.0);
      _real(&w, "falloff_scale", 70.0);
      // the shape of the frame
      _whole(&w, "autoratio", TRUE);
      break;
    case DT_APP_PART_GRAIN:
      _real(&w, "strength", v[DT_APP_SET_GRAIN] / 100.0 * GRAIN_FULL);
      break;
    case DT_APP_PART_SHARPNESS:
      _real(&w, "amount", v[DT_APP_SET_SHARPNESS] / 100.0);
      break;
    case DT_APP_PART_NOISE:
      // the rest comes from the profile of the camera at that ISO
      _real(&w, "strength", fmax(0.001, v[DT_APP_SET_NOISE] / 100.0 * NOISE_FULL));
      break;
    case DT_APP_PART_LENS:
      _whole(&w, "modify_flags", (v[DT_APP_SET_LENS] > 0.5 ? MODULE_LENS_SHAPE : 0)
                                 | (v[DT_APP_SET_FRINGES] > 0.5 ? MODULE_LENS_FRINGES : 0));
      break;
    case DT_APP_PARTS:
      break;
  }
  return w.n;
}

// the four sliders whose sum comes nearest to the nine bands
static void _solve_tones(const double bands[BANDS],
                         double sliders[TONES])
{
  double m[TONES][TONES + 1];
  for(int i = 0; i < TONES; i++)
  {
    for(int j = 0; j < TONES; j++)
    {
      m[i][j] = 0.0;
      for(int b = 0; b < BANDS; b++) m[i][j] += _tone_weights[i][b] * _tone_weights[j][b];
    }
    m[i][TONES] = 0.0;
    for(int b = 0; b < BANDS; b++) m[i][TONES] += _tone_weights[i][b] * bands[b];
  }
  // positive definite: no pivot to look for
  for(int i = 0; i < TONES; i++)
    for(int k = 0; k < TONES; k++)
    {
      if(k == i) continue;
      const double f = m[k][i] / m[i][i];
      for(int j = i; j <= TONES; j++) m[k][j] -= f * m[i][j];
    }
  for(int i = 0; i < TONES; i++) sliders[i] = 100.0 * m[i][TONES] / m[i][i];
}

static gboolean _get_curve(const dt_app_field_t *f,
                           dt_app_curve_t *c)
{
  const int count = f[0].value;
  dt_app_curve_reset(c);
  // more points than ours, or a curve that does not go from end to end
  if(count < 2 || count > DT_APP_CURVE_POINTS || f[1].value != MONOTONE_HERMITE) return FALSE;
  dt_app_curve_t read = { .count = count };
  for(int i = 0; i < count; i++)
  {
    read.x[i] = f[2 + 2 * i].value;
    read.y[i] = f[3 + 2 * i].value;
    if(i > 0 && !(read.x[i] > read.x[i - 1])) return FALSE;
  }
  if(read.x[0] != 0.0f || read.x[count - 1] != 1.0f) return FALSE;
  *c = read;
  return TRUE;
}

#define CURVE_FIELDS (2 + 2 * DT_APP_CURVE_POINTS)

gboolean dt_app_part_decode(const dt_app_part_t part,
                            const dt_app_field_t *fields,
                            const dt_app_camera_t *camera,
                            dt_app_settings_t *s)
{
  double *v = s->v;
  const dt_app_field_t *f = fields;
  gboolean curves = TRUE;
  switch(part)
  {
    case DT_APP_PART_PROFILE:
    {
      const double contrast = f[0].value * 100.0 / CONTRAST_FULL;
      int best = 0;
      for(int p = 1; p < DT_APP_PROFILES; p++)
        if(fabs(contrast - _profiles[p][0]) < fabs(contrast - _profiles[best][0])) best = p;
      v[DT_APP_SET_PROFILE] = best;
      v[DT_APP_SET_BW] = f[1].value < -0.999;
      break;
    }
    case DT_APP_PART_EXPOSURE:
      v[DT_APP_SET_EXPOSURE] = f[0].value;
      break;
    case DT_APP_PART_TONES:
    {
      double bands[BANDS], sliders[TONES];
      for(int b = 0; b < BANDS; b++) bands[b] = f[b].value;
      _solve_tones(bands, sliders);
      for(int t = 0; t < TONES; t++) v[_tones[t]] = sliders[t];
      break;
    }
    case DT_APP_PART_CONTRAST:
      v[DT_APP_SET_CONTRAST] = f[0].value * 100.0 / CONTRAST_FULL;
      break;
    case DT_APP_PART_CURVE:
      curves = _get_curve(f + 2, &s->curve[DT_APP_CURVE_ALL]);
      break;
    case DT_APP_PART_CURVES_RGB:
      for(int c = 0; c < 3; c++)
        curves &= _get_curve(f + 2 + c * CURVE_FIELDS, &s->curve[DT_APP_CURVE_RED + c]);
      break;
    case DT_APP_PART_WHITE_BALANCE:
    {
      // it stays as the camera wants it, whatever is there
      if(camera->positive) return TRUE;
      const double m[3] = { f[0].value, f[1].value, f[2].value };
      const gboolean as_shot = f[3].value == MODULE_WB_AS_SHOT;
      if(as_shot || !(m[1] > 0.0))
      {
        v[DT_APP_SET_TEMPERATURE] = camera->shown;
        v[DT_APP_SET_TINT] = 0.0;
        // darktable takes the camera's numbers then, whatever is written there
        return as_shot;
      }
      dt_app_wb_sliders(camera, m, &v[DT_APP_SET_TEMPERATURE], &v[DT_APP_SET_TINT]);
      break;
    }
    case DT_APP_PART_WARMTH:
    {
      if(!camera->positive) return TRUE;
      double m[3];
      if(!(f[8].value > 0.0)) return FALSE;
      for(int c = 0; c < 3; c++) m[c] = f[4 + 4 * c].value / f[8].value;
      dt_app_wb_sliders(camera, m, &v[DT_APP_SET_TEMPERATURE], &v[DT_APP_SET_TINT]);
      for(int i = DT_APP_SET_TEMPERATURE; i <= DT_APP_SET_TINT; i++)
      {
        const double near = round(v[i] / _info[i].step) * _info[i].step;
        if(fabs(v[i] - near) < 0.05 * _info[i].step) v[i] = near;
        v[i] = CLAMP(v[i], _info[i].min, _info[i].max);
      }
      break;
    }
    case DT_APP_PART_COLOR:
      v[DT_APP_SET_VIBRANCE] = f[0].value * 100.0 / VIBRANCE_FULL;
      v[DT_APP_SET_SATURATION] = _two_sides_back(f[1].value, 1.0, SATURATION_FULL);
      break;
    case DT_APP_PART_MIXER:
      for(int c = 0; c < DT_APP_MIX_COLORS; c++)
      {
        v[DT_APP_SET_MIX_HUE + c] = f[3 * c].value * 100.0 / MIX_HUE_FULL;
        v[DT_APP_SET_MIX_SATURATION + c] = (f[3 * c + 1].value - 1.0) * 100.0;
        v[DT_APP_SET_MIX_LIGHT + c] = (f[3 * c + 2].value - 1.0) * 100.0 / MIX_LIGHT_FULL;
      }
      break;
    case DT_APP_PART_GRADING:
      for(int r = 0; r < 3; r++)
      {
        const double hue = _hue_from_module(f[2 * r].value);
        v[DT_APP_SET_GRADE_HUE + r] = hue > 359.8 ? 360.0 : hue;
        v[DT_APP_SET_GRADE_STRENGTH + r] = f[2 * r + 1].value * 100.0 / _grade_full[r];
      }
      break;
    case DT_APP_PART_TEXTURE:
      v[DT_APP_SET_TEXTURE] = -f[0].value * 100.0 / TEXTURE_FULL;
      break;
    case DT_APP_PART_CLARITY:
      v[DT_APP_SET_CLARITY] = _two_sides_back(f[0].value, CLARITY_FULL_LEFT, CLARITY_FULL);
      break;
    case DT_APP_PART_HAZE:
      v[DT_APP_SET_HAZE] = f[0].value * 100.0 / HAZE_FULL;
      break;
    case DT_APP_PART_VIGNETTE:
      v[DT_APP_SET_VIGNETTE] = f[0].value * 100.0 / VIGNETTE_FULL;
      break;
    case DT_APP_PART_GRAIN:
      v[DT_APP_SET_GRAIN] = f[0].value * 100.0 / GRAIN_FULL;
      break;
    case DT_APP_PART_SHARPNESS:
      v[DT_APP_SET_SHARPNESS] = f[0].value * 100.0;
      break;
    case DT_APP_PART_NOISE:
      v[DT_APP_SET_NOISE] = f[0].value <= 0.0011 ? 0.0 : f[0].value * 100.0 / NOISE_FULL;
      break;
    case DT_APP_PART_LENS:
    {
      const int flags = f[0].value;
      v[DT_APP_SET_LENS] = (flags & MODULE_LENS_SHAPE) != 0;
      v[DT_APP_SET_FRINGES] = (flags & MODULE_LENS_FRINGES) != 0;
      break;
    }
    case DT_APP_PARTS:
      return FALSE;
  }

  for(int i = 0; i < DT_APP_SETTINGS; i++)
    if(dt_app_setting_part(i) == part)
    {
      // single precision leaves 24.999998 where 25 was
      const double near = round(v[i] / _info[i].step) * _info[i].step;
      if(fabs(v[i] - near) < 0.01 * _info[i].step) v[i] = near;
      v[i] = CLAMP(v[i], _info[i].min, _info[i].max);
    }

  // would our sliders write the same thing?
  dt_app_field_t again[DT_APP_FIELDS];
  const int n = dt_app_part_encode(part, s, camera, again);
  if(!curves) return FALSE;
  for(int i = 0; i < n; i++)
    if(fabs(again[i].value - fields[i].value) > (again[i].integer ? 0.0 : 0.002)
       && !(part == DT_APP_PART_GRADING && !(i & 1)
            && fabs(fabs(again[i].value - fields[i].value) - 360.0) < 0.5))
      return FALSE;
  return TRUE;
}

/* ---- neutral ---- */

double dt_app_setting_default(const dt_app_setting_t setting,
                              const dt_app_camera_t *camera)
{
  switch(setting)
  {
    case DT_APP_SET_TEMPERATURE: return camera->shown;
    case DT_APP_SET_LENS:
    case DT_APP_SET_FRINGES:     return camera->raw ? 1.0 : 0.0;
    default:                     return 0.0;
  }
}

void dt_app_settings_neutral(dt_app_settings_t *s,
                             const dt_app_camera_t *camera)
{
  memset(s, 0, sizeof(*s));
  s->v[DT_APP_SET_TEMPERATURE] = camera->shown;
  for(int c = 0; c < DT_APP_CURVES; c++) dt_app_curve_reset(&s->curve[c]);
}

gboolean dt_app_part_is_neutral(const dt_app_part_t part,
                                const dt_app_settings_t *s,
                                const dt_app_camera_t *camera)
{
  if(part == DT_APP_PART_WHITE_BALANCE && camera->positive) return TRUE;
  if(part == DT_APP_PART_WARMTH)
    return !camera->positive
           || (fabs(s->v[DT_APP_SET_TEMPERATURE] - camera->shown) < 1e-6
               && fabs(s->v[DT_APP_SET_TINT]) < 1e-6);
  if(part == DT_APP_PART_CURVE) return dt_app_curve_is_straight(&s->curve[DT_APP_CURVE_ALL]);
  if(part == DT_APP_PART_CURVES_RGB)
    return dt_app_curve_is_straight(&s->curve[DT_APP_CURVE_RED])
           && dt_app_curve_is_straight(&s->curve[DT_APP_CURVE_GREEN])
           && dt_app_curve_is_straight(&s->curve[DT_APP_CURVE_BLUE]);
  for(int i = 0; i < DT_APP_SETTINGS; i++)
  {
    // a hue alone colors nothing
    const gboolean hue = i >= DT_APP_SET_GRADE_HUE && i < DT_APP_SET_GRADE_STRENGTH;
    const double neutral = i == DT_APP_SET_TEMPERATURE ? camera->shown : 0.0;
    if(!hue && dt_app_setting_part(i) == part && fabs(s->v[i] - neutral) > 1e-6) return FALSE;
  }
  return TRUE;
}

gboolean dt_app_group_is_neutral(const dt_app_group_t group,
                                 const dt_app_settings_t *s,
                                 const dt_app_camera_t *camera)
{
  for(int p = 0; p < DT_APP_PARTS; p++)
    if(_parts[p].group == group && !dt_app_part_is_neutral(p, s, camera)) return FALSE;
  return TRUE;
}

/* ---- Auto ---- */

// the luminance under which that share of the photo is, 0 to 1
static double _share(const guint histogram[256],
                     const double total,
                     const double share)
{
  double sum = 0.0;
  for(int i = 0; i < 256; i++)
  {
    sum += histogram[i];
    if(sum >= share * total) return i / 255.0;
  }
  return 1.0;
}

static double _in_steps(const dt_app_setting_t setting,
                        const double value)
{
  const dt_app_setting_info_t *info = &_info[setting];
  return CLAMP(round(value / info->step) * info->step, info->min, info->max);
}

void dt_app_auto(const guint histogram[256],
                 const double saturation,
                 dt_app_settings_t *s)
{
  double total = 0.0;
  for(int i = 0; i < 256; i++) total += histogram[i];
  if(total <= 0.0) return;

  // the middle of the photo goes most of the way to the middle gray, and never
  // far: a photo of the night stays dark
  const double middle = fmax(_share(histogram, total, 0.5), 0.02);
  const double ev = CLAMP(0.6 * 2.2 * log2(0.46 / middle), -1.5, 1.5);

  // what comes out of it, for the ends
  const double gain = exp2(ev / 2.2);
  const double low = _share(histogram, total, 0.05) * gain;
  const double high = fmin(_share(histogram, total, 0.95) * gain, 1.2);
  const double black = _share(histogram, total, 0.002) * gain;
  const double white = _share(histogram, total, 0.998) * gain;
  const double spread = high - low;

  s->v[DT_APP_SET_EXPOSURE] = _in_steps(DT_APP_SET_EXPOSURE, ev);
  s->v[DT_APP_SET_CONTRAST] =
    _in_steps(DT_APP_SET_CONTRAST, CLAMP((0.55 - spread) * 60.0, 0.0, 25.0));
  s->v[DT_APP_SET_HIGHLIGHTS] =
    _in_steps(DT_APP_SET_HIGHLIGHTS, -CLAMP((high - 0.80) * 200.0, 0.0, 50.0));
  s->v[DT_APP_SET_SHADOWS] =
    _in_steps(DT_APP_SET_SHADOWS, CLAMP((0.18 - low) * 200.0, 0.0, 35.0));
  s->v[DT_APP_SET_WHITES] =
    _in_steps(DT_APP_SET_WHITES, CLAMP((0.92 - white) * 100.0, 0.0, 25.0));
  s->v[DT_APP_SET_BLACKS] =
    _in_steps(DT_APP_SET_BLACKS, -CLAMP((black - 0.04) * 150.0, 0.0, 25.0));
  s->v[DT_APP_SET_VIBRANCE] =
    _in_steps(DT_APP_SET_VIBRANCE, CLAMP((0.45 - saturation) * 40.0, 0.0, 18.0));
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
