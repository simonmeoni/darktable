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

#include "gui/app/masques/masques_cut.h"

#include "common/darktable.h"
#include "common/guided_filter.h"

#include <math.h>
#include <string.h>

#define SMALL 384    // long side of the picture that the sky is looked for in
#define SALIENT 96   // and of the one for what stands out
#define PLACES 5     // where the model is asked for a subject
#define IN 0.5f      // a mask is in from there

typedef struct _small_t
{
  int width, height;
  float *y, *b, *r; // light, and blue and red less light, of the 8-bit values
} _small_t;

static void _free_small(_small_t *s)
{
  g_free(s->y);
  g_free(s->b);
  g_free(s->r);
}

static void _shrink(_small_t *s,
                    const uint8_t *rgb,
                    const int width,
                    const int height,
                    const int side)
{
  const float scale = MIN(1.0f, side / (float)MAX(width, height));
  s->width = MAX(1, (int)roundf(width * scale));
  s->height = MAX(1, (int)roundf(height * scale));
  const size_t count = (size_t)s->width * s->height;
  s->y = g_new(float, count);
  s->b = g_new(float, count);
  s->r = g_new(float, count);
  for(int y = 0; y < s->height; y++)
    for(int x = 0; x < s->width; x++)
    {
      const int x0 = (int64_t)x * width / s->width, y0 = (int64_t)y * height / s->height;
      const int x1 = MAX(x0 + 1, (int64_t)(x + 1) * width / s->width);
      const int y1 = MAX(y0 + 1, (int64_t)(y + 1) * height / s->height);
      float sum[3] = { 0.0f };
      for(int j = y0; j < y1; j++)
        for(int i = x0; i < x1; i++)
          for(int c = 0; c < 3; c++) sum[c] += rgb[3 * ((size_t)j * width + i) + c];
      const float n = 255.0f * (x1 - x0) * (y1 - y0);
      const float light = (0.299f * sum[0] + 0.587f * sum[1] + 0.114f * sum[2]) / n;
      const size_t k = (size_t)y * s->width + x;
      s->y[k] = light;
      s->b[k] = sum[2] / n - light;
      s->r[k] = sum[0] / n - light;
    }
}

static float _distance(const _small_t *s,
                       const size_t a,
                       const size_t b)
{
  const float y = s->y[a] - s->y[b], u = s->b[a] - s->b[b], v = s->r[a] - s->r[b];
  return sqrtf(y * y + 2.0f * (u * u + v * v));
}

// the small mask, as large as the picture
static float *_enlarge(const float *from,
                       const _small_t *s,
                       const int width,
                       const int height)
{
  float *mask = g_try_new(float, (size_t)width * height);
  if(!mask) return NULL;
  DT_OMP_FOR()
  for(int y = 0; y < height; y++)
    for(int x = 0; x < width; x++)
    {
      const float fx = CLAMP((x + 0.5f) * s->width / width - 0.5f, 0.0f, s->width - 1.0f);
      const float fy = CLAMP((y + 0.5f) * s->height / height - 0.5f, 0.0f, s->height - 1.0f);
      const int x0 = fx, y0 = fy;
      const int x1 = MIN(x0 + 1, s->width - 1), y1 = MIN(y0 + 1, s->height - 1);
      const float u = fx - x0, v = fy - y0;
      const float *above = from + (size_t)y0 * s->width, *below = from + (size_t)y1 * s->width;
      mask[(size_t)y * width + x] = (1.0f - v) * ((1.0f - u) * above[x0] + u * above[x1])
                                    + v * ((1.0f - u) * below[x0] + u * below[x1]);
    }
  return mask;
}

void dt_app_cut_refine(float *mask,
                       const uint8_t *rgb,
                       const int width,
                       const int height,
                       const int reach)
{
  const size_t count = (size_t)width * height;
  float *guide = dt_alloc_align_float(4 * count);
  float *in = dt_alloc_align_float(count), *out = dt_alloc_align_float(count);
  if(guide && in && out)
  {
    DT_OMP_FOR()
    for(size_t k = 0; k < count; k++)
    {
      for(int c = 0; c < 3; c++) guide[4 * k + c] = rgb[3 * k + c] / 255.0f;
      guide[4 * k + 3] = 0.0f;
      in[k] = mask[k];
    }
    guided_filter(guide, in, out, width, height, 4, MAX(reach, 1), 0.02f, 1.0f, 0.0f, 1.0f);
    // the filter leaves a veil far from the edge
    DT_OMP_FOR()
    for(size_t k = 0; k < count; k++) mask[k] = CLAMP((out[k] - 0.15f) / 0.7f, 0.0f, 1.0f);
  }
  dt_free_align(guide);
  dt_free_align(in);
  dt_free_align(out);
}

/* ---- the sky ---- */

// a color that a sky may have: blue, gray or white, or that of a sunset
static gboolean _may_be_sky(const _small_t *s,
                            const size_t k)
{
  const float light = s->y[k], blue = s->b[k], red = s->r[k];
  // y = .299 r + .587 g + .114 b, so this is green less light
  const float green = -(0.299f * red + 0.114f * blue) / 0.587f;
  if(green > MAX(blue, red) + 0.03f) return FALSE;
  if(blue >= red) return light > 0.06f;
  const float strong = red - blue;
  return light > (strong > 0.1f ? 0.35f : 0.45f);
}

// from what is in the sky already to what is next to it
static void _grow(const _small_t *s,
                  const float *edges,
                  uint8_t *sky,
                  const float step,
                  const float edge,
                  const int *deepest)
{
  const int w = s->width, h = s->height;
  int *stack = g_new(int, (size_t)w * h);
  size_t top = 0;
  for(int k = 0; k < w * h; k++)
    if(sky[k]) stack[top++] = k;
  while(top)
  {
    const int k = stack[--top], x = k % w, y = k / w;
    const int beside[4][2] = { { x - 1, y }, { x + 1, y }, { x, y - 1 }, { x, y + 1 } };
    for(int i = 0; i < 4; i++)
    {
      const int nx = beside[i][0], ny = beside[i][1];
      if(nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
      const int n = ny * w + nx;
      if(sky[n] || edges[n] > edge || (deepest && ny > deepest[nx])) continue;
      if(!_may_be_sky(s, n) || _distance(s, k, n) > step) continue;
      sky[n] = 1;
      stack[top++] = n;
    }
  }
  g_free(stack);
}

// three by three
static void _soften(_small_t *s)
{
  const int w = s->width, h = s->height;
  float *planes[3] = { s->y, s->b, s->r };
  float *across = g_new(float, (size_t)w * h);
  for(int c = 0; c < 3; c++)
  {
    float *p = planes[c];
    for(int y = 0; y < h; y++)
      for(int x = 0; x < w; x++)
      {
        const float *at = p + (size_t)y * w;
        across[(size_t)y * w + x] = (at[MAX(x - 1, 0)] + at[x] + at[MIN(x + 1, w - 1)]) / 3.0f;
      }
    for(int y = 0; y < h; y++)
      for(int x = 0; x < w; x++)
        p[(size_t)y * w + x] = (across[(size_t)MAX(y - 1, 0) * w + x] + across[(size_t)y * w + x]
                                + across[(size_t)MIN(y + 1, h - 1) * w + x]) / 3.0f;
  }
  g_free(across);
}

// how much the color changes at each place; what half of them are under
static float _find_edges(const _small_t *s,
                         float *edges)
{
  const int w = s->width, h = s->height;
  int levels[256] = { 0 };
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++)
    {
      const size_t row = (size_t)y * w;
      const float across = _distance(s, row + MAX(x - 1, 0), row + MIN(x + 1, w - 1));
      const float down = _distance(s, (size_t)MAX(y - 1, 0) * w + x,
                                   (size_t)MIN(y + 1, h - 1) * w + x);
      edges[row + x] = MAX(across, down);
      levels[MIN(255, (int)(edges[row + x] * 1000.0f))]++;
    }
  int level = 0;
  for(int below = levels[0]; below < w * h / 2; below += levels[level]) level++;
  return level / 1000.0f;
}

float *dt_app_cut_sky(const uint8_t *rgb,
                      const int width,
                      const int height)
{
  _small_t s;
  _shrink(&s, rgb, width, height, SMALL);
  const int w = s.width, h = s.height;
  const size_t count = (size_t)w * h;
  float *edges = g_new(float, count);
  // the grain of a film is not an edge: softened until most of the picture is
  // smooth, but no more, for a forest has edges everywhere
  for(int i = 0; _find_edges(&s, edges) > 0.03f && i < 3; i++) _soften(&s);

  uint8_t *sky = g_new0(uint8_t, count);
  int first = 0;
  for(int x = 0; x < w; x++)
    if(_may_be_sky(&s, x) && edges[x] < 0.06f)
    {
      sky[x] = 1;
      first++;
    }
  _grow(&s, edges, sky, 0.04f, 0.06f, NULL);
  // the clouds: rougher, but not under what the smooth sky reaches
  int *deepest = g_new(int, w);
  for(int x = 0; x < w; x++)
  {
    deepest[x] = -1;
    for(int y = h - 1; y >= 0 && deepest[x] < 0; y--)
      if(sky[y * w + x]) deepest[x] = y;
  }
  _grow(&s, edges, sky, 0.12f, 0.25f, deepest);
  g_free(deepest);

  size_t inside = 0;
  int last = 0;
  for(size_t k = 0; k < count; k++) inside += sky[k];
  for(int x = 0; x < w; x++) last += sky[(size_t)(h - 1) * w + x];
  float *mask = NULL;
  // a wall behind somebody goes down to the bottom, a sky does not
  if(first > w / 8 && inside > count / 50 && last < w / 6)
  {
    // what the edges took back: one pixel around, where the color goes on
    float *small = g_new(float, count);
    for(int y = 0; y < h; y++)
      for(int x = 0; x < w; x++)
      {
        const size_t k = (size_t)y * w + x;
        small[k] = sky[k];
        for(int j = MAX(y - 2, 0); j <= MIN(y + 2, h - 1) && !small[k]; j++)
          for(int i = MAX(x - 2, 0); i <= MIN(x + 2, w - 1) && !small[k]; i++)
          {
            const size_t n = (size_t)j * w + i;
            if(sky[n] && _distance(&s, k, n) < 0.05f) small[k] = 1.0f;
          }
      }
    mask = _enlarge(small, &s, width, height);
    g_free(small);
    if(mask) dt_app_cut_refine(mask, rgb, width, height, 2 * MAX(width, height) / SMALL);
  }
  g_free(sky);
  g_free(edges);
  _free_small(&s);
  return mask;
}

/* ---- the skin ---- */

// the hue of a color, 0 for red, more towards yellow, and how strong it is for
// its light: neither changes when the same skin is lit less
static void _tint(const _small_t *s,
                  const size_t k,
                  float *hue,
                  float *strength)
{
  const float light = s->y[k] + 0.02f, r = s->r[k] / light, b = -s->b[k] / light;
  *hue = atan2f(b, r);
  *strength = hypotf(r, b);
}

// the mean of what is in, around each place, as if the rest was not there; out:
// the share of it that is in, 0 to 1
static void _mean_around(const float *values,
                         const uint8_t *in,
                         const int w,
                         const int h,
                         const int reach,
                         float *mean,
                         float *share)
{
  const size_t stride = w + 1;
  double *sums = g_new0(double, stride * (h + 1)), *counts = g_new0(double, stride * (h + 1));
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++)
    {
      const size_t k = (size_t)y * w + x, to = (y + 1) * stride + x + 1;
      sums[to] = (in[k] ? values[k] : 0.0) + sums[to - 1] + sums[to - stride] - sums[to - stride - 1];
      counts[to] = in[k] + counts[to - 1] + counts[to - stride] - counts[to - stride - 1];
    }
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++)
    {
      const int x0 = MAX(x - reach, 0), x1 = MIN(x + reach + 1, w);
      const int y0 = MAX(y - reach, 0), y1 = MIN(y + reach + 1, h);
      const size_t a = y0 * stride, b = y1 * stride, k = (size_t)y * w + x;
      const double count = counts[b + x1] - counts[b + x0] - counts[a + x1] + counts[a + x0];
      const double sum = sums[b + x1] - sums[b + x0] - sums[a + x1] + sums[a + x0];
      mean[k] = count > 0.5 ? sum / count : 0.0;
      share[k] = count / ((x1 - x0) * (y1 - y0));
    }
  g_free(sums);
  g_free(counts);
}

#define HUES 32
#define STRENGTHS 16

// the tint that most of the skin has, more so in the middle of the picture
static gboolean _find_skin_tint(const _small_t *s,
                                const uint8_t *in,
                                float *hue,
                                float *strength)
{
  double counts[HUES][STRENGTHS] = { { 0.0 } }, most = 0.0;
  for(int y = 0; y < s->height; y++)
    for(int x = 0; x < s->width; x++)
    {
      const size_t k = (size_t)y * s->width + x;
      if(!in[k]) continue;
      float a, b;
      _tint(s, k, &a, &b);
      const float dx = (x + 0.5f) / s->width - 0.5f, dy = (y + 0.5f) / s->height - 0.5f;
      const int i = CLAMP(a / 1.3f * HUES, 0, HUES - 1), j = CLAMP(b * STRENGTHS, 0, STRENGTHS - 1);
      counts[i][j] += expf(-(dx * dx + dy * dy) / 0.15f);
    }
  for(int i = 0; i < HUES; i++)
    for(int j = 0; j < STRENGTHS; j++)
    {
      double sum = 0.0;
      for(int u = MAX(0, i - 1); u <= MIN(HUES - 1, i + 1); u++)
        for(int v = MAX(0, j - 1); v <= MIN(STRENGTHS - 1, j + 1); v++) sum += counts[u][v];
      if(sum <= most) continue;
      most = sum;
      *hue = (i + 0.5f) * 1.3f / HUES;
      *strength = (j + 0.5f) / STRENGTHS;
    }
  return most > 0.0;
}

// leaves out the parts that are small beside the largest one; its size
static size_t _drop_small_parts(uint8_t *in,
                                const int w,
                                const int h)
{
  const size_t count = (size_t)w * h;
  int *part = g_new0(int, count), *stack = g_new(int, count);
  GArray *sizes = g_array_new(FALSE, TRUE, sizeof(size_t));
  g_array_set_size(sizes, 1);
  size_t largest = 0;
  for(int start = 0; start < (int)count; start++)
  {
    if(!in[start] || part[start]) continue;
    const int number = sizes->len;
    size_t size = 0, top = 0;
    part[start] = number;
    stack[top++] = start;
    while(top)
    {
      const int k = stack[--top], x = k % w, y = k / w;
      size++;
      for(int j = MAX(y - 1, 0); j <= MIN(y + 1, h - 1); j++)
        for(int i = MAX(x - 1, 0); i <= MIN(x + 1, w - 1); i++)
          if(in[j * w + i] && !part[j * w + i])
          {
            part[j * w + i] = number;
            stack[top++] = j * w + i;
          }
    }
    g_array_append_val(sizes, size);
    largest = MAX(largest, size);
  }
  for(size_t k = 0; k < count; k++)
    if(in[k] && 20 * g_array_index(sizes, size_t, part[k]) < largest) in[k] = 0;
  g_array_free(sizes, TRUE);
  g_free(part);
  g_free(stack);
  return largest;
}

float *dt_app_cut_skin(const uint8_t *rgb,
                       const int width,
                       const int height)
{
  _small_t s;
  _shrink(&s, rgb, width, height, 2 * SMALL);
  const int w = s.width, h = s.height;
  const size_t count = (size_t)w * h;
  float *edges = g_new(float, count), *mean = g_new(float, count), *share = g_new(float, count);
  float *hues = g_new(float, count);
  uint8_t *in = g_new0(uint8_t, count), *all = g_new(uint8_t, count);
  uint8_t *red = g_new0(uint8_t, count), *brow = g_new0(uint8_t, count);
  memset(all, 1, count);
  for(int i = 0; _find_edges(&s, edges) > 0.03f && i < 3; i++) _soften(&s);

  for(size_t k = 0; k < count; k++)
  {
    float hue, strength;
    _tint(&s, k, &hue, &strength);
    // dark skins have the strongest tint; in the light, that is an orange cloth
    in[k] = s.y[k] > 0.06f && hue > 0.5f && hue < 1.1f && strength > 0.09f
            && strength < (s.y[k] > 0.35f ? 0.6f : 0.75f);
  }
  float hue0 = 0.0f, strength0 = 0.0f;
  float *mask = NULL;
  if(_find_skin_tint(&s, in, &hue0, &strength0))
  {
    // several people: the hue is nearly the same, not the strength
    for(size_t k = 0; k < count; k++)
    {
      float hue, strength;
      _tint(&s, k, &hue, &strength);
      in[k] = in[k] && fabsf(hue - hue0) < 0.24f && strength > 0.4f * strength0
              && strength < 2.0f * strength0;
    }
    // hair: rough all around, where a wrinkle is alone
    const int near = MAX(2, MAX(w, h) / 150);
    _mean_around(edges, all, w, h, near, mean, share);
    for(size_t k = 0; k < count; k++) in[k] = in[k] && mean[k] < 0.09f;
    _drop_small_parts(in, w, h);
    // eyes, brows, nostrils: darker than the skin around, not than the lit side
    _mean_around(s.y, in, w, h, MAX(w, h) / 20, mean, share);
    for(size_t k = 0; k < count; k++) in[k] = in[k] && s.y[k] > 0.74f * mean[k];
    // light brows are not that dark, but yellower; a spot is redder
    for(size_t k = 0; k < count; k++)
    {
      float strength;
      _tint(&s, k, hues + k, &strength);
      edges[k] = s.y[k] / MAX(mean[k], 1e-3f);
    }
    _mean_around(hues, in, w, h, MAX(w, h) / 20, mean, share);
    for(size_t k = 0; k < count; k++)
    {
      brow[k] = in[k] && edges[k] <= 0.92f && hues[k] >= mean[k] + 0.09f;
      in[k] = in[k] && !brow[k];
      red[k] = !in[k] && share[k] > 0.2f && s.y[k] > 0.05f && hues[k] < mean[k] - 0.12f;
    }
    const size_t largest = _drop_small_parts(in, w, h);
    size_t inside = 0;
    for(size_t k = 0; k < count; k++) inside += in[k];
    if(largest > count / 200 && inside < 0.8 * count)
    {
      // a spot on the skin is skin: only what is wide stays out
      _mean_around(s.y, in, w, h, near, mean, share);
      float *small = g_new(float, count);
      for(size_t k = 0; k < count; k++) small[k] = CLAMP((share[k] - 0.45f) / 0.3f, 0.0f, 1.0f);
      // a little away from the lips: the smoothing would spread their color. What
      // is red and small is a spot
      _mean_around(s.y, red, w, h, near / 2, mean, share);
      for(size_t k = 0; k < count; k++) red[k] = share[k] > 0.5f;
      _mean_around(s.y, red, w, h, near + near / 2, mean, share);
      for(size_t k = 0; k < count; k++) small[k] *= CLAMP(1.2f - 6.0f * share[k], 0.0f, 1.0f);
      // the ends of the brows are thin
      _mean_around(s.y, brow, w, h, near / 2, mean, share);
      for(size_t k = 0; k < count; k++) small[k] *= CLAMP(1.5f - 5.0f * share[k], 0.0f, 1.0f);
      mask = _enlarge(small, &s, width, height);
      g_free(small);
      if(mask) dt_app_cut_refine(mask, rgb, width, height, MAX(width, height) / 250);
    }
  }
  g_free(in);
  g_free(all);
  g_free(red);
  g_free(brow);
  g_free(edges);
  g_free(hues);
  g_free(mean);
  g_free(share);
  _free_small(&s);
  return mask;
}

/* ---- with a model ---- */

// only the part of the mask that holds to x, y
static gboolean _keep_part(float *mask,
                           const int width,
                           const int height,
                           const int x,
                           const int y)
{
  const size_t count = (size_t)width * height, start = (size_t)y * width + x;
  if(!(mask[start] >= IN)) return FALSE;
  uint8_t *part = g_try_malloc0(count);
  GArray *stack = g_array_new(FALSE, FALSE, sizeof(size_t));
  if(part)
  {
    part[start] = 1;
    g_array_append_val(stack, start);
    // the soft edge goes with it
    while(stack->len)
    {
      const size_t k = g_array_index(stack, size_t, stack->len - 1);
      g_array_set_size(stack, stack->len - 1);
      const int cx = k % width, cy = k / width;
      const int beside[4][2] = { { cx - 1, cy }, { cx + 1, cy }, { cx, cy - 1 }, { cx, cy + 1 } };
      for(int i = 0; i < 4; i++)
      {
        const int nx = beside[i][0], ny = beside[i][1];
        if(nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
        const size_t n = (size_t)ny * width + nx;
        // down the edge, never up again: that is another part
        if(part[n] || mask[n] < 0.05f || (mask[k] < IN && mask[n] > mask[k])) continue;
        part[n] = 1;
        g_array_append_val(stack, n);
      }
    }
    for(size_t k = 0; k < count; k++)
      if(!part[k]) mask[k] = 0.0f;
  }
  g_array_free(stack, TRUE);
  g_free(part);
  return TRUE;
}

static double _share(const float *mask,
                     const size_t count)
{
  double sum = 0.0;
  for(size_t k = 0; k < count; k++) sum += mask[k];
  return sum / count;
}

static gboolean _box(const float *mask,
                     const int width,
                     const int height,
                     dt_app_cut_point_t corners[2])
{
  int x0 = width, y0 = height, x1 = -1, y1 = -1;
  for(int y = 0; y < height; y++)
    for(int x = 0; x < width; x++)
      if(mask[(size_t)y * width + x] >= IN)
      {
        x0 = MIN(x0, x);
        x1 = MAX(x1, x);
        y0 = MIN(y0, y);
        y1 = MAX(y1, y);
      }
  corners[0] = (dt_app_cut_point_t){ x0, y0, 2 };
  corners[1] = (dt_app_cut_point_t){ x1, y1, 3 };
  return x1 >= x0;
}

float *dt_app_cut_object(const uint8_t *rgb,
                         const int width,
                         const int height,
                         const float x,
                         const float y,
                         dt_app_cut_ask_t ask,
                         gpointer data)
{
  const int cx = CLAMP(x, 0, width - 1), cy = CLAMP(y, 0, height - 1);
  dt_app_cut_point_t points[3] = { { cx, cy, 1 } };
  float *mask = ask(points, 1, data);
  if(!mask) return NULL;
  // asked again with the box of what it found, it goes to the edges
  if(_keep_part(mask, width, height, cx, cy) && _box(mask, width, height, points + 1))
  {
    float *again = ask(points, 3, data);
    if(again && _keep_part(again, width, height, cx, cy))
    {
      float *old = mask;
      mask = again;
      again = old;
    }
    g_free(again);
  }
  const double share = _share(mask, (size_t)width * height);
  if(mask[(size_t)cy * width + cx] < IN || share < 0.0001 || share > 0.9)
  {
    g_free(mask);
    return NULL;
  }
  dt_app_cut_refine(mask, rgb, width, height, MAX(width, height) / 300);
  return mask;
}

// how much each place differs from the edges of the picture, more in the middle
static float *_salience(const _small_t *s)
{
  const int w = s->width, h = s->height, band = MAX(1, MIN(w, h) / 16);
  // the bottom is left out: this is where people are cut
  GArray *border = g_array_new(FALSE, FALSE, sizeof(int));
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++)
      if(y < band || ((x < band || x >= w - band) && y < 3 * h / 4))
      {
        const int k = y * w + x;
        g_array_append_val(border, k);
      }
  const size_t count = (size_t)w * h;
  float *map = g_new(float, count), most = 1e-6f;
  float *near = g_new(float, border->len);
  for(size_t k = 0; k < count; k++)
  {
    // the mean of the closest tenth: a border has more than one color
    for(guint i = 0; i < border->len; i++) near[i] = _distance(s, k, g_array_index(border, int, i));
    const int closest = MAX(1, border->len / 10);
    float sum = 0.0f;
    for(int i = 0; i < closest; i++)
    {
      guint least = i;
      for(guint j = i + 1; j < border->len; j++)
        if(near[j] < near[least]) least = j;
      const float found = near[least];
      near[least] = near[i];
      near[i] = found;
      sum += found;
    }
    const float dx = (k % w + 0.5f) / w - 0.5f, dy = (k / w + 0.5f) / h - 0.55f;
    map[k] = sum / closest * expf(-(dx * dx + dy * dy) / 0.18f);
    most = MAX(most, map[k]);
  }
  g_free(near);
  g_array_free(border, TRUE);
  if(most < 0.02f)
  {
    g_free(map);
    return NULL;
  }
  for(size_t k = 0; k < count; k++) map[k] /= most;
  return map;
}

// what stands out is in it, and what does not is out of it
static double _score(const float *mask,
                     const int width,
                     const int height,
                     const float *map,
                     const _small_t *s)
{
  double in = 0.0, out = 0.0, inside = 0.0, sides = 0.0;
  const size_t count = (size_t)s->width * s->height;
  for(int y = 0; y < s->height; y++)
    for(int x = 0; x < s->width; x++)
    {
      const int mx = MIN((int)((x + 0.5f) * width / s->width), width - 1);
      const int my = MIN((int)((y + 0.5f) * height / s->height), height - 1);
      const float m = mask[(size_t)my * width + mx], v = map[(size_t)y * s->width + x];
      in += m * v;
      out += (1.0f - m) * v;
      inside += m;
      if(!y || !x || x == s->width - 1) sides += m;
    }
  const double share = inside / count;
  if(share < 0.005 || share > 0.8) return 0.0;
  const double whole = in / MAX(in + out, 1e-9), pure = in / MAX(inside, 1e-9);
  // the background holds to the sides
  const double held = sides / (2 * s->height + s->width);
  return whole * pure / MAX(whole + pure, 1e-9) * (1.0 - MIN(1.0, held));
}

typedef struct _best_t
{
  float *mask;
  double score;
} _best_t;

// TRUE if the model answered
static gboolean _try(_best_t *best,
                     const dt_app_cut_point_t *points,
                     const int count,
                     const int width,
                     const int height,
                     const float *map,
                     const _small_t *s,
                     dt_app_cut_ask_t ask,
                     gpointer data)
{
  float *mask = ask(points, count, data);
  if(!mask) return FALSE;
  const double score = _score(mask, width, height, map, s);
  if(score <= best->score)
  {
    g_free(mask);
    return TRUE;
  }
  g_free(best->mask);
  best->mask = mask;
  best->score = score;
  return TRUE;
}

float *dt_app_cut_subject(const uint8_t *rgb,
                          const int width,
                          const int height,
                          dt_app_cut_ask_t ask,
                          gpointer data)
{
  _small_t s;
  _shrink(&s, rgb, width, height, SALIENT);
  const size_t count = (size_t)s.width * s.height;
  float *map = _salience(&s), *left = map ? g_memdup(map, count * sizeof(float)) : NULL;
  _best_t best = { NULL, 0.0 };
  const float across = (float)width / s.width, down = (float)height / s.height;
  dt_app_cut_point_t points[3];
  for(int i = 0; i < PLACES && left; i++)
  {
    // the highest place that is far enough from the others
    size_t top = 0;
    for(size_t k = 1; k < count; k++)
      if(left[k] > left[top]) top = k;
    if(left[top] < 0.4f) break;
    const int px = top % s.width, py = top / s.width, far = MAX(s.width, s.height) / 8;
    for(int y = MAX(0, py - far); y <= MIN(s.height - 1, py + far); y++)
      for(int x = MAX(0, px - far); x <= MIN(s.width - 1, px + far); x++)
        left[(size_t)y * s.width + x] = 0.0f;
    points[0] = (dt_app_cut_point_t){ (px + 0.5f) * across, (py + 0.5f) * down, 1 };
    if(!_try(&best, points, 1, width, height, map, &s, ask, data)) break;
    // a point alone may give a part of it, the coat of somebody
    if(!i && _box(map, s.width, s.height, points + 1))
    {
      points[1].x *= across;
      points[1].y *= down;
      points[2].x = (points[2].x + 1.0f) * across - 1.0f;
      points[2].y = (points[2].y + 1.0f) * down - 1.0f;
      _try(&best, points, 3, width, height, map, &s, ask, data);
    }
  }
  if(best.mask && _box(best.mask, width, height, points + 1))
  {
    // the last one has no point of its own: the box is enough
    _try(&best, points + 1, 2, width, height, map, &s, ask, data);
  }
  g_free(left);
  g_free(map);
  _free_small(&s);
  if(best.mask && best.score < 0.1)
  {
    g_free(best.mask);
    best.mask = NULL;
  }
  if(best.mask) dt_app_cut_refine(best.mask, rgb, width, height, MAX(width, height) / 300);
  return best.mask;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
