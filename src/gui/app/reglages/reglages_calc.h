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

#pragma once

#include <glib.h>

// DT_IOP_TEMP_USER of iop/temperature.c
#define DT_APP_WB_USER 2

G_BEGIN_DECLS

/* from the sliders of the app to the parameters of darktable's modules, and
   back. Nothing here knows the interface, the photo or the history: numbers
   in, numbers out. reglages_modules.h does the rest.

   dt_app_settings_t holds what a person sees: one number per slider, the
   curves, the profile. It is all that has to be kept or compared to copy
   settings (lot 10) or to translate a Lightroom preset (lot 7).

   A part is one instance of one module, and carries one or more settings.
   dt_app_part_encode() gives the parameters it takes, by name, and
   dt_app_part_decode() reads them back. A part at its neutral values must be
   switched off: some modules change the photo a little even with all their
   sliders at zero. For a mask (lot 6), the same fields go in an instance of
   the module that has a name of its own.

   Each part has its own instance, named after its section, so that nothing is
   ever written over what a person has done in darktable. White balance and lens
   correction have only one, it is shared. */

typedef enum dt_app_setting_t
{
  DT_APP_SET_PROFILE = 0, // dt_app_profile_t
  DT_APP_SET_BW,          // 0 or 1
  DT_APP_SET_EXPOSURE,
  DT_APP_SET_CONTRAST,
  DT_APP_SET_HIGHLIGHTS,
  DT_APP_SET_SHADOWS,
  DT_APP_SET_WHITES,
  DT_APP_SET_BLACKS,
  DT_APP_SET_TEMPERATURE, // K; neutral is the value of the camera
  DT_APP_SET_TINT,
  DT_APP_SET_VIBRANCE,
  DT_APP_SET_SATURATION,
  DT_APP_SET_MIX_HUE,     // the 8 colors, DT_APP_MIX_COLORS in a row
  DT_APP_SET_MIX_SATURATION = DT_APP_SET_MIX_HUE + 8,
  DT_APP_SET_MIX_LIGHT = DT_APP_SET_MIX_SATURATION + 8,
  DT_APP_SET_GRADE_HUE = DT_APP_SET_MIX_LIGHT + 8, // shadows, mid-tones, highlights
  DT_APP_SET_GRADE_STRENGTH = DT_APP_SET_GRADE_HUE + 3,
  DT_APP_SET_TEXTURE = DT_APP_SET_GRADE_STRENGTH + 3,
  DT_APP_SET_CLARITY,
  DT_APP_SET_HAZE,
  DT_APP_SET_VIGNETTE,
  DT_APP_SET_GRAIN,
  DT_APP_SET_SHARPNESS,
  DT_APP_SET_NOISE,
  DT_APP_SET_LENS,        // 0 or 1
  DT_APP_SET_FRINGES,     // 0 or 1
  DT_APP_SETTINGS
} dt_app_setting_t;

#define DT_APP_MIX_COLORS 8

typedef enum dt_app_profile_t
{
  DT_APP_PROFILE_NEUTRAL = 0,
  DT_APP_PROFILE_VIVID,
  DT_APP_PROFILE_PORTRAIT,
  DT_APP_PROFILE_FILM,
  DT_APP_PROFILES
} dt_app_profile_t;

typedef enum dt_app_group_t
{
  DT_APP_GROUP_PROFILE = 0, // above the sections, without an eye
  DT_APP_GROUP_LIGHT,
  DT_APP_GROUP_CURVE,
  DT_APP_GROUP_COLOR,
  DT_APP_GROUP_MIXER,
  DT_APP_GROUP_GRADING,
  DT_APP_GROUP_EFFECTS,
  DT_APP_GROUP_DETAIL,
  DT_APP_GROUP_OPTICS,
  DT_APP_GROUPS
} dt_app_group_t;

/** the contract of app/DESIGN.md */
typedef struct dt_app_setting_info_t
{
  const char *key;   // "exp": for files, tests and conf keys, never changes
  const char *label; // "Exposition"
  dt_app_group_t group;
  double min, max, step;
  int digits;
  const char *unit;
} dt_app_setting_info_t;

const dt_app_setting_info_t *dt_app_setting_info(const dt_app_setting_t setting);

/** DT_APP_SETTINGS if there is none of that key */
dt_app_setting_t dt_app_setting_from_key(const char *key);

/* ---- curves ---- */

#define DT_APP_CURVE_POINTS 16

typedef enum dt_app_channel_t
{
  DT_APP_CURVE_ALL = 0,
  DT_APP_CURVE_RED,
  DT_APP_CURVE_GREEN,
  DT_APP_CURVE_BLUE,
  DT_APP_CURVES
} dt_app_channel_t;

/** points in the order of x, 0 to 1 both ways; the first and the last one
 *  stay at x 0 and 1 */
typedef struct dt_app_curve_t
{
  int count;
  float x[DT_APP_CURVE_POINTS], y[DT_APP_CURVE_POINTS];
} dt_app_curve_t;

void dt_app_curve_reset(dt_app_curve_t *c);

gboolean dt_app_curve_is_straight(const dt_app_curve_t *c);

/** the new point's place, or -1 when there are 16 already or one is too near */
int dt_app_curve_add(dt_app_curve_t *c,
                     const float x,
                     const float y);

/** a point cannot go over its neighbors, and the ends only go up and down */
void dt_app_curve_move(dt_app_curve_t *c,
                       const int point,
                       const float x,
                       const float y);

/** FALSE for the ends */
gboolean dt_app_curve_remove(dt_app_curve_t *c,
                             const int point);

/** what the module will draw between the points */
float dt_app_curve_value(const dt_app_curve_t *c,
                         const float x);

/* ---- all the settings of a photo ---- */

typedef struct dt_app_settings_t
{
  double v[DT_APP_SETTINGS];
  dt_app_curve_t curve[DT_APP_CURVES];
} dt_app_settings_t;

/** what the white balance needs to know of the photo */
typedef struct dt_app_camera_t
{
  double xyz_to_cam[4][3];
  double as_shot[3];  // multipliers of the camera, green at 1
  // worked out by dt_app_camera_init()
  double cam_to_xyz[3][3];
  gboolean raw;
  gboolean positive;   // see dt_app_camera_positive()
  double tint_stops;   // at the end of the slider
  double kelvin, tint; // of as_shot
  double shown;        // the same in the steps and in the limits of the slider
} dt_app_camera_t;

/** xyz_to_cam NULL: a file that is not raw */
void dt_app_camera_init(dt_app_camera_t *camera,
                        const double (*xyz_to_cam)[3],
                        const double as_shot[3]);

/** for a negative that is turned into a positive: the colors of the sensor say
 *  nothing of the light any more, and temperature and tint go to a part that
 *  works on the positive, DT_APP_PART_WARMTH */
void dt_app_camera_positive(dt_app_camera_t *camera);

/** the settings of an untouched photo; lens and fringes off */
void dt_app_settings_neutral(dt_app_settings_t *s,
                             const dt_app_camera_t *camera);

/** one of them, where a double click on the slider goes back to. Lens and
 *  fringes start at "yes" (app/DESIGN.md) for a raw; a JPEG was corrected by
 *  its camera already */
double dt_app_setting_default(const dt_app_setting_t setting,
                              const dt_app_camera_t *camera);

/** is anything set in that section? */
gboolean dt_app_group_is_neutral(const dt_app_group_t group,
                                 const dt_app_settings_t *s,
                                 const dt_app_camera_t *camera);

/* ---- modules ---- */

typedef enum dt_app_part_t
{
  DT_APP_PART_PROFILE = 0,
  DT_APP_PART_EXPOSURE,
  DT_APP_PART_TONES,
  DT_APP_PART_CONTRAST,
  DT_APP_PART_CURVE,
  DT_APP_PART_CURVES_RGB,
  DT_APP_PART_WHITE_BALANCE,
  DT_APP_PART_WARMTH, // the same two sliders, see dt_app_camera_positive()
  DT_APP_PART_COLOR,
  DT_APP_PART_MIXER,
  DT_APP_PART_GRADING,
  DT_APP_PART_TEXTURE,
  DT_APP_PART_CLARITY,
  DT_APP_PART_HAZE,
  DT_APP_PART_VIGNETTE,
  DT_APP_PART_GRAIN,
  DT_APP_PART_SHARPNESS,
  DT_APP_PART_NOISE,
  DT_APP_PART_LENS,
  DT_APP_PARTS
} dt_app_part_t;

/** several parts may use one module: the pipe has them in the order of this
 *  enum */
typedef struct dt_app_part_info_t
{
  dt_app_group_t group;
  const char *op;
  const char *name; // of the instance; NULL: the only one there is
} dt_app_part_info_t;

const dt_app_part_info_t *dt_app_part_info(const dt_app_part_t part);

/** the part a setting goes to. Temperature and tint: the white balance; write
 *  the warmth with it, only one of them does something */
dt_app_part_t dt_app_setting_part(const dt_app_setting_t setting);

dt_app_part_t dt_app_curve_part(const dt_app_channel_t channel);

/** one parameter of a module, by its name in the introspection. For an array,
 *  the name of the array and the place of the number in it. */
typedef struct dt_app_field_t
{
  const char *name;
  int index;
  gboolean integer; // int, enum or gboolean; otherwise float
  double value;
} dt_app_field_t;

#define DT_APP_FIELDS 160

gboolean dt_app_part_is_neutral(const dt_app_part_t part,
                                const dt_app_settings_t *s,
                                const dt_app_camera_t *camera);

/** returns how many fields it wrote: the same ones, in the same order,
 *  whatever the settings. The other parameters of the module stay as they are. */
int dt_app_part_encode(const dt_app_part_t part,
                       const dt_app_settings_t *s,
                       const dt_app_camera_t *camera,
                       dt_app_field_t fields[DT_APP_FIELDS]);

/** fields are those of dt_app_part_encode() with the values of the module.
 *  FALSE: no position of our sliders gives these values, so they were set in
 *  darktable; s then gets the nearest ones. */
gboolean dt_app_part_decode(const dt_app_part_t part,
                            const dt_app_field_t *fields,
                            const dt_app_camera_t *camera,
                            dt_app_settings_t *s);

/* ---- white balance ---- */

/** the multipliers for what the two sliders show */
void dt_app_wb_multipliers(const dt_app_camera_t *camera,
                           const double temperature,
                           const double tint,
                           double multipliers[3]);

/** and back */
void dt_app_wb_sliders(const dt_app_camera_t *camera,
                       const double multipliers[3],
                       double *temperature,
                       double *tint);

/** the multipliers that turn that color gray, for the picker; FALSE when it is
 *  too dark or burnt to tell */
gboolean dt_app_wb_from_gray(const double rgb[3],
                             double multipliers[3]);

/** the same for a positive: XYZ is what that place looks like, for the white of
 *  a D50 light */
gboolean dt_app_warmth_from_gray(const double XYZ[3],
                                 double multipliers[3]);

/* ---- Auto ---- */

/** sets the six settings of Lumière and the vibrance, and nothing else, from
 *  what the photo looks like without them: how many pixels have each 8-bit
 *  luminance, and the mean saturation, 0 to 1 */
void dt_app_auto(const guint histogram[256],
                 const double saturation,
                 dt_app_settings_t *s);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
