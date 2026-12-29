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

#include "gui/app/reglages/negatif_calc.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* negadoctor, per channel, with D = log10(Dmin / scan) the density above the
   bare film:
     print = (exposure * (1 + black - 10^(foot - slope * D))) ^ gamma
   then the highlights above soft_clip are rolled off. foot is
   wb_high * offset * wb_low and slope is wb_high / D_max. */

// the print the automatic conversion aims for: darktable's own defaults
#define EXPOSURE 0.9245
#define BLACK 0.0755
#define GAMMA 4.0
#define SOFT_CLIP 0.75

#define MID_GRAY 0.18
#define FLOOR 2.3283064365386963e-10 // negadoctor's own

// how far the sliders go at 100
#define CONTRAST_GAMMA 1.5
#define BLACKS_STEP 0.10
#define HIGHLIGHTS_UP 0.23
#define HIGHLIGHTS_DOWN 0.60
#define WARMTH 0.20
#define TINT 0.07

#define LONG_SIDE 320
#define PERCENT 100

static double _clamp(const double x, const double lo, const double hi)
{
  return x < lo ? lo : x > hi ? hi : x;
}

/* ---- sliders and parameters --------------------------------------------- */

// what temperature and tint do to the slopes; their product is 1
static void _balance(const double temperature, const double tint, double f[3])
{
  f[0] = exp(WARMTH * temperature / 100.0 + TINT * tint / 100.0);
  f[1] = exp(-2.0 * TINT * tint / 100.0);
  f[2] = exp(-WARMTH * temperature / 100.0 + TINT * tint / 100.0);
}

static double _slider_max(const int k)
{
  return k == DT_APP_NEGATIVE_EXPOSURE ? DT_APP_NEGATIVE_EXPOSURE_MAX : 100.0;
}

// the exposure that leaves middle gray and white where they are when the
// contrast and the black move
static double _exposure_of(const double gamma, const double black)
{
  return EXPOSURE * pow(MID_GRAY, 1.0 / gamma - 1.0 / GAMMA) * (1.0 + BLACK) / (1.0 + black);
}

void dt_app_negative_encode(const dt_app_negative_t *n, dt_app_negative_params_t *p)
{
  memset(p, 0, sizeof(*p));
  double v[DT_APP_NEGATIVE_SLIDERS];
  for(int k = 0; k < DT_APP_NEGATIVE_SLIDERS; k++)
    v[k] = _clamp(n->v[k], -_slider_max(k), _slider_max(k));
  if(!n->film.color) v[DT_APP_NEGATIVE_TEMPERATURE] = v[DT_APP_NEGATIVE_TINT] = 0.0;

  p->film_stock = n->film.color ? 1 : 0;
  p->gamma = GAMMA * pow(CONTRAST_GAMMA, v[DT_APP_NEGATIVE_CONTRAST] / 100.0);
  p->black = BLACK + BLACKS_STEP * v[DT_APP_NEGATIVE_BLACKS] / 100.0;
  const double h = v[DT_APP_NEGATIVE_HIGHLIGHTS] / 100.0;
  p->soft_clip = SOFT_CLIP + h * (h > 0.0 ? HIGHLIGHTS_UP : HIGHLIGHTS_DOWN);
  p->exposure =
    _exposure_of(p->gamma, p->black) * exp2(v[DT_APP_NEGATIVE_EXPOSURE] / p->gamma);

  double f[3];
  _balance(v[DT_APP_NEGATIVE_TEMPERATURE], v[DT_APP_NEGATIVE_TINT], f);
  const double mean = cbrt((double)n->film.slope[0] * n->film.slope[1] * n->film.slope[2]);
  p->D_max = mean > 0.0 ? 1.0 / mean : 1.0;
  double bias[3], most = 0.0;
  for(int c = 0; c < 3; c++)
  {
    p->Dmin[c] = n->film.base[c];
    p->wb_high[c] = n->film.slope[c] * p->D_max * f[c];
    double foot = n->film.foot[c];
    // for a gray film negadoctor reads all channels from the base of the
    // first one: what this shifts is given back here
    if(!n->film.color)
      foot += n->film.slope[c] * f[c]
              * log10(MAX(n->film.base[0], FLOOR) / MAX(n->film.base[c], FLOOR));
    bias[c] = p->wb_high[c] != 0.0f ? foot / p->wb_high[c] : 0.0;
    if(fabs(bias[c]) > fabs(most)) most = bias[c];
  }
  p->offset = most;
  for(int c = 0; c < 3; c++) p->wb_low[c] = most != 0.0 ? bias[c] / most : 1.0;
  // never zero, negadoctor divides by the first one
  p->Dmin[3] = 1.0f + (float)n->muted;
  p->wb_high[3] = 1.0 + v[DT_APP_NEGATIVE_TEMPERATURE] / 200.0;
  p->wb_low[3] = 1.0 + v[DT_APP_NEGATIVE_TINT] / 200.0;
}

// a slider stored as 0.5 to 1.5; anything else was not written here
static double _stored(const float x)
{
  return x >= 0.5f && x <= 1.5f ? 200.0 * (x - 1.0) : 0.0;
}

gboolean dt_app_negative_decode(const dt_app_negative_params_t *p, dt_app_negative_t *n)
{
  memset(n, 0, sizeof(*n));
  const double gamma = CLAMP(p->gamma, 1.0, 8.0);
  n->film.color = p->film_stock != 0;
  double *v = n->v;
  v[DT_APP_NEGATIVE_CONTRAST] = 100.0 * log(gamma / GAMMA) / log(CONTRAST_GAMMA);
  v[DT_APP_NEGATIVE_BLACKS] = 100.0 * (p->black - BLACK) / BLACKS_STEP;
  const double h = p->soft_clip - SOFT_CLIP;
  v[DT_APP_NEGATIVE_HIGHLIGHTS] = 100.0 * h / (h > 0.0 ? HIGHLIGHTS_UP : HIGHLIGHTS_DOWN);
  v[DT_APP_NEGATIVE_EXPOSURE] =
    gamma * log2(MAX(p->exposure, 1e-3) / _exposure_of(gamma, MAX(p->black, -0.9)));
  v[DT_APP_NEGATIVE_TEMPERATURE] = _stored(p->wb_high[3]);
  v[DT_APP_NEGATIVE_TINT] = _stored(p->wb_low[3]);
  for(int k = 0; k < DT_APP_NEGATIVE_SLIDERS; k++)
  {
    // floats do not hold the steps of the sliders exactly
    v[k] = _clamp(round(v[k] * 100.0) / 100.0, -_slider_max(k), _slider_max(k));
    // and no -0
    v[k] = isfinite(v[k]) && v[k] != 0.0 ? v[k] : 0.0;
  }
  const float muted = p->Dmin[3] - 1.0f;
  if(muted > 0.0f && muted < 16.0f && muted == floorf(muted)) n->muted = (int)muted;

  double f[3];
  _balance(v[DT_APP_NEGATIVE_TEMPERATURE], v[DT_APP_NEGATIVE_TINT], f);
  for(int c = 0; c < 3; c++)
  {
    const double slope = p->D_max != 0.0f ? p->wb_high[c] / p->D_max : 0.0;
    n->film.base[c] = p->Dmin[c];
    n->film.slope[c] = slope / f[c];
    n->film.foot[c] = (double)p->wb_high[c] * p->offset * p->wb_low[c];
    if(!n->film.color)
      n->film.foot[c] -= slope * log10(MAX(p->Dmin[0], FLOOR) / MAX(p->Dmin[c], FLOOR));
  }

  dt_app_negative_params_t q;
  dt_app_negative_encode(n, &q);
  return fabsf(q.gamma - p->gamma) < 2e-3f * q.gamma
         && fabsf(q.black - p->black) < 2e-4f
         && fabsf(q.soft_clip - p->soft_clip) < 2e-3f
         && fabsf(q.exposure - p->exposure) < 3e-3f * q.exposure;
}

void dt_app_negative_print(const dt_app_negative_params_t *p, const float in[3], float out[3])
{
  for(int c = 0; c < 3; c++)
  {
    const double base = p->film_stock ? p->Dmin[c] : p->Dmin[0];
    const double density = log10(base / MAX(in[c], FLOOR));
    const double foot = (double)p->wb_high[c] * p->offset * p->wb_low[c];
    const double paper =
      p->exposure * (1.0 + p->black - pow(10.0, foot - p->wb_high[c] / p->D_max * density));
    const double print = pow(MAX(paper, 0.0), p->gamma);
    const double room = 1.0 - p->soft_clip;
    out[c] = print > p->soft_clip
      ? p->soft_clip + (1.0 - exp(-(print - p->soft_clip) / room)) * room : print;
  }
}

gboolean dt_app_negative_gray(const dt_app_negative_t *n,
                              const float in[3],
                              double *temperature,
                              double *tint)
{
  // the slopes that give the three channels the same paper
  double want[3], foot = 0.0;
  for(int c = 0; c < 3; c++) foot += n->film.foot[c] / 3.0;
  for(int c = 0; c < 3; c++)
  {
    const double density = log10(MAX(n->film.base[c], FLOOR) / MAX(in[c], FLOOR));
    const double slope = n->film.slope[c] * density + foot - n->film.foot[c];
    if(!isfinite(density) || density < 0.03 || slope <= 0.0) return FALSE;
    want[c] = -log(slope);
  }
  const double t = (want[0] - want[2]) / (2.0 * WARMTH);
  const double i = (0.5 * (want[0] + want[2]) - want[1]) / (3.0 * TINT);
  *temperature = _clamp(round(100.0 * t), -100.0, 100.0);
  *tint = _clamp(round(100.0 * i), -100.0, 100.0);
  return TRUE;
}

gboolean dt_app_negative_is_likely(const dt_app_negative_doubt_t doubt,
                                   const dt_app_negative_film_t *film)
{
  if(doubt == DT_APP_NEGATIVE_EMPTY || doubt == DT_APP_NEGATIVE_POSITIVE || !film->color)
    return FALSE;
  // a bare edge is not enough: the paper around a print is one too, so a film in
  // black and white cannot be told. The orange of the mask, and layers of unequal
  // contrast: a photo under a warm light has only the first
  return film->base[0] > 1.41f * film->base[1] && film->base[1] > 1.26f * film->base[2]
         && film->slope[0] > 1.15f * film->slope[2];
}

gboolean dt_app_negative_same_film(const float a[3], const float b[3])
{
  float step[3], mean = 0.0f;
  for(int c = 0; c < 3; c++)
  {
    step[c] = log10f(MAX(a[c], 1e-6f) / MAX(b[c], 1e-6f));
    mean += step[c] / 3.0f;
  }
  for(int c = 0; c < 3; c++)
    if(fabsf(step[c] - mean) > 0.04f) return FALSE;
  return fabsf(mean) > 0.02f;
}

/* ---- looking at the scan ------------------------------------------------- */

typedef struct _scan_t
{
  int w, h;
  float *d;        // 3 per pixel: log10 of what the scanner reads
  guint8 *flat;    // nothing changes around
  guint8 *outside; // the holder, or the light of the scanner without film
} _scan_t;

static int _by_value(const void *a, const void *b)
{
  const float x = *(const float *)a, y = *(const float *)b;
  return (x > y) - (x < y);
}

static float _median9(float v[9])
{
  for(int i = 1; i < 9; i++)
    for(int j = i; j > 0 && v[j - 1] > v[j]; j--)
    {
      const float t = v[j];
      v[j] = v[j - 1];
      v[j - 1] = t;
    }
  return v[4];
}

// smaller, and without the dust: a speck must not pass for a black or a white
static void _shrink(const float *rgb, const int width, const int height, _scan_t *s)
{
  const double by = MAX(1.0, (double)MAX(width, height) / LONG_SIDE);
  s->w = MAX(1, (int)(width / by));
  s->h = MAX(1, (int)(height / by));
  const size_t n = (size_t)s->w * s->h;
  float *mean = g_malloc0_n(n * 3, sizeof(float));
  s->d = g_malloc0_n(n * 3, sizeof(float));
  s->flat = g_malloc0(n);
  s->outside = g_malloc0(n);
  for(int y = 0; y < s->h; y++)
    for(int x = 0; x < s->w; x++)
    {
      const int x0 = x * by, x1 = MIN(width, MAX(x0 + 1, (int)((x + 1) * by)));
      const int y0 = y * by, y1 = MIN(height, MAX(y0 + 1, (int)((y + 1) * by)));
      double sum[3] = { 0.0 };
      int count = 0;
      for(int j = y0; j < y1; j++)
        for(int i = x0; i < x1; i++)
        {
          const float *p = rgb + 4 * ((size_t)j * width + i);
          if(!isfinite(p[0]) || !isfinite(p[1]) || !isfinite(p[2])) continue;
          for(int c = 0; c < 3; c++) sum[c] += p[c];
          count++;
        }
      for(int c = 0; c < 3; c++)
        mean[3 * ((size_t)y * s->w + x) + c] = count ? sum[c] / count : 0.0;
    }
  for(int y = 0; y < s->h; y++)
    for(int x = 0; x < s->w; x++)
      for(int c = 0; c < 3; c++)
      {
        float v[9];
        for(int k = 0; k < 9; k++)
        {
          const int i = CLAMP(x + k % 3 - 1, 0, s->w - 1);
          const int j = CLAMP(y + k / 3 - 1, 0, s->h - 1);
          v[k] = mean[3 * ((size_t)j * s->w + i) + c];
        }
        s->d[3 * ((size_t)y * s->w + x) + c] = log10f(MAX(_median9(v), 1e-6f));
      }
  g_free(mean);
  for(int y = 0; y < s->h; y++)
    for(int x = 0; x < s->w; x++)
    {
      float spread = 0.0f;
      for(int c = 0; c < 3; c++)
      {
        float lo = FLT_MAX, hi = -FLT_MAX;
        for(int k = 0; k < 9; k++)
        {
          const int i = CLAMP(x + k % 3 - 1, 0, s->w - 1);
          const int j = CLAMP(y + k / 3 - 1, 0, s->h - 1);
          const float v = s->d[3 * ((size_t)j * s->w + i) + c];
          lo = MIN(lo, v);
          hi = MAX(hi, v);
        }
        spread = MAX(spread, hi - lo);
      }
      s->flat[(size_t)y * s->w + x] = spread < 0.05f;
    }
}

static gboolean _in_frame(const _scan_t *s, const float f[4], const size_t k)
{
  const float x = (k % s->w + 0.5f) / s->w, y = (k / s->w + 0.5f) / s->h;
  return x >= f[0] && x <= f[2] && y >= f[1] && y <= f[3];
}

// the values of the picture at some hundredths, from the lightest scan to the
// darkest. Returns how many pixels it holds
static size_t _percentiles(const _scan_t *s,
                           const float frame[4],
                           const int count,
                           const double *at,
                           float (*out)[3])
{
  const size_t n = (size_t)s->w * s->h;
  float *v = g_malloc_n(n, sizeof(float));
  size_t used = 0;
  for(int c = 0; c < 3; c++)
  {
    used = 0;
    for(size_t k = 0; k < n; k++)
      if(!s->outside[k] && _in_frame(s, frame, k)) v[used++] = s->d[3 * k + c];
    if(!used) break;
    qsort(v, used, sizeof(float), _by_value);
    for(int i = 0; i < count; i++)
      out[i][c] = v[(size_t)((1.0 - at[i] / PERCENT) * (used - 1) + 0.5)];
  }
  g_free(v);
  return used;
}

// as much light as a scan can hold
static gboolean _is_burnt(const float v[3])
{
  return MIN(v[0], MIN(v[1], v[2])) > -0.0132f;
}

// the holder: much darker than the picture, and reaching the edge of the scan,
// or the white corners that a rotation adds to it
static void _find_holder(_scan_t *s, const float frame[4])
{
  const size_t n = (size_t)s->w * s->h;
  const double at = 1.0;
  float top[1][3];
  if(!_percentiles(s, frame, 1, &at, top)) return;
  size_t *todo = g_malloc_n(n, sizeof(size_t));
  size_t count = 0;
  for(size_t k = 0; k < n; k++)
  {
    const int x = k % s->w, y = k / s->w;
    if(x == 0 || y == 0 || x == s->w - 1 || y == s->h - 1) todo[count++] = k;
  }
  guint8 *seen = g_malloc0(n);
  for(size_t i = 0; i < count; i++) seen[todo[i]] = 1;
  while(count)
  {
    const size_t k = todo[--count];
    // even a very dense place of the film is no darker than the first limit;
    // a holder with some light on it is at least even
    gboolean dark = TRUE;
    for(int c = 0; c < 3; c++)
      dark = dark && s->d[3 * k + c] < top[0][c] - (s->flat[k] ? 1.5f : 2.2f);
    const gboolean burnt = !dark && _is_burnt(s->d + 3 * k);
    if(!dark && !burnt) continue;
    // what is burnt may be the film itself: it is judged later
    if(dark) s->outside[k] = 1;
    const int x = k % s->w, y = k / s->w;
    // one pixel is neither white nor black between the two
    for(int step = 1; step <= (burnt ? 2 : 1); step++)
    {
      const size_t next[4] = { k - step, k + step, k - step * s->w, k + step * s->w };
      const gboolean there[4] = { x >= step, x < s->w - step, y >= step, y < s->h - step };
      for(int i = 0; i < 4; i++)
        if(there[i] && !seen[next[i]])
        {
          seen[next[i]] = 1;
          todo[count++] = next[i];
        }
    }
  }
  g_free(seen);
  g_free(todo);
}

typedef struct _plateau_t
{
  int key[3];
  int count;
  double sum[3];
} _plateau_t;

static int _by_key(const void *a, const void *b)
{
  return memcmp(((const _plateau_t *)a)->key, ((const _plateau_t *)b)->key, 3 * sizeof(int));
}

static int _by_light(const void *a, const void *b)
{
  const _plateau_t *p = a, *q = b;
  return (q->key[0] + q->key[1] + q->key[2]) - (p->key[0] + p->key[1] + p->key[2]);
}

#define PLATEAUS 6

/* the even places brighter than the picture, or as bright as its brightest:
   the bare film, the holes and the light around the film. The brightest first */
static int _find_plateaus(const _scan_t *s, const float brightest[3], float out[PLATEAUS][3])
{
  const size_t n = (size_t)s->w * s->h;
  _plateau_t *all = g_malloc0_n(n, sizeof(_plateau_t));
  size_t count = 0;
  for(size_t k = 0; k < n; k++)
  {
    if(!s->flat[k] || s->outside[k]) continue;
    _plateau_t *p = all + count++;
    for(int c = 0; c < 3; c++)
    {
      p->key[c] = (int)lroundf(s->d[3 * k + c] / 0.04f);
      p->sum[c] = s->d[3 * k + c];
    }
    p->count = 1;
  }
  qsort(all, count, sizeof(_plateau_t), _by_key);
  size_t kept = 0;
  for(size_t i = 0; i < count; i++)
  {
    if(kept && !memcmp(all[kept - 1].key, all[i].key, sizeof(all[i].key)))
    {
      all[kept - 1].count++;
      for(int c = 0; c < 3; c++) all[kept - 1].sum[c] += all[i].sum[c];
    }
    else
      all[kept++] = all[i];
  }
  qsort(all, kept, sizeof(_plateau_t), _by_light);

  int found = 0;
  const int enough = MAX(12, (int)(0.0012 * n));
  for(size_t i = 0; i < kept && found < PLATEAUS; i++)
  {
    if(all[i].count < enough) continue;
    float v[3];
    gboolean below = FALSE, known = FALSE;
    for(int c = 0; c < 3; c++)
    {
      v[c] = all[i].sum[c] / all[i].count;
      below = below || v[c] < brightest[c] - 0.06f;
    }
    if(below) break;
    for(int j = 0; j < found && !known; j++)
      known = fabsf(v[0] - out[j][0]) < 0.09f
              && fabsf(v[1] - out[j][1]) < 0.09f
              && fabsf(v[2] - out[j][2]) < 0.09f;
    if(known) continue;
    // its real value is the middle of what is around, not of the box
    float *near = g_malloc_n(n, sizeof(float));
    for(int c = 0; c < 3; c++)
    {
      size_t m = 0;
      for(size_t k = 0; k < n; k++)
        if(s->flat[k] && !s->outside[k]
           && fabsf(s->d[3 * k] - v[0]) < 0.05f
           && fabsf(s->d[3 * k + 1] - v[1]) < 0.05f
           && fabsf(s->d[3 * k + 2] - v[2]) < 0.05f)
          near[m++] = s->d[3 * k + c];
      qsort(near, m, sizeof(float), _by_value);
      out[found][c] = m ? near[m / 2] : v[c];
    }
    g_free(near);
    found++;
  }
  g_free(all);
  return found;
}

static float _spread(const float v[3])
{
  return MAX(v[0], MAX(v[1], v[2])) - MIN(v[0], MIN(v[1], v[2]));
}

static gboolean _is_near(const _scan_t *s, const size_t k, const float v[3])
{
  return !s->outside[k]
         && fabsf(s->d[3 * k] - v[0]) < 0.05f
         && fabsf(s->d[3 * k + 1] - v[1]) < 0.05f
         && fabsf(s->d[3 * k + 2] - v[2]) < 0.05f;
}

// on how many sides of the scan the bare film runs along the border
static int _sides(const _scan_t *s, const float base[3])
{
  int sides = 0;
  for(int side = 0; side < 4; side++)
  {
    const gboolean rows = side < 2;
    const int length = rows ? s->w : s->h, deep = (rows ? s->h : s->w) / 7;
    gboolean found = FALSE;
    for(int i = 0; i < deep && !found; i++)
    {
      int hit = 0;
      for(int j = 0; j < length; j++)
      {
        const int line = side % 2 ? (rows ? s->h : s->w) - 1 - i : i;
        const size_t k = rows ? (size_t)line * s->w + j : (size_t)j * s->w + line;
        hit += _is_near(s, k, base);
      }
      found = hit > 0.6 * length;
    }
    sides += found;
  }
  return sides;
}

// on how many sides the bare film is the first thing after the holder or the
// light: that is so even on a scan that is not straight
static int _first_sides(const _scan_t *s, const float base[3])
{
  int sides = 0;
  for(int side = 0; side < 4; side++)
  {
    const gboolean rows = side < 2;
    const int length = rows ? s->w : s->h, depth = rows ? s->h : s->w;
    int hit = 0;
    for(int j = 0; j < length; j++)
      for(int i = 0, seen = 0; i < depth / 3 && seen < 4; i++)
      {
        const int line = side % 2 ? depth - 1 - i : i;
        const size_t k = rows ? (size_t)line * s->w + j : (size_t)j * s->w + line;
        // its first pixels are mixed with what is outside
        if(!s->outside[k]) seen++;
        if(!_is_near(s, k, base)) continue;
        hit++;
        break;
      }
    sides += hit > 0.7 * length;
  }
  return sides;
}

/* the bare film goes around the picture, or is a strip beside it. A shadow of the
   picture is as even and as light, but it is in the picture too, and touches
   one side of it or two */
static gboolean _is_edge(const _scan_t *s, const float base[3], const float middle[4])
{
  // too much light to tell the film from what is around it
  if(_is_burnt(base)) return FALSE;
  const int sides = _sides(s, base);
  if(sides == 4 || _first_sides(s, base) == 4) return TRUE;
  if(sides < 2) return FALSE;
  const size_t n = (size_t)s->w * s->h;
  size_t all = 0, inside = 0;
  for(size_t k = 0; k < n; k++)
    if(_is_near(s, k, base))
    {
      all++;
      inside += _in_frame(s, middle, k);
    }
  return inside < (sides == 3 ? 0.3 : 0.15) * all;
}

/* the light of the scanner seen beside the film or through its holes: it is
   burnt, or it lacks the orange of the film, or there is another plateau, the
   film, below it */
static gboolean _is_light(const _scan_t *s,
                          const float v[3],
                          const float picture[3],
                          const float *next)
{
  float above[3];
  for(int c = 0; c < 3; c++) above[c] = v[c] - picture[c];
  const float least = MIN(above[0], MIN(above[1], above[2]));
  const float most = MAX(above[0], MAX(above[1], above[2]));
  if(above[2] - above[0] > 0.15f && most > 0.12f) return TRUE;
  if(_is_burnt(v) && least > 0.05f) return TRUE;
  if(!next) return FALSE;
  float step = FLT_MAX;
  for(int c = 0; c < 3; c++) step = MIN(step, v[c] - next[c]);
  // a clear film stops a third of the light, the deepest shadow almost none; and
  // the film goes as far around the picture as the light does, a gray sky not
  if(_spread(v) < 0.06f && step > 0.15f) return _sides(s, next) >= _sides(s, v);
  return step > 0.05f && (v[2] - next[2]) - (v[0] - next[0]) > 0.1f;
}

// the light is left out, with the pixels its border bleeds on
static void _leave_light_out(_scan_t *s, const float light[3], const float film[3])
{
  const size_t n = (size_t)s->w * s->h;
  guint8 *lit = g_malloc0(n);
  for(size_t k = 0; k < n; k++)
  {
    lit[k] = 1;
    for(int c = 0; c < 3; c++)
      if(s->d[3 * k + c] <= 0.5f * (light[c] + film[c])) lit[k] = 0;
  }
  for(size_t k = 0; k < n; k++)
    if(lit[k])
      for(int j = -1; j <= 1; j++)
        for(int i = -1; i <= 1; i++)
        {
          const int x = (int)(k % s->w) + i, y = (int)(k / s->w) + j;
          if(x >= 0 && y >= 0 && x < s->w && y < s->h) s->outside[(size_t)y * s->w + x] = 1;
        }
  g_free(lit);
}

/* silver has one density for all channels, up to a factor: whatever the tint
   of the base or of the light, a gray film stays on a line */
static double _off_the_line(const _scan_t *s, const float frame[4], const float base[3])
{
  const size_t n = (size_t)s->w * s->h;
  double mean[3] = { 0.0 }, mean_all = 0.0, xx = 0.0, xy[3] = { 0.0 }, rest = 0.0;
  size_t used = 0;
  for(int pass = 0; pass < 3; pass++)
    for(size_t k = 0; k < n; k++)
    {
      if(s->outside[k] || !_in_frame(s, frame, k)) continue;
      double d[3], all = 0.0;
      for(int c = 0; c < 3; c++)
      {
        d[c] = base[c] - s->d[3 * k + c];
        all += d[c] / 3.0;
      }
      if(pass == 0)
      {
        used++;
        mean_all += all;
        for(int c = 0; c < 3; c++) mean[c] += d[c];
      }
      else if(pass == 1)
      {
        const double x = all - mean_all / used;
        xx += x * x;
        for(int c = 0; c < 3; c++) xy[c] += x * (d[c] - mean[c] / used);
      }
      else
        for(int c = 0; c < 3; c++)
        {
          const double x = all - mean_all / used;
          const double e = d[c] - mean[c] / used - (xx > 0.0 ? xy[c] / xx * x : 0.0);
          rest += e * e;
        }
    }
  return used ? sqrt(rest / (3.0 * used)) : 0.0;
}

// the density range, times the slope, that a print value asks for
static double _reach(const double print)
{
  return log10(1.0 + BLACK) - log10(1.0 + BLACK - pow(print, 1.0 / GAMMA) / EXPOSURE);
}

static double _log_mean(const double v[3])
{
  return (log(v[0]) + log(v[1]) + log(v[2])) / 3.0;
}

static void _develop(const float base[3],
                     const float dense[3],
                     const float middle[3],
                     const float *balance,
                     dt_app_negative_film_t *film)
{
  /* the three layers of a color film do not have the same contrast: these are
     the usual ratios. The picture is believed for the rest, or a blue sky
     would come out gray */
  static const double layers[3] = { 1.13, 1.0, 0.88 };
  const double doubt = 0.35;
  double a[3], usual[3];
  for(int c = 0; c < 3; c++)
  {
    a[c] = _reach(0.72) / MAX(base[c] - dense[c], 0.15f);
    usual[c] = balance ? balance[c] : film->color ? layers[c] : a[c];
  }
  const double level = _log_mean(a), usual_level = _log_mean(usual);
  for(int c = 0; c < 3; c++)
  {
    const double from_film = usual[c] * exp(level - usual_level);
    a[c] = balance || !film->color ? from_film : from_film * pow(a[c] / from_film, 1.0 - doubt);
  }

  /* the densest place gives the white. A picture which would be dark that way
     (the sun in a wood) is printed lighter, and an even one (fog) keeps a part
     of its softness */
  const double depth = (base[0] - middle[0] + base[1] - middle[1] + base[2] - middle[2]) / 3.0;
  const double lift = log(_reach(0.10) / MAX(depth, 0.03)) - level;
  double wanted = level + MIN(lift * (lift > 0.0 ? 0.5 : 0.2), 0.45);
  wanted += 0.2 * (log(1.3) - wanted);
  for(int c = 0; c < 3; c++)
  {
    film->base[c] = pow(10.0, base[c]);
    film->slope[c] = a[c] * exp(wanted - level);
    film->foot[c] = log10(1.0 + BLACK) + 0.006;
  }
}

dt_app_negative_doubt_t dt_app_negative_analyse(const float *rgb,
                                                const int width,
                                                const int height,
                                                const dt_app_negative_ask_t *ask,
                                                dt_app_negative_film_t *film)
{
  memset(film, 0, sizeof(*film));
  if(!rgb || width < 16 || height < 16) return DT_APP_NEGATIVE_EMPTY;
  const gboolean cropped = ask->frame[2] > ask->frame[0] && ask->frame[3] > ask->frame[1];
  // without a crop the border is where a holder and the bare film are
  const float middle_frame[4] = { 0.14f, 0.14f, 0.86f, 0.86f };
  const float *frame = cropped ? ask->frame : middle_frame;

  _scan_t s;
  _shrink(rgb, width, height, &s);
  _find_holder(&s, frame);

  dt_app_negative_doubt_t doubt = DT_APP_NEGATIVE_EMPTY;
  const double brightest_at = 0.5;
  float picture[1][3];
  if(_percentiles(&s, frame, 1, &brightest_at, picture) < 64) goto end;

  float plateau[PLATEAUS][3];
  const int count = _find_plateaus(&s, picture[0], plateau);
  int first = 0;
  while(first < count
        && _is_light(&s, plateau[first], picture[0], first + 1 < count ? plateau[first + 1] : NULL))
    first++;
  gboolean found = first < count;
  if(first) _leave_light_out(&s, plateau[0], found ? plateau[first] : picture[0]);

  // lightest, middle, densest
  const double at[3] = { 0.3, 50.0, 99.7 };
  float seen[3][3];
  if(_percentiles(&s, frame, 3, at, seen) < 64) goto end;
  float base[3];
  for(int c = 0; c < 3; c++)
    base[c] = ask->base ? log10f(MAX(ask->base[c], 1e-6f))
              : found   ? MAX(plateau[first][c], seen[0][c] - 0.01f)
                        : seen[0][c] + 0.02f;
  // an empty frame, or black everywhere
  if(seen[0][1] - seen[2][1] < 0.06f || seen[0][1] < -4.0f) goto end;

  const gboolean orange = base[0] - base[1] > 0.10f && base[1] - base[2] > 0.05f;
  const double off = _off_the_line(&s, frame, base);
  const gboolean gray = off < 0.004 || (off < 0.02 && !orange);
  film->color = ask->film < 0 ? !gray : ask->film > 0;
  _develop(base, seen[2], seen[1], ask->balance, film);

  const gboolean edge = found && _is_edge(&s, plateau[first], middle_frame);
  doubt = ask->base || edge ? DT_APP_NEGATIVE_SURE
          : !gray && !orange && _spread(base) < 0.12f ? DT_APP_NEGATIVE_POSITIVE
                                                      : DT_APP_NEGATIVE_NO_EDGE;

end:
  g_free(s.d);
  g_free(s.flat);
  g_free(s.outside);
  return doubt;
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
