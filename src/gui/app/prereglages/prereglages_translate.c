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

#include "gui/app/prereglages/prereglages_translate.h"

#include <math.h>
#include <string.h>

// from 6500 K to 10000 K
#define FULL_MIRED 53.85

#define SAME "Même réglage dans l’app, échelle à calibrer"
#define OTHER "Calcul différent, rendu à comparer"
#define ADOBE "Profil d’Adobe, non repris"
#define MASK "Masque du preset, prévu plus tard"
#define NOTHING "Pas encore d’équivalent"

/* ---- the report ---- */

static void _line_free(gpointer data)
{
  dt_app_report_line_t *line = data;
  g_free(line->label);
  g_free(line->value);
  g_free(line);
}

dt_app_translation_t *dt_app_translation_new(void)
{
  dt_app_translation_t *t = g_new0(dt_app_translation_t, 1);
  t->lines = g_ptr_array_new_with_free_func(_line_free);
  t->words = g_ptr_array_new_with_free_func(g_free);
  for(int i = 0; i < DT_APP_CURVES; i++) dt_app_curve_reset(&t->s.curve[i]);
  return t;
}

void dt_app_translation_free(dt_app_translation_t *t)
{
  if(!t) return;
  g_ptr_array_free(t->lines, TRUE);
  g_ptr_array_free(t->words, TRUE);
  g_free(t);
}

int dt_app_translation_count(const dt_app_translation_t *t,
                             const dt_app_verdict_t verdict)
{
  int count = 0;
  for(guint i = 0; i < t->lines->len; i++)
    count += ((const dt_app_report_line_t *)g_ptr_array_index(t->lines, i))->verdict == verdict;
  return count;
}

const char *dt_app_verdict_text(const dt_app_verdict_t verdict)
{
  static const char *const texts[DT_APP_VERDICTS] = { "Repris", "Approché", "Ignoré" };
  return texts[verdict];
}

static gboolean _as_number(const char *text,
                           double *number)
{
  char *end = NULL;
  *number = g_ascii_strtod(text, &end);
  return end != text && !*end && isfinite(*number);
}

void dt_app_translation_say(dt_app_translation_t *t,
                            const char *label,
                            const char *value,
                            const dt_app_verdict_t verdict,
                            const char *why)
{
  dt_app_report_line_t *line = g_new0(dt_app_report_line_t, 1);
  line->label = g_strdup(label);
  line->value = g_strdup(value);
  line->verdict = verdict;
  line->why = why;
  double number;
  if(value && _as_number(value, &number)) g_strdelimit(line->value, ".", ',');
  g_ptr_array_add(t->lines, line);
}

// returns TRUE if the value had to be held at the end of our slider
static gboolean _set(dt_app_translation_t *t,
                     const dt_app_setting_t setting,
                     const double value)
{
  const dt_app_setting_info_t *info = dt_app_setting_info(setting);
  t->has[setting] = TRUE;
  t->s.v[setting] = CLAMP(value, info->min, info->max);
  return fabs(t->s.v[setting] - value) > 1e-9;
}

/* ---- scales of develop/lightroom.c ---- */

// a value of one field of the module, on the slider that gives it
static double _on_slider(const dt_app_setting_t setting,
                         const char *name,
                         const double value)
{
  const dt_app_part_t part = dt_app_setting_part(setting);
  const double light[3] = { 1.0, 1.0, 1.0 };
  dt_app_camera_t camera;
  dt_app_camera_init(&camera, NULL, light);
  dt_app_settings_t s;
  dt_app_settings_neutral(&s, &camera);
  // not at zero, or the other fields would say that nothing is set
  s.v[setting] = value < 0.0 ? -50.0 : 50.0;
  dt_app_field_t f[DT_APP_FIELDS];
  const int n = dt_app_part_encode(part, &s, &camera, f);
  for(int i = 0; i < n; i++)
    if(!strcmp(f[i].name, name)) f[i].value = value;
  dt_app_part_decode(part, f, &camera, &s);
  return round(s.v[setting]);
}

// lr2dt_vignette_gain()
static double _vignette(const double v)
{
  const double amount = CLAMP(v, -100.0, 100.0);
  return _on_slider(DT_APP_SET_VIGNETTE, "brightness",
                    amount < 0.0 ? pow(1.0 + amount / 100.0, 2.5) - 1.0 : 0.74 * amount / 100.0);
}

// lr2dt_clarity()
static double _clarity(const double v)
{
  return _on_slider(DT_APP_SET_CLARITY, "detail", 0.65 * CLAMP(v, -100.0, 100.0) / 100.0);
}

// lr2dt_grain_amount()
static double _grain(const double v)
{
  return _on_slider(DT_APP_SET_GRAIN, "strength", 0.8 * CLAMP(v, 0.0, 100.0));
}

/* ---- the curves ---- */

// _lr_parametric_curve() and what it needs, from develop/lightroom.c
static double _param_lower(const double x)
{
  return (2.0 - x) * x * x * x;
}

static double _param_upper(const double x)
{
  return x * (2.0 + (x - 2.0) * x * x);
}

static double _param_bend(const double x,
                          const double sh,
                          const double hl)
{
  const double t = (1.0 - sh) * (1.0 - hl) * _param_lower(x) + sh * hl * _param_upper(x);
  if(x <= 0.5)
    return t + (1.0 - sh) * hl * _param_lower(2.0 * x) * 0.5
             + sh * (1.0 - hl) * _param_upper(2.0 * x) * 0.5;
  return t + (1.0 - sh) * hl * (0.5 + _param_upper(2.0 * x - 1.0) * 0.5)
           + sh * (1.0 - hl) * (0.5 + _param_lower(2.0 * x - 1.0) * 0.5);
}

static double _parametric(const double x,
                          const double split[3],
                          const double value[4])
{
  if(x <= 0.0) return 0.0;
  if(x >= 1.0) return 1.0;
  const double s1 = CLAMP(split[0], 0.001, 0.97);
  const double s2 = CLAMP(split[1], s1 + 0.01, 0.98);
  const double s3 = CLAMP(split[2], s2 + 0.01, 0.99);
  double v[4];
  for(int i = 0; i < 4; i++) v[i] = (CLAMP(value[i], -100.0, 100.0) + 100.0) / 200.0;

  const double mc = -log(2.0) / log(s2);
  const double mid = pow(_param_bend(0.5, v[1], v[2]), 1.0 / mc);
  const double base = pow(_param_bend(pow(x, mc), v[1], v[2]), 1.0 / mc);
  if(x < s2)
  {
    const double sc = -log(2.0) / log(s1 / s2);
    return mid * pow(_param_bend(pow(base / mid, sc), v[0], 0.5), 1.0 / sc);
  }
  const double hc = -log(2.0) / log((s3 - s2) / (1.0 - s2));
  const double ht = pow(MAX(base - mid, 0.0) / (1.0 - mid), hc);
  if(ht < 1e-6) return base;
  return mid + (1.0 - mid) * pow(_param_bend(ht, 0.5, v[3]), 1.0 / hc);
}

// what Lightroom writes: two points or more, from left to right
static gboolean _is_curve(const GArray *points)
{
  const int count = points->len / 2;
  const float *p = &g_array_index(points, float, 0);
  for(int i = 0; i < 2 * count; i++)
    if(!(p[i] >= 0.0f && p[i] <= 255.0f)) return FALSE;
  for(int i = 1; i < count; i++)
    if(p[2 * i] <= p[2 * i - 2]) return FALSE;
  return count > 1;
}

// the points of the file between the ends of our curve: straight before the
// first and after the last one, as Lightroom does. FALSE: they are not kept
// as they are, there are too many or they are too near
static gboolean _curve_from_points(const GArray *points,
                                   dt_app_curve_t *c)
{
  const int count = points->len / 2;
  const float *p = &g_array_index(points, float, 0);
  dt_app_curve_reset(c);
  c->y[0] = p[1] / 255.0f;
  c->y[1] = p[2 * count - 1] / 255.0f;
  gboolean kept = TRUE;
  for(int i = 0; i < count; i++)
  {
    const float x = p[2 * i] / 255.0f, y = p[2 * i + 1] / 255.0f;
    if(x <= 0.0f || x >= 1.0f) continue;
    kept &= dt_app_curve_add(c, x, y) >= 0;
  }
  return kept;
}

static float _points_value(const GArray *points,
                           const float x)
{
  const int count = points->len / 2;
  const float *p = &g_array_index(points, float, 0);
  if(x * 255.0f <= p[0]) return p[1] / 255.0f;
  for(int i = 1; i < count; i++)
  {
    const float a = p[2 * i - 2], b = p[2 * i];
    if(x * 255.0f <= b)
      return (p[2 * i - 1] + (b > a ? (x * 255.0f - a) / (b - a) : 1.0f)
                             * (p[2 * i + 1] - p[2 * i - 1])) / 255.0f;
  }
  return p[2 * count - 1] / 255.0f;
}

// 16 points spread over the whole curve
static void _spread(dt_app_curve_t *c)
{
  c->count = DT_APP_CURVE_POINTS;
  for(int i = 0; i < c->count; i++) c->x[i] = i / (c->count - 1.0f);
}

static double _entry_number(const dt_app_lr_file_t *file,
                            const char *name,
                            const double usual)
{
  const dt_app_lr_entry_t *entry = dt_app_lr_entry(file, name);
  return entry && !entry->structure ? g_ascii_strtod(entry->value, NULL) : usual;
}

static void _translate_curves(const dt_app_lr_file_t *file,
                              dt_app_translation_t *t)
{
  static const char *const labels[DT_APP_CURVES] =
    { "Courbe", "Courbe du rouge", "Courbe du vert", "Courbe du bleu" };
  static const char *const names[4] =
    { "ParametricShadows", "ParametricDarks", "ParametricLights", "ParametricHighlights" };
  double value[4], split[3];
  gboolean parametric = FALSE;
  for(int i = 0; i < 4; i++)
  {
    value[i] = _entry_number(file, names[i], 0.0);
    parametric |= value[i] != 0.0;
  }
  split[0] = _entry_number(file, "ParametricShadowSplit", 25.0) / 100.0;
  split[1] = _entry_number(file, "ParametricMidtoneSplit", 50.0) / 100.0;
  split[2] = _entry_number(file, "ParametricHighlightSplit", 75.0) / 100.0;

  for(int i = 0; i < DT_APP_CURVES; i++)
  {
    const GArray *points = file->curve[i];
    dt_app_curve_t *c = &t->s.curve[i];
    gboolean kept = TRUE;
    if(points && !_is_curve(points))
      dt_app_translation_say(t, labels[i], NULL, DT_APP_VERDICT_LEFT, "Courbe illisible dans le fichier");
    else if(points)
    {
      kept = _curve_from_points(points, c);
      if(!kept)
      {
        _spread(c);
        for(int k = 0; k < c->count; k++) c->y[k] = _points_value(points, c->x[k]);
      }
      gboolean straight = TRUE;
      for(guint k = 0; k + 1 < points->len; k += 2)
        straight &= fabsf(g_array_index(points, float, k) - g_array_index(points, float, k + 1))
                    <= 1.0f;
      if(straight)
      {
        t->zero++;
        dt_app_curve_reset(c);
      }
      else
      {
        t->has_curve[i] = TRUE;
        char *text = g_strdup_printf("%u points", points->len / 2);
        dt_app_translation_say(t, labels[i], text, kept ? DT_APP_VERDICT_KEPT : DT_APP_VERDICT_NEAR,
             kept ? "Même courbe" : "Même courbe, ramenée à 16 points");
        g_free(text);
      }
    }
    if(i == DT_APP_CURVE_ALL && parametric)
    {
      // Lightroom bends first, then goes through the points
      const dt_app_curve_t before = *c;
      _spread(c);
      for(int k = 0; k < c->count; k++)
        c->y[k] = dt_app_curve_value(&before, _parametric(c->x[k], split, value));
      t->has_curve[i] = TRUE;
    }
  }
}

/* ---- the sliders ---- */

typedef double (*_scale_t)(const double v);

typedef struct _slider_t
{
  const char *name;
  dt_app_setting_t setting;
  const char *label;
  dt_app_verdict_t verdict;
  _scale_t scale; // NULL: 1 for 1
} _slider_t;

#define KEPT DT_APP_VERDICT_KEPT
#define NEAR DT_APP_VERDICT_NEAR

static const _slider_t _sliders[] =
{
  { "Exposure2012", DT_APP_SET_EXPOSURE, "Exposition", KEPT, NULL },
  { "Contrast2012", DT_APP_SET_CONTRAST, "Contraste", KEPT, NULL },
  { "Highlights2012", DT_APP_SET_HIGHLIGHTS, "Hautes lumières", NEAR, NULL },
  { "Shadows2012", DT_APP_SET_SHADOWS, "Ombres", NEAR, NULL },
  { "Whites2012", DT_APP_SET_WHITES, "Blancs", KEPT, NULL },
  { "Blacks2012", DT_APP_SET_BLACKS, "Noirs", KEPT, NULL },
  { "Vibrance", DT_APP_SET_VIBRANCE, "Vibrance", KEPT, NULL },
  { "Saturation", DT_APP_SET_SATURATION, "Saturation", KEPT, NULL },
  { "Texture", DT_APP_SET_TEXTURE, "Texture", NEAR, NULL },
  { "Clarity2012", DT_APP_SET_CLARITY, "Clarté", KEPT, _clarity },
  { "Dehaze", DT_APP_SET_HAZE, "Correction du voile", NEAR, NULL },
  { "PostCropVignetteAmount", DT_APP_SET_VIGNETTE, "Vignetage", KEPT, _vignette },
  { "GrainAmount", DT_APP_SET_GRAIN, "Grain", KEPT, _grain },
  { "Sharpness", DT_APP_SET_SHARPNESS, "Netteté", NEAR, NULL },
  { "LuminanceSmoothing", DT_APP_SET_NOISE, "Réduction du bruit", NEAR, NULL },
};

// the grading: a hue counts only with its strength, and 0 is a hue
static const struct
{
  const char *hue, *strength, *label_hue, *label_strength;
  int place;
} _grades[] =
{
  { "SplitToningShadowHue", "SplitToningShadowSaturation",
    "Étalonnage, teinte des ombres", "Étalonnage, force des ombres", 0 },
  { "ColorGradeMidtoneHue", "ColorGradeMidtoneSat",
    "Étalonnage, teinte des tons moyens", "Étalonnage, force des tons moyens", 1 },
  { "SplitToningHighlightHue", "SplitToningHighlightSaturation",
    "Étalonnage, teinte des lumières", "Étalonnage, force des lumières", 2 },
};

static const char *const _colors[DT_APP_MIX_COLORS] =
  { "Red", "Orange", "Yellow", "Green", "Aqua", "Blue", "Purple", "Magenta" };
static const char *const _color_labels[DT_APP_MIX_COLORS] =
  { "Rouges", "Oranges", "Jaunes", "Verts", "Turquoises", "Bleus", "Violets", "Magentas" };
static const struct
{
  const char *prefix, *label;
  int first;
} _mixes[] =
{
  { "HueAdjustment", "teinte", DT_APP_SET_MIX_HUE },
  { "SaturationAdjustment", "saturation", DT_APP_SET_MIX_SATURATION },
  { "LuminanceAdjustment", "luminosité", DT_APP_SET_MIX_LIGHT },
};

/* ---- what has no slider ---- */

// a value that changes nothing is not always 0
static const struct
{
  const char *name;
  double usual;
} _usual[] =
{
  { "ColorGradeBlending", 50 },
  { "ColorNoiseReduction", 25 },
  { "ColorNoiseReductionDetail", 50 },
  { "ColorNoiseReductionSmoothness", 50 },
  { "CurveRefineSaturation", 100 },
  { "DefringeGreenHueHi", 60 },
  { "DefringeGreenHueLo", 40 },
  { "DefringePurpleHueHi", 70 },
  { "DefringePurpleHueLo", 30 },
  { "GrainFrequency", 50 },
  { "GrainSize", 25 },
  { "HDRMaxValue", 4 },
  { "LensProfileChromaticAberrationScale", 100 },
  { "LensProfileDistortionScale", 100 },
  { "LensProfileVignettingScale", 100 },
  { "LuminanceNoiseReductionDetail", 50 },
  { "PerspectiveScale", 100 },
  { "PostCropVignetteFeather", 50 },
  { "PostCropVignetteMidpoint", 50 },
  { "PostCropVignetteStyle", 1 },
  { "SharpenDetail", 25 },
  { "SharpenRadius", 1 },
  { "VignetteMidpoint", 50 },
};

// names that say who made the file, for whom, and what it may be used for
static const char *const _words[] =
{
  "AlreadyApplied", "AutoToneDigest", "AutoToneDigestNoSat", "AutoWhiteVersion",
  "CameraModelRestriction", "CameraProfileDigest", "Cluster", "CompatibleVersion", "ContactInfo", "Copyright", "Description",
  "Group", "HasCrop", "HasSettings", "Name", "OverrideLookVignette", "PresetType",
  "ProcessVersion", "RawFileName", "RequiresRGBTables", "ShortName", "SortName", "ToneCurveName",
  "ToneCurveName2012", "UUID", "UprightTransformCount", "UprightVersion", "Version",
  "WhatsNewVersion", "orientation",
};
static const char *const _word_starts[] = { "Supports", "Enable", "LensProfileDigest",
                                            "LensProfileFilename", "LensProfileName",
                                            "LensProfileSetup", "LensProfileIsEmbedded",
                                            "LensProfileMatchKey", "UprightGuided",
                                            "UprightCenter", "UprightFocal", "UprightPreview",
                                            "UprightDependent", "UprightFourSegments",
                                            "UprightTransform_" };

// used by _translate_curves()
static const char *const _splits[][2] = { { "ParametricShadowSplit", "25" },
                                          { "ParametricMidtoneSplit", "50" },
                                          { "ParametricHighlightSplit", "75" } };
static const char *const _parametrics[][2] =
{
  { "ParametricShadows", "Courbe, ombres" },
  { "ParametricDarks", "Courbe, tons foncés" },
  { "ParametricLights", "Courbe, tons clairs" },
  { "ParametricHighlights", "Courbe, hautes lumières" },
};

// names a person can read, where the one of the file is not
static const struct
{
  const char *start, *label, *why;
} _known[] =
{
  { "CameraProfile", "Profil d’appareil", ADOBE },
  { "Look", "Profil", ADOBE },
  { "RGBTable", "Profil, table de couleurs", ADOBE },
  { "LensBlur", "Flou d’arrière-plan", NOTHING },
  { "DepthBasedCorrections", "Masque de profondeur", MASK },
  { "DepthMapInfo", "Flou d’arrière-plan, carte de profondeur", NOTHING },
  { "MaskGroupBasedCorrections", "Masques", MASK },
  { "GradientBasedCorrections", "Dégradés linéaires", MASK },
  { "CircularGradientBasedCorrections", "Dégradés radiaux", MASK },
  { "PaintBasedCorrections", "Pinceaux", MASK },
  { "PointColors", "Couleur ponctuelle", NOTHING },
  { "GrayMixer", "Mélangeur noir et blanc", NOTHING },
  { "ColorGradeGlobal", "Étalonnage global", NOTHING },
  { "ColorGradeBlending", "Étalonnage, fusion", NOTHING },
  { "ColorGradeShadowLum", "Étalonnage, luminosité des ombres", NOTHING },
  { "ColorGradeMidtoneLum", "Étalonnage, luminosité des tons moyens", NOTHING },
  { "ColorGradeHighlightLum", "Étalonnage, luminosité des lumières", NOTHING },
  { "SplitToningBalance", "Étalonnage, balance", NOTHING },
  { "ColorNoiseReduction", "Réduction du bruit de couleur", NOTHING },
  { "LuminanceNoiseReduction", "Réduction du bruit, options", NOTHING },
  { "GrainSize", "Grain, taille", NOTHING },
  { "GrainFrequency", "Grain, cassure", NOTHING },
  { "SharpenRadius", "Netteté, rayon", NOTHING },
  { "SharpenDetail", "Netteté, détail", NOTHING },
  { "SharpenEdgeMasking", "Netteté, masquage", NOTHING },
  { "PostCropVignette", "Vignetage, options", NOTHING },
  { "VignetteAmount", "Vignetage de l’objectif", NOTHING },
  { "VignetteMidpoint", "Vignetage de l’objectif, milieu", NOTHING },
  { "LensManualDistortion", "Distorsion à la main", NOTHING },
  { "LensProfile", "Correction de l’objectif, réglage fin", NOTHING },
  { "Defringe", "Franges, réglage fin", NOTHING },
  { "ChromaticAberration", "Franges, ancien réglage", NOTHING },
  { "ShadowTint", "Étalonnage de l’appareil, ombres", NOTHING },
  { "RedHue", "Étalonnage de l’appareil, rouge", NOTHING },
  { "RedSaturation", "Étalonnage de l’appareil, rouge", NOTHING },
  { "GreenHue", "Étalonnage de l’appareil, vert", NOTHING },
  { "GreenSaturation", "Étalonnage de l’appareil, vert", NOTHING },
  { "BlueHue", "Étalonnage de l’appareil, bleu", NOTHING },
  { "BlueSaturation", "Étalonnage de l’appareil, bleu", NOTHING },
  { "HDR", "HDR", NOTHING },
  { "SDR", "HDR, version SDR", NOTHING },
  { "AutoTone", "Réglage automatique de Lightroom", "Calculé par Lightroom, photo par photo" },
  { "Auto", "Réglage automatique de Lightroom", "Calculé par Lightroom, photo par photo" },
};

static const char *const _frame[] = { "Crop", "Perspective", "Upright", "HasCrop" };
static const char *const _retouch[] = { "Retouch", "RedEye", "RemoveSpots" };

static gboolean _starts(const char *name,
                        const char *const *starts,
                        const int count)
{
  for(int i = 0; i < count; i++)
    if(g_str_has_prefix(name, starts[i])) return TRUE;
  return FALSE;
}

static gboolean _is_word(const char *name)
{
  for(int i = 0; i < G_N_ELEMENTS(_words); i++)
    if(!strcmp(name, _words[i])) return TRUE;
  return _starts(name, _word_starts, G_N_ELEMENTS(_word_starts));
}

static gboolean _changes_nothing(const dt_app_lr_entry_t *entry)
{
  if(!entry->value[0] || !g_ascii_strcasecmp(entry->value, "false")) return TRUE;
  double v;
  if(!_as_number(entry->value, &v)) return FALSE;
  for(int i = 0; i < G_N_ELEMENTS(_usual); i++)
    if(!strcmp(entry->name, _usual[i].name)) return v == _usual[i].usual;
  return v == 0.0;
}

/* ---- white balance ---- */

static gboolean _is_balance(const char *name)
{
  return !strcmp(name, "Temperature") || !strcmp(name, "Tint") || !strcmp(name, "WhiteBalance")
         || !strcmp(name, "IncrementalTemperature") || !strcmp(name, "IncrementalTint")
         || !strcmp(name, "ColorTemperature");
}

static void _translate_balance(const dt_app_lr_file_t *file,
                               dt_app_translation_t *t,
                               const dt_app_lr_entry_t *entry)
{
  static const struct
  {
    const char *name;
    double kelvin, tint;
  } lights[] = { // those Lightroom shows for its own choices
    { "Daylight", 5500, 10 }, { "Cloudy", 6500, 10 }, { "Shade", 7500, 10 },
    { "Tungsten", 2850, 0 }, { "Fluorescent", 3800, 21 }, { "Flash", 5500, 0 },
  };
  const char *name = entry->name;
  const dt_app_lr_entry_t *choice = dt_app_lr_entry(file, "WhiteBalance");
  const gboolean as_shot = choice && !strcmp(choice->value, "As Shot");
  const gboolean automatic = choice && !strcmp(choice->value, "Auto");
  const gboolean absolute = dt_app_lr_entry(file, "Temperature") != NULL;

  if(!strcmp(name, "WhiteBalance"))
  {
    if(automatic)
      dt_app_translation_say(t, "Balance des blancs", "Auto", DT_APP_VERDICT_LEFT,
           "Calculé par Lightroom, photo par photo");
    else if(!as_shot && !absolute)
      for(int i = 0; i < G_N_ELEMENTS(lights); i++)
      {
        if(strcmp(entry->value, lights[i].name)) continue;
        _set(t, DT_APP_SET_TEMPERATURE, lights[i].kelvin);
        _set(t, DT_APP_SET_TINT, lights[i].tint);
        dt_app_translation_say(t, "Balance des blancs", entry->value, NEAR, OTHER);
        return;
      }
    if(!automatic) g_ptr_array_add(t->words, g_strdup(name));
    return;
  }

  const gboolean kelvin = strstr(name, "Temperature") != NULL;
  const char *label = kelvin ? "Température" : "Teinte";
  double v;
  if(!_as_number(entry->value, &v))
    dt_app_translation_say(t, label, entry->value, DT_APP_VERDICT_LEFT, "Valeur illisible");
  else if(as_shot || automatic)
    dt_app_translation_say(t, label, entry->value, DT_APP_VERDICT_LEFT,
         as_shot ? "« Telle quelle » dans Lightroom : celle de la photo est gardée"
                 : "Calculé par Lightroom, photo par photo");
  else if(!strcmp(name, "Temperature"))
  {
    if(!v) t->zero++;
    else if(_set(t, DT_APP_SET_TEMPERATURE, v))
      dt_app_translation_say(t, label, entry->value, NEAR, "Au-delà de notre curseur, mis au bout");
    else
      dt_app_translation_say(t, label, entry->value, KEPT, SAME);
  }
  else if(!v) t->zero++;
  else if(g_str_has_prefix(name, "Incremental") && absolute)
    // Lightroom keeps it for JPEG files beside the one for raws
    g_ptr_array_add(t->words, g_strdup(name));
  else if(kelvin)
  {
    t->has[DT_APP_SET_TEMPERATURE] = t->relative = TRUE;
    t->s.v[DT_APP_SET_TEMPERATURE] = CLAMP(v, -100.0, 100.0);
    dt_app_translation_say(t, label, entry->value, NEAR, "Comptée à partir de celle de la photo, rendu à comparer");
  }
  else if(_set(t, DT_APP_SET_TINT, v))
    dt_app_translation_say(t, label, entry->value, NEAR, "Au-delà de notre curseur, mise au bout");
  else
    dt_app_translation_say(t, label, entry->value, KEPT, SAME);
}

/* ---- before the process of 2012 ---- */

// their sliders do not start at zero: 25 for the contrast, 50 for the
// brightness, 5 for the blacks (that go the other way). What they add to these
// goes on ours. Lightroom writes them too beside the ones of 2012: they are
// then a copy for old versions, and only words
static gboolean _old_process(const dt_app_lr_file_t *file,
                             dt_app_translation_t *t,
                             const dt_app_lr_entry_t *entry)
{
  static const struct
  {
    const char *name, *newer, *label;
    dt_app_setting_t setting;
    double usual, scale;
  } olds[] = {
    { "Exposure", "Exposure2012", "Exposition", DT_APP_SET_EXPOSURE, 0, 1 },
    { "Brightness", "Exposure2012", "Luminosité (ajoutée à l’exposition)", DT_APP_SET_EXPOSURE,
      50, 0.01 },
    { "Contrast", "Contrast2012", "Contraste", DT_APP_SET_CONTRAST, 25, 1 },
    { "HighlightRecovery", "Highlights2012", "Récupération (hautes lumières)",
      DT_APP_SET_HIGHLIGHTS, 0, -1 },
    { "FillLight", "Shadows2012", "Lumière d’appoint (ombres)", DT_APP_SET_SHADOWS, 0, 1 },
    { "Shadows", "Blacks2012", "Noirs", DT_APP_SET_BLACKS, 5, -1 },
    { "Clarity", "Clarity2012", "Clarté", DT_APP_SET_CLARITY, 0, 1 },
  };
  for(int i = 0; i < G_N_ELEMENTS(olds); i++)
  {
    if(strcmp(entry->name, olds[i].name)) continue;
    static const char *const newer[] = { "Exposure2012", "Contrast2012", "Highlights2012",
                                         "Shadows2012", "Whites2012", "Blacks2012",
                                         "Clarity2012" };
    gboolean of_2012 = FALSE;
    for(int k = 0; k < G_N_ELEMENTS(newer); k++)
      of_2012 |= dt_app_lr_entry(file, newer[k]) != NULL;
    double v;
    if(of_2012)
      g_ptr_array_add(t->words, g_strdup(entry->name));
    else if(!_as_number(entry->value, &v))
      dt_app_translation_say(t, olds[i].label, entry->value, DT_APP_VERDICT_LEFT, "Valeur illisible");
    else if(v == olds[i].usual)
      t->zero++;
    else
    {
      double ours = olds[i].scale * (v - olds[i].usual);
      if(olds[i].setting == DT_APP_SET_CLARITY) ours = _clarity(ours);
      if(t->has[olds[i].setting]) ours += t->s.v[olds[i].setting];
      _set(t, olds[i].setting, ours);
      dt_app_translation_say(t, olds[i].label, entry->value, NEAR, "Ancienne version de Lightroom, rendu à comparer");
    }
    return TRUE;
  }
  return FALSE;
}

/* ---- all of it ---- */

static gboolean _translate_slider(dt_app_translation_t *t,
                                  const dt_app_lr_entry_t *entry)
{
  _slider_t slider = { 0 };
  char *label = NULL;
  for(int i = 0; i < G_N_ELEMENTS(_sliders); i++)
    if(!strcmp(entry->name, _sliders[i].name))
    {
      slider = _sliders[i];
      label = g_strdup(slider.label);
    }
  for(int i = 0; i < G_N_ELEMENTS(_mixes) && !label; i++)
    for(int c = 0; c < DT_APP_MIX_COLORS && !label; c++)
      if(g_str_has_prefix(entry->name, _mixes[i].prefix)
         && !strcmp(entry->name + strlen(_mixes[i].prefix), _colors[c]))
      {
        slider = (_slider_t){ entry->name, _mixes[i].first + c, NULL, KEPT, NULL };
        label = g_strdup_printf("%s, %s", _color_labels[c], _mixes[i].label);
      }
  if(!label) return FALSE;
  double v;
  if(entry->structure || !_as_number(entry->value, &v))
    dt_app_translation_say(t, label, entry->value, DT_APP_VERDICT_LEFT, "Valeur illisible");
  else if(v == 0.0)
    t->zero++;
  else
  {
    const gboolean held = _set(t, slider.setting, slider.scale ? slider.scale(v) : v);
    dt_app_translation_say(t, label, entry->value, held ? NEAR : slider.verdict,
         held ? "Au-delà de notre curseur, mis au bout"
              : slider.verdict == KEPT ? SAME : OTHER);
  }
  g_free(label);
  return TRUE;
}

static gboolean _translate_grade(const dt_app_lr_file_t *file,
                                 dt_app_translation_t *t,
                                 const dt_app_lr_entry_t *entry)
{
  for(int i = 0; i < G_N_ELEMENTS(_grades); i++)
  {
    const gboolean hue = !strcmp(entry->name, _grades[i].hue);
    if(!hue && strcmp(entry->name, _grades[i].strength)) continue;
    double v;
    const char *label = hue ? _grades[i].label_hue : _grades[i].label_strength;
    if(entry->structure || !_as_number(entry->value, &v))
      dt_app_translation_say(t, label, entry->value, DT_APP_VERDICT_LEFT, "Valeur illisible");
    else if(!_entry_number(file, _grades[i].strength, 0.0))
      t->zero++;
    else
    {
      const gboolean held = _set(t, (hue ? DT_APP_SET_GRADE_HUE : DT_APP_SET_GRADE_STRENGTH)
                                    + _grades[i].place, v);
      // a strength without its hue is red, as in Lightroom
      if(!hue && !dt_app_lr_entry(file, _grades[i].hue))
        _set(t, DT_APP_SET_GRADE_HUE + _grades[i].place, 0.0);
      dt_app_translation_say(t, label, entry->value, NEAR, held ? "Au-delà de notre curseur, mis au bout" : OTHER);
    }
    return TRUE;
  }
  return FALSE;
}

static gboolean _translate_choice(dt_app_translation_t *t,
                                  const dt_app_lr_entry_t *entry)
{
  static const struct
  {
    const char *name, *label;
    dt_app_setting_t setting;
    dt_app_verdict_t verdict;
    const char *why;
  } choices[] = {
    { "ConvertToGrayscale", "Noir et blanc", DT_APP_SET_BW, NEAR, OTHER },
    { "LensProfileEnable", "Correction de l’objectif", DT_APP_SET_LENS, NEAR,
      "Profil de darktable à la place de celui d’Adobe" },
    { "AutoLateralCA", "Franges colorées", DT_APP_SET_FRINGES, NEAR, OTHER },
  };
  for(int i = 0; i < G_N_ELEMENTS(choices); i++)
  {
    if(strcmp(entry->name, choices[i].name)) continue;
    if(_changes_nothing(entry)) t->zero++;
    else
    {
      _set(t, choices[i].setting, 1.0);
      dt_app_translation_say(t, choices[i].label, "Oui", choices[i].verdict, choices[i].why);
    }
    return TRUE;
  }
  return FALSE;
}

static gboolean _translate_parametric(const dt_app_lr_file_t *file,
                                      dt_app_translation_t *t,
                                      const dt_app_lr_entry_t *entry)
{
  for(int i = 0; i < G_N_ELEMENTS(_splits); i++)
    if(!strcmp(entry->name, _splits[i][0]))
    {
      gboolean used = FALSE;
      for(int k = 0; k < G_N_ELEMENTS(_parametrics); k++)
        used |= _entry_number(file, _parametrics[k][0], 0.0) != 0.0;
      if(!used || !strcmp(entry->value, _splits[i][1])) t->zero++;
      else dt_app_translation_say(t, "Courbe, limite entre deux zones", entry->value, NEAR, "Mis dans la courbe");
      return TRUE;
    }
  for(int i = 0; i < G_N_ELEMENTS(_parametrics); i++)
    if(!strcmp(entry->name, _parametrics[i][0]))
    {
      if(_changes_nothing(entry)) t->zero++;
      else dt_app_translation_say(t, _parametrics[i][1], entry->value, NEAR, "Mis dans la courbe");
      return TRUE;
    }
  return FALSE;
}

static void _translate_rest(dt_app_translation_t *t,
                            const dt_app_lr_entry_t *entry,
                            const gboolean photo)
{
  const char *name = entry->name;
  if(_is_word(name))
  {
    g_ptr_array_add(t->words, g_strdup(name));
    return;
  }
  const gboolean nothing = _changes_nothing(entry);
  if(_starts(name, _frame, G_N_ELEMENTS(_frame)))
  {
    // four sides and an angle: one line of the report is enough for a photo
    if(nothing || (photo && g_str_has_prefix(name, "Crop"))) t->zero += nothing;
    else
      dt_app_translation_say(t, g_str_has_prefix(name, "Crop") ? "Cadre" : "Géométrie", entry->value,
           DT_APP_VERDICT_LEFT,
           photo ? NOTHING : "Un préréglage ne touche pas au cadre");
    return;
  }
  if(nothing)
  {
    t->zero++;
    return;
  }
  if(_starts(name, _retouch, G_N_ELEMENTS(_retouch)))
  {
    if(!photo)
      dt_app_translation_say(t, "Retouche", entry->value, DT_APP_VERDICT_LEFT,
           "Un préréglage ne touche pas à la retouche");
    return;
  }
  for(int i = 0; i < G_N_ELEMENTS(_known); i++)
    if(g_str_has_prefix(name, _known[i].start))
    {
      dt_app_translation_say(t, _known[i].label, entry->value, DT_APP_VERDICT_LEFT, _known[i].why);
      return;
    }
  dt_app_translation_say(t, name, entry->value, DT_APP_VERDICT_LEFT, NOTHING);
}

// the switches of the panels of Lightroom. Those of the masks and the retouch
// too: what is off is not missing here
static const struct
{
  const char *name, *label;
  const char *starts[9];
} _sections[] =
{
  { "EnableToneCurve", "Courbe", { "Parametric" } },
  { "EnableColorAdjustments", "Mélangeur de couleurs",
    { "HueAdjustment", "SaturationAdjustment", "LuminanceAdjustment", "PointColors" } },
  { "EnableGrayscaleMix", "Mélangeur noir et blanc", { "GrayMixer" } },
  { "EnableSplitToning", "Étalonnage", { "SplitToning", "ColorGrade" } },
  { "EnableDetail", "Détail",
    { "Sharp", "LuminanceSmoothing", "LuminanceNoise", "ColorNoiseReduction" } },
  { "EnableLensCorrections", "Correction de l’objectif",
    { "LensProfile", "LensManual", "AutoLateralCA", "Defringe", "ChromaticAberration", "Vignette" } },
  { "EnableTransform", "Géométrie", { "Perspective", "Upright" } },
  { "EnableEffects", "Effets", { "PostCropVignette", "Grain" } },
  { "EnableCalibration", "Étalonnage de l’appareil",
    { "ShadowTint", "RedHue", "RedSaturation", "GreenHue", "GreenSaturation", "BlueHue",
      "BlueSaturation" } },
  { "EnableMaskGroupBasedCorrections", "Masques", { "MaskGroupBasedCorrections" } },
  { "EnableGradientBasedCorrections", "Dégradés linéaires", { "GradientBasedCorrections" } },
  { "EnableCircularGradientBasedCorrections", "Dégradés radiaux",
    { "CircularGradientBasedCorrections" } },
  { "EnablePaintBasedCorrections", "Pinceaux", { "PaintBasedCorrections" } },
  { "EnableRetouch", "Retouche", { "Retouch" } },
  { "EnableRedEye", "Yeux rouges", { "RedEye" } },
};

#define SECTION_CURVE 0

gboolean dt_app_lr_is_off(const dt_app_lr_file_t *file,
                          const char *section)
{
  const dt_app_lr_entry_t *entry = dt_app_lr_entry(file, section);
  double v;
  return entry && (!g_ascii_strcasecmp(entry->value, "false")
                   || (_as_number(entry->value, &v) && v == 0.0));
}

static int _section_of(const char *name)
{
  for(int i = 0; i < G_N_ELEMENTS(_sections); i++)
    for(int k = 0; k < G_N_ELEMENTS(_sections[i].starts) && _sections[i].starts[k]; k++)
      if(g_str_has_prefix(name, _sections[i].starts[k])) return i;
  return -1;
}

// TRUE if the entry is one of a section that is off, or its switch
static gboolean _translate_off(const dt_app_lr_file_t *file,
                               dt_app_translation_t *t,
                               const dt_app_lr_entry_t *entry)
{
  const int own = _section_of(entry->name);
  if(own >= 0 && dt_app_lr_is_off(file, _sections[own].name))
  {
    t->zero++;
    return TRUE;
  }
  for(int i = 0; i < G_N_ELEMENTS(_sections); i++)
  {
    if(strcmp(entry->name, _sections[i].name) || !dt_app_lr_is_off(file, entry->name)) continue;
    gboolean used = FALSE;
    for(guint k = 0; k < file->entries->len; k++)
    {
      const dt_app_lr_entry_t *other = g_ptr_array_index(file->entries, k);
      used |= _section_of(other->name) == i && !_changes_nothing(other);
    }
    for(int k = 0; k < DT_APP_CURVES && i == SECTION_CURVE; k++) used |= file->curve[k] != NULL;
    if(!used) return FALSE;
    dt_app_translation_say(t, _sections[i].label, "Section éteinte", DT_APP_VERDICT_KEPT,
                           "Sans effet dans Lightroom, ici non plus");
    return TRUE;
  }
  return FALSE;
}

dt_app_translation_t *dt_app_lr_translate(const dt_app_lr_file_t *file,
                                          const gboolean photo)
{
  dt_app_translation_t *t = dt_app_translation_new();
  for(guint i = 0; i < file->entries->len; i++)
  {
    const dt_app_lr_entry_t *entry = g_ptr_array_index(file->entries, i);
    if(_translate_off(file, t, entry)) continue;
    if(_is_balance(entry->name))
      _translate_balance(file, t, entry);
    else if(!_translate_slider(t, entry) && !_translate_grade(file, t, entry)
            && !_translate_choice(t, entry) && !_translate_parametric(file, t, entry)
            && !_old_process(file, t, entry))
      _translate_rest(t, entry, photo);
  }
  if(!dt_app_lr_is_off(file, _sections[SECTION_CURVE].name))
    _translate_curves(file, t);
  else
    for(int i = 0; i < DT_APP_CURVES; i++) t->zero += file->curve[i] != NULL;
  return t;
}

guint32 dt_app_translation_parts(const dt_app_translation_t *t)
{
  guint32 parts = 0;
  for(int i = 0; i < DT_APP_SETTINGS; i++)
    if(t->has[i]) parts |= 1u << dt_app_setting_part(i);
  for(int i = 0; i < DT_APP_CURVES; i++)
    if(t->has_curve[i]) parts |= 1u << dt_app_curve_part(i);
  return parts;
}

/* ---- the intensity ---- */

static void _mix_curve(const dt_app_curve_t *from,
                       const dt_app_curve_t *to,
                       const double k,
                       dt_app_curve_t *c)
{
  if(k == 1.0)
  {
    *c = *to;
    return;
  }
  // the points of the preset if they are enough to draw the other one too
  if(dt_app_curve_is_straight(from)) *c = *to;
  else _spread(c);
  for(int i = 0; i < c->count; i++)
  {
    const float a = dt_app_curve_value(from, c->x[i]), b = dt_app_curve_value(to, c->x[i]);
    c->y[i] = CLAMP(a + k * (b - a), 0.0f, 1.0f);
  }
}

void dt_app_translation_mix(const dt_app_translation_t *t,
                            const double amount,
                            const dt_app_settings_t *base,
                            const dt_app_camera_t *camera,
                            dt_app_settings_t *s)
{
  const double k = CLAMP(amount, 0.0, 200.0) / 100.0;
  *s = *base;
  if(k == 0.0) return;
  for(int i = 0; i < DT_APP_SETTINGS; i++)
  {
    if(!t->has[i]) continue;
    const dt_app_setting_info_t *info = dt_app_setting_info(i);
    double to = t->s.v[i];
    if(i == DT_APP_SET_TEMPERATURE && t->relative)
      to = round(1e6 / fmax(1e6 / camera->shown - to / 100.0 * FULL_MIRED, 1.0) / info->step)
           * info->step;
    const gboolean whole = i == DT_APP_SET_PROFILE || i == DT_APP_SET_BW || i == DT_APP_SET_LENS
      || i == DT_APP_SET_FRINGES
      || (i >= DT_APP_SET_GRADE_HUE && i < DT_APP_SET_GRADE_HUE + 3);
    // not in the steps of the slider only for what the preset or the photo has
    if(!whole && k != 1.0)
      to = round((base->v[i] + (to - base->v[i]) * k) / info->step) * info->step;
    s->v[i] = CLAMP(to, info->min, info->max);
  }
  for(int i = 0; i < DT_APP_CURVES; i++)
    if(t->has_curve[i]) _mix_curve(&base->curve[i], &t->s.curve[i], k, &s->curve[i]);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
