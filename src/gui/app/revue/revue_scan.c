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

#include "common/darktable.h"
#include "common/box_filters.h"
#include "gui/app/revue/revue_calc.h"
#include "gui/app/revue/revue_filters.h"
#include "gui/app/revue/revue_stroke.h"

// the contrast of a candidate against the grain: at its top, and of what is
// around it
#define HIGH 5.0f
#define LOW 3.0f
// the part of it that is out of what the ground does nearby
#define BEYOND 0.02
// a line: its contrast against that of the others, the one of its pixels
// against the grain, and how many of them
#define LINE_HIGH 12.0f
#define LINE_LOW 1.2f
#define LINE_AREA 40

#define REACH 15 // of a segment, on a picture half the size
#define ANGLES 12

// what is known of a pixel. Those of the dark defects are one bit higher.
enum
{
  _ON = 1,
  _LINE = 4,
  _KEPT = 16,
  _ACTIVE = 64,
  _HIGH = 128,
};

/* The maps take about 40 bytes per pixel: a large picture is worked on in
   tiles. What they give is the same to the last pixel: a tile goes far enough
   around what is asked of it, its corner falls where the blocks of the filters
   begin, and what depends on the whole picture is known before the spots are
   measured. */
#define TILE_SIZE 12000000
#define TILE_MARGIN 120 // what a pixel depends on, and the size of all the blocks
#define TILE_BELOW 720  // for the spots that begin in a tile

typedef struct _whole_t
{
  const uint8_t *rgb;
  int width, height;
  size_t size;
  uint8_t *flags;
  int half_width, half_height;
  float *bright, *dark; // the lines, half the size
  double usual_grain;
} _whole_t;

typedef struct _scan_t
{
  const _whole_t *whole;
  int left, top; // of the tile
  int width, height;
  size_t size;
  float *image;   // gray, 0 to 255, softened by 3 pixels
  float *ground;  // without what is small
  float *gap;     // how far the image is out of the ground nearby
  float *grain;
  float *z;       // gap / grain
  float *fine;    // how fine the detail is
} _scan_t;

// pixels in a row
typedef struct _run_t
{
  int y, from, until;
  int spot; // while they are joined: another run of the same spot
} _run_t;

typedef struct _spot_t
{
  int sign;
  int first, runs;
  int box[4];
  double area, x, y, xx, yy, xy;
  float top;    // contrast against the grain
  double tall;  // the same in levels
  int px, py;   // where the top is
  double high;  // area of what is over half the top
  double tint[3], color[3];
  double slope, tilt, fine, line, other;
  double measures[DT_APP_SCAN_MEASURES];
} _spot_t;

static void _free_scan(_scan_t *s)
{
  dt_free_align(s->image);
  dt_free_align(s->ground);
  dt_free_align(s->gap);
  dt_free_align(s->grain);
  dt_free_align(s->z);
  dt_free_align(s->fine);
  *s = (_scan_t){ 0 };
}

/* ---- maps ---- */

// of the tile, in the picture
static inline const uint8_t *_row(const _scan_t *s,
                                  const int y)
{
  return s->whole->rgb + 3 * ((size_t)s->whole->width * (s->top + y) + s->left);
}

static inline size_t _at(const _scan_t *s,
                         const int x,
                         const int y)
{
  return (size_t)s->width * (y - s->top) + x - s->left;
}

// median of what is k times smaller, as large as the picture again
static gboolean _find_ground(const float *in,
                             float *out,
                             const int width,
                             const int height,
                             const int k,
                             const int size)
{
  const int w = width / k, h = height / k;
  float *small = dt_alloc_align_float((size_t)w * h), *middle = dt_alloc_align_float((size_t)w * h);
  gboolean done = small && middle;
  if(done)
  {
    dt_app_filter_shrink(in, small, width, height, k);
    done = dt_app_filter_median(small, middle, w, h, size);
  }
  if(done)
  {
    dt_app_filter_enlarge(middle, w, h, out, width, height, k);
    done = dt_app_filter_mean(out, out, width, height, k + 1);
  }
  dt_free_align(small);
  dt_free_align(middle);
  return done;
}

static gboolean _find_grain(_scan_t *s)
{
  const int step = 6;
  const int w = (s->width + step - 1) / step, h = (s->height + step - 1) / step;
  float *sample = dt_alloc_align_float((size_t)w * h), *middle = dt_alloc_align_float((size_t)w * h);
  gboolean done = sample && middle;
  if(done)
  {
    for(int y = 0; y < h; y++)
      for(int x = 0; x < w; x++)
      {
        const size_t i = (size_t)s->width * y * step + x * step;
        sample[(size_t)w * y + x] = fabsf(s->image[i] - s->ground[i]);
      }
    done = dt_app_filter_median(sample, middle, w, h, 11);
  }
  if(done)
  {
    for(size_t i = 0; i < (size_t)w * h; i++) middle[i] *= 1.4826f;
    dt_app_filter_enlarge(middle, w, h, s->grain, s->width, s->height, step);
    done = dt_app_filter_mean(s->grain, s->grain, s->width, s->height, step + 1);
  }
  dt_free_align(sample);
  dt_free_align(middle);
  if(!done) return FALSE;

  float *const restrict grain = s->grain;
  DT_OMP_FOR_SIMD()
  for(size_t i = 0; i < s->size; i++) grain[i] = MAX(grain[i], 0.7f);
  return TRUE;
}

// what stays inside the ground nearby is only the blur of an edge
static void _find_gap(_scan_t *s)
{
  float *const restrict low = s->gap, *const restrict high = s->z;
  memcpy(low, s->ground, sizeof(float) * s->size);
  memcpy(high, s->ground, sizeof(float) * s->size);
  dt_box_min(low, s->height, s->width, 1, 2);
  dt_box_max(high, s->height, s->width, 1, 2);
  const float *const restrict image = s->image, *const restrict grain = s->grain;
  DT_OMP_FOR_SIMD()
  for(size_t i = 0; i < s->size; i++)
  {
    const float gap = image[i] - MIN(MAX(image[i], low[i]), high[i]);
    low[i] = gap;
    high[i] = gap / grain[i];
  }
}

// means of the contrast along segments of every angle: the highest and the
// lowest, for the rows from to until of the picture
static gboolean _find_lines(const _scan_t *s,
                            _whole_t *p,
                            const int from,
                            const int until)
{
  const int w = p->half_width, wide = w + 2 * REACH;
  // half the size, from there on
  const int above = s->top / 2, h = MIN((s->top + s->height) / 2, p->half_height) - above;
  const int first = from / 2, last = MIN(until / 2, p->half_height);
  float *large = dt_calloc_align_float((size_t)wide * (h + 2 * REACH));
  size_t padded;
  float *sums = dt_alloc_perthread_float(w, &padded);
  const gboolean done = large && sums;
  if(done)
  {
    int dx[ANGLES][2 * REACH + 1], dy[ANGLES][2 * REACH + 1];
    for(int a = 0; a < ANGLES; a++)
      for(int k = -REACH; k <= REACH; k++)
      {
        dx[a][k + REACH] = REACH + (int)rint(k * cos(G_PI * a / ANGLES));
        dy[a][k + REACH] = REACH + (int)rint(k * sin(G_PI * a / ANGLES));
      }
    const float *z = s->z;
    float *bright = p->bright, *dark = p->dark;
    const int width = s->width;
    DT_OMP_FOR()
    for(int y = 0; y < h; y++)
      for(int x = 0; x < w; x++)
      {
        const float *q = z + (size_t)width * 2 * y + 2 * x;
        large[(size_t)wide * (y + REACH) + x + REACH]
          = (CLAMP(q[0], -6.0f, 6.0f) + CLAMP(q[1], -6.0f, 6.0f) + CLAMP(q[width], -6.0f, 6.0f)
             + CLAMP(q[width + 1], -6.0f, 6.0f)) / 4.0f;
      }
    DT_OMP_FOR(shared(dx, dy))
    for(int y = first; y < last; y++)
    {
      float *const restrict sum = dt_get_perthread(sums, padded);
      float *const restrict up = bright + (size_t)w * y;
      float *const restrict down = dark + (size_t)w * y;
      for(int x = 0; x < w; x++)
      {
        up[x] = -9.0f;
        down[x] = 9.0f;
      }
      for(int a = 0; a < ANGLES; a++)
      {
        memset(sum, 0, sizeof(float) * w);
        for(int k = 0; k <= 2 * REACH; k++)
        {
          const float *const restrict row = large + (size_t)wide * (y - above + dy[a][k]) + dx[a][k];
          for(int x = 0; x < w; x++) sum[x] += row[x];
        }
        for(int x = 0; x < w; x++)
        {
          const float mean = sum[x] / (2 * REACH + 1);
          up[x] = MAX(up[x], mean);
          down[x] = MIN(down[x], mean);
        }
      }
    }
  }
  dt_free_align(large);
  dt_free_align(sums);
  return done;
}

// against the noise of the highest
static gboolean _level_lines(_whole_t *p)
{
  const int w = p->half_width, h = p->half_height;
  float *sample = dt_alloc_align_float((size_t)((w + 4) / 5) * ((h + 4) / 5));
  if(!sample) return FALSE;
  float *const restrict bright = p->bright, *const restrict dark = p->dark;
  size_t n = 0;
  for(int y = 0; y < h; y += 5)
    for(int x = 0; x < w; x += 5) sample[n++] = bright[(size_t)w * y + x];
  const float middle = dt_app_filter_middle(sample, n);
  for(size_t i = 0; i < n; i++) sample[i] = fabsf(sample[i] - middle);
  const float noise = MAX(1.4826f * dt_app_filter_middle(sample, n), 0.02f);
  dt_free_align(sample);
  DT_OMP_FOR_SIMD()
  for(size_t i = 0; i < (size_t)w * h; i++)
  {
    bright[i] /= noise;
    dark[i] /= noise;
  }
  return TRUE;
}

// of the lines of the sign, at a pixel of the picture
static inline float _line_at(const _whole_t *s,
                             const int sign,
                             const int x,
                             const int y)
{
  const size_t i = (size_t)s->half_width * MIN(y / 2, s->half_height - 1) + MIN(x / 2, s->half_width - 1);
  return sign > 0 ? s->bright[i] : -s->dark[i];
}

// what a tile says of its rows, before the lines are known: _ON is then all that
// could be on a line
static void _note_contrast(const _scan_t *s,
                           _whole_t *p,
                           const int from,
                           const int until)
{
  uint8_t *flags = p->flags;
  DT_OMP_FOR()
  for(int y = from; y < until; y++)
    for(int x = 0; x < s->width; x++)
    {
      const float z = s->z[(size_t)s->width * (y - s->top) + x], size = fabsf(z);
      flags[(size_t)s->width * y + x] = (size > LOW ? _ACTIVE : 0) | (size > HIGH ? _HIGH : 0)
                                        | (z > LINE_LOW ? _ON : 0) | (-z > LINE_LOW ? _ON << 1 : 0);
    }
}

static void _find_flags(const _whole_t *whole)
{
  const _whole_t *s = whole;
  DT_OMP_FOR()
  for(int y = 0; y < s->height; y++)
    for(int x = 0; x < s->width; x++)
    {
      const size_t i = (size_t)s->width * y + x;
      uint8_t flags = s->flags[i];
      for(int k = 0; k < 2; k++)
      {
        if(!(flags & (_ON << k))) continue;
        if(_line_at(s, k ? -1 : 1, x, y) > LINE_HIGH)
          flags |= _LINE << k;
        else if(!(flags & _ACTIVE))
          flags &= ~(_ON << k);
      }
      s->flags[i] = flags;
    }
}

static gboolean _find_fine(_scan_t *s)
{
  float *wide = dt_alloc_align_float(s->size);
  gboolean done = wide != NULL;
  if(done)
  {
    const _scan_t *t = s;
    DT_OMP_FOR()
    for(int y = 0; y < t->height; y++)
    {
      const uint8_t *const restrict rgb = _row(t, y);
      const float *const restrict image = t->image + (size_t)t->width * y;
      float *const restrict to = wide + (size_t)t->width * y;
      for(int x = 0; x < t->width; x++)
      {
        const float d = 0.299f * rgb[3 * x] + 0.587f * rgb[3 * x + 1] + 0.114f * rgb[3 * x + 2] - image[x];
        to[x] = d * d;
      }
    }
    done = dt_app_filter_mean(wide, s->fine, s->width, s->height, 3)
           && dt_app_filter_mean(wide, wide, s->width, s->height, 41);
  }
  if(done)
  {
    float *const restrict fine = s->fine;
    DT_OMP_FOR_SIMD()
    for(size_t i = 0; i < s->size; i++)
      fine[i] = sqrtf(MAX(fine[i], 0.0f) / MAX(wide[i], 1e-3f));
  }
  dt_free_align(wide);
  return done;
}

/* ---- the spots: pixels in one piece ---- */

static int _root(_run_t *runs,
                 int i)
{
  while(runs[i].spot != i) i = runs[i].spot = runs[runs[i].spot].spot;
  return i;
}

// those of one sign go to spots, and their runs, one spot after the other, to
// ordered
static void _find_spots(const _whole_t *s,
                        const int k,
                        GArray *spots,
                        GArray *ordered)
{
  const uint8_t on = _ON << k, line = _LINE << k;
  GArray *found = g_array_new(FALSE, FALSE, sizeof(_run_t));
  int above = 0, above_end = 0;
  for(int y = 0; y < s->height; y++)
  {
    const uint8_t *row = s->flags + (size_t)s->width * y;
    const int begin = found->len;
    for(int x = 0; x < s->width; x++)
    {
      if(!(row[x] & on)) continue;
      _run_t run = { y, x, x, found->len };
      while(run.until < s->width && (row[run.until] & on)) run.until++;
      x = run.until;
      g_array_append_val(found, run);
      _run_t *runs = (_run_t *)found->data;
      // corners touch
      while(above < above_end && runs[above].until < run.from) above++;
      for(int i = above; i < above_end && runs[i].from <= run.until; i++)
      {
        const int a = _root(runs, i), b = _root(runs, run.spot);
        if(a != b) runs[MAX(a, b)].spot = MIN(a, b);
      }
    }
    above = begin;
    above_end = found->len;
  }

  _run_t *runs = (_run_t *)found->data;
  const int count = found->len;
  int *lines = g_new0(int, count + 1), *of = g_new(int, count + 1);
  uint8_t *high = g_new0(uint8_t, count + 1);
  for(int i = 0; i < count; i++)
  {
    const int root = _root(runs, i);
    const size_t row = (size_t)s->width * runs[i].y;
    for(int x = runs[i].from; x < runs[i].until; x++)
    {
      if(s->flags[row + x] & _HIGH) high[root] = 1;
      if(s->flags[row + x] & line) lines[root]++;
    }
  }
  const int first = spots->len;
  for(int i = 0; i < count; i++)
  {
    of[i] = -1;
    if(runs[i].spot != i || (!high[i] && lines[i] < LINE_AREA)) continue;
    of[i] = spots->len;
    const _spot_t spot = { .sign = k ? -1 : 1, .box = { s->width, s->height, 0, 0 } };
    g_array_append_val(spots, spot);
  }
  _spot_t *all = (_spot_t *)spots->data;
  int kept = 0;
  for(int i = 0; i < count; i++)
  {
    const int spot = of[_root(runs, i)];
    if(spot < 0) continue;
    all[spot].runs++;
    kept++;
  }
  int at = ordered->len;
  g_array_set_size(ordered, at + kept);
  for(int i = first; i < (int)spots->len; i++)
  {
    all[i].first = at;
    at += all[i].runs;
    all[i].runs = 0;
  }
  for(int i = 0; i < count; i++)
  {
    const int spot = of[_root(runs, i)];
    if(spot < 0) continue;
    _run_t run = runs[i];
    run.spot = spot;
    int *box = all[spot].box;
    box[0] = MIN(box[0], run.from);
    box[1] = MIN(box[1], run.y);
    box[2] = MAX(box[2], run.until);
    box[3] = MAX(box[3], run.y + 1);
    g_array_index(ordered, _run_t, all[spot].first + all[spot].runs++) = run;
    uint8_t *row = s->flags + (size_t)s->width * run.y;
    for(int x = run.from; x < run.until; x++) row[x] |= _KEPT << k;
  }
  g_free(lines);
  g_free(of);
  g_free(high);
  g_array_free(found, TRUE);
}

/* ---- the measures of a spot ---- */

static inline float _pixel(const float *map,
                           const int width,
                           const int height,
                           const int x,
                           const int y)
{
  return map[(size_t)width * dt_app_filter_mirror(y, height) + dt_app_filter_mirror(x, width)];
}

static float _slope(const _scan_t *s,
                    const float *map,
                    const int x,
                    const int y)
{
  const int i0 = x - s->left, j0 = y - s->top;
  float v[3][3];
  for(int j = 0; j < 3; j++)
    for(int i = 0; i < 3; i++) v[j][i] = _pixel(map, s->width, s->height, i0 + i - 1, j0 + j - 1);
  const float across = v[0][2] + 2.0f * v[1][2] + v[2][2] - v[0][0] - 2.0f * v[1][0] - v[2][0];
  const float down = v[2][0] + 2.0f * v[2][1] + v[2][2] - v[0][0] - 2.0f * v[0][1] - v[0][2];
  return sqrtf(across * across + down * down) / 8.0f;
}

// sums of the map, of its squares and of its absolute values, up to reach
typedef struct _sums_t
{
  double plain, square, size;
} _sums_t;

static _sums_t _sum_around(const _scan_t *s,
                           const float *map,
                           const int px,
                           const int py,
                           const int reach)
{
  const int x = px - s->left, y = py - s->top;
  _sums_t sums = { 0.0 };
  const gboolean inside = x >= reach && x + reach < s->width;
  for(int j = y - reach; j <= y + reach; j++)
  {
    const float *row = map + (size_t)s->width * dt_app_filter_mirror(j, s->height);
    double plain = 0.0, square = 0.0, size = 0.0;
    for(int i = x - reach; i <= x + reach; i++)
    {
      const double v = row[inside ? i : dt_app_filter_mirror(i, s->width)];
      plain += v;
      square += v * v;
      size += fabs(v);
    }
    sums.plain += plain;
    sums.square += square;
    sums.size += size;
  }
  return sums;
}

static int _active_around(const _whole_t *s,
                          const int x,
                          const int y,
                          const int reach)
{
  int count = 0;
  const gboolean inside = x >= reach && x + reach < s->width;
  for(int j = y - reach; j <= y + reach; j++)
  {
    const uint8_t *row = s->flags + (size_t)s->width * dt_app_filter_mirror(j, s->height);
    if(inside)
      for(int i = x - reach; i <= x + reach; i++) count += (row[i] & _ACTIVE) ? 1 : 0;
    else
      for(int i = x - reach; i <= x + reach; i++)
        count += (row[dt_app_filter_mirror(i, s->width)] & _ACTIVE) ? 1 : 0;
  }
  return count;
}

// a pixel of a spot of that sign is at two pixels or less
static gboolean _near_kept(const _whole_t *s,
                           const uint8_t kept,
                           const int x,
                           const int y)
{
  for(int j = MAX(0, y - 2); j <= MIN(s->height - 1, y + 2); j++)
    for(int i = MAX(0, x - 2); i <= MIN(s->width - 1, x + 2); i++)
      if(s->flags[(size_t)s->width * j + i] & kept) return TRUE;
  return FALSE;
}

static void _measure_shape(const _scan_t *s,
                           const _run_t *runs,
                           _spot_t *spot)
{
  spot->top = -1.0f;
  double tall = 0.0;
  spot->line = spot->other = -1e9;
  for(int r = 0; r < spot->runs; r++)
  {
    const _run_t *run = runs + spot->first + r;
    for(int x = run->from; x < run->until; x++)
    {
      const size_t i = _at(s, x, run->y);
      const float zs = s->z[i] * spot->sign;
      spot->area += 1.0;
      spot->x += x;
      spot->y += run->y;
      spot->xx += (double)x * x;
      spot->yy += (double)run->y * run->y;
      spot->xy += (double)x * run->y;
      if(zs > spot->top)
      {
        spot->top = zs;
        spot->px = x;
        spot->py = run->y;
      }
      tall = MAX(tall, s->gap[i] * spot->sign);
      spot->slope = MAX(spot->slope, _slope(s, s->image, x, run->y));
      spot->fine = MAX(spot->fine, s->fine[i]);
      spot->line = MAX(spot->line, _line_at(s->whole, spot->sign, x, run->y));
      spot->other = MAX(spot->other, _line_at(s->whole, -spot->sign, x, run->y));
    }
  }
  spot->tall = MAX(tall, 0.1);
}

// what is small in one color, over the high part of each spot
static gboolean _measure_color(const _scan_t *s,
                               const _run_t *runs,
                               _spot_t *spots,
                               const int *list,
                               const int count,
                               const int c)
{
  float *color = dt_alloc_align_float(s->size), *ground = dt_alloc_align_float(s->size);
  gboolean done = color && ground;
  if(done)
  {
    DT_OMP_FOR()
    for(int y = 0; y < s->height; y++)
      for(int x = 0; x < s->width; x++) color[(size_t)s->width * y + x] = _row(s, y)[3 * x + c];
    done = dt_app_filter_mean(color, color, s->width, s->height, 3)
           && _find_ground(color, ground, s->width, s->height, 4, 5);
  }
  for(int n = 0; n < count && done; n++)
  {
    _spot_t *spot = spots + list[n];
    spot->high = 0.0;
    for(int r = 0; r < spot->runs; r++)
    {
      const _run_t *run = runs + spot->first + r;
      for(int x = run->from; x < run->until; x++)
      {
        const size_t i = _at(s, x, run->y);
        if(s->z[i] * spot->sign <= spot->top / 2.0f) continue;
        spot->high += 1.0;
        spot->tint[c] += color[i] - ground[i];
      }
    }
    spot->color[c] = color[_at(s, spot->px, spot->py)];
  }
  dt_free_align(color);
  dt_free_align(ground);
  return done;
}

static gboolean _measure_tilt(const _scan_t *s,
                              const _run_t *runs,
                              _spot_t *spots,
                              const int *list,
                              const int count)
{
  float *soft = dt_alloc_align_float(s->size);
  const gboolean done = soft && dt_app_filter_mean(s->ground, soft, s->width, s->height, 9);
  for(int n = 0; n < count && done; n++)
  {
    _spot_t *spot = spots + list[n];
    for(int r = 0; r < spot->runs; r++)
    {
      const _run_t *run = runs + spot->first + r;
      for(int x = run->from; x < run->until; x++) spot->tilt += _slope(s, soft, x, run->y);
    }
  }
  dt_free_align(soft);
  return done;
}

static void _measure_all(const _scan_t *s,
                         _spot_t *spot)
{
  const int sign = spot->sign, px = spot->px, py = spot->py;
  const uint8_t kept = sign > 0 ? _KEPT : _KEPT << 1;
  const _whole_t *whole = s->whole;
  const size_t p = _at(s, px, py);
  const double grain = s->grain[p], ground = s->ground[p];
  const double top = spot->top, tall = spot->tall, area = spot->area;

  float other = -1e9f, near = -1e9f, extreme = -1e9f;
  for(int y = MAX(0, py - 20); y <= MIN(whole->height - 1, py + 20); y++)
    for(int x = MAX(0, px - 20); x <= MIN(whole->width - 1, px + 20); x++)
    {
      const size_t i = _at(s, x, y);
      const float zs = (whole->flags[(size_t)whole->width * y + x] & kept) ? 0.0f : s->z[i] * sign;
      near = MAX(near, zs);
      if(abs(x - px) > 10 || abs(y - py) > 10) continue;
      other = MAX(other, -s->z[i] * sign);
      extreme = MAX(extreme, s->ground[i] * sign);
    }

  // the edges that are not its own
  const int w = (whole->width + 1) / 2, h = (whole->height + 1) / 2;
  const int hx = MIN(px / 2, w - 1), hy = MIN(py / 2, h - 1);
  double edges = 0.0;
  for(int y = MAX(0, hy - 7); y <= MIN(h - 1, hy + 7); y++)
    for(int x = MAX(0, hx - 7); x <= MIN(w - 1, hx + 7); x++)
      if(!_near_kept(whole, kept, 2 * x, 2 * y)) edges = MAX(edges, _slope(s, s->image, 2 * x, 2 * y));

  double length, width;
  dt_app_search_shape(area, spot->x, spot->y, spot->xx, spot->yy, spot->xy, &length, &width);
  const double diagonal = hypot(spot->box[2] - spot->box[0], spot->box[3] - spot->box[1]);
  const double sharp = MAX(spot->slope, 1e-3) / MAX(tall, 1.0);
  const double high = MAX(spot->high, 1.0);
  const double tint[3] = { spot->tint[0] / high, spot->tint[1] / high, spot->tint[2] / high };
  const double tints = MAX(MAX(tint[0], tint[1]), tint[2]) - MIN(MIN(tint[0], tint[1]), tint[2]);
  const double line = MAX(spot->line, 0.5), against = MAX(spot->other, 0.5);
  const _sums_t around = _sum_around(s, s->ground, px, py, 20);
  // as floats: what is lost there is in what was learned
  const float mean = around.plain / 1681.0, square = around.square / 1681.0;
  const float relief = sqrtf(MAX(square - mean * mean, 0.0f)) / s->grain[p];
  const double ring = (_sum_around(s, s->gap, px, py, 12).size - _sum_around(s, s->gap, px, py, 4).size) / 544.0;
  const double busy = MAX(_active_around(whole, px, py, 20) - MIN(area, 1681.0), 0.0);
  const double busier = MAX(_active_around(whole, px, py, 60) - MIN(area, 14641.0), 0.0);
  const double light = ground / 255.0, value = (ground + sign * tall) / 255.0;

  const double all[DT_APP_SCAN_MEASURES] = {
    log(top),
    log(tall),
    log(area),
    log(length / width),
    log(diagonal),
    log(area / diagonal),
    area / (length * width),
    log1p(busy),
    log1p(busier),
    log1p(spot->fine),
    log1p(sharp),
    log1p(spot->tilt / area / grain),
    log1p(relief),
    log1p(tints / MAX(fabs(tint[0] + tint[1] + tint[2]) / 3.0, 1.0)),
    light,
    value,
    grain,
    grain / whole->usual_grain,
    log1p(MAX(other, 0.0f)),
    log1p(MAX(other, 0.0f) / top),
    log1p(near / top),
    high / area,
    ring / tall,
    edges / MAX(tall, 1.0) / sharp,
    MIN(MIN(spot->color[0], spot->color[1]), spot->color[2]) / 255.0,
    MAX(MAX(spot->color[0], spot->color[1]), spot->color[2]) / 255.0,
    log1p(near),
    log(line),
    log(line / against),
    light * sign,
    value * sign,
    // a true defect goes out of what the ground does nearby, the edge of an
    // object does not
    CLAMP(sign * (s->image[p] - sign * extreme) / tall, -1.0, 1.0),
  };
  memcpy(spot->measures, all, sizeof(all));
}

/* ---- what is given back ---- */

static void _add_defect(const _run_t *runs,
                        const _spot_t *spot,
                        const float score,
                        GArray *found)
{
  dt_app_defect_t d = { .score = score, .sure = TRUE, .count = 1 };
  d.x = spot->x / spot->area;
  d.y = spot->y / spot->area;
  d.contrast = spot->sign * spot->tall;
  d.radius = sqrt(spot->area / G_PI);
  const double diagonal = hypot(spot->box[2] - spot->box[0], spot->box[3] - spot->box[1]);
  d.length = diagonal;
  memcpy(d.box, spot->box, sizeof(d.box));

  if(diagonal >= 12.0 && diagonal >= 4.0 * (spot->area / diagonal))
  {
    int *pixels = g_new(int, 2 * (size_t)spot->area), n = 0;
    for(int r = 0; r < spot->runs; r++)
    {
      const _run_t *run = runs + spot->first + r;
      for(int x = run->from; x < run->until; x++)
      {
        pixels[n++] = x;
        pixels[n++] = run->y;
      }
    }
    const int count = dt_app_stroke_trace(pixels, n / 2, &d.points, &d.cover);
    if(count) d.count = count;
    g_free(pixels);
  }
  if(d.count == 1)
  {
    d.points = g_new(float, 2);
    d.points[0] = d.x;
    d.points[1] = d.y;
    for(int r = 0; r < spot->runs; r++)
    {
      const _run_t *run = runs + spot->first + r;
      const float far = MAX(fabsf(run->from - d.x), fabsf(run->until - 1 - d.x));
      d.cover = MAX(d.cover, hypotf(far, run->y - d.y));
    }
  }
  d.cover += 0.5f;
  g_array_append_val(found, d);
}

/* ---- the picture, tile after tile ---- */

// where a tile that has to know from to until begins and ends
static void _widen(const int from,
                   const int until,
                   const int size,
                   int *begin,
                   int *end)
{
  *begin = MAX(0, from / TILE_MARGIN - 1) * TILE_MARGIN;
  *end = MIN(size, ((until + TILE_MARGIN - 1) / TILE_MARGIN + 1) * TILE_MARGIN);
  // a last block that is not whole is seen by none but the one that has it
  if(size - *end < TILE_MARGIN) *end = size;
}

// the contrast in what is between those places, that _widen() gave
static gboolean _open_tile(_scan_t *s,
                           const _whole_t *whole,
                           const int left,
                           const int top,
                           const int right,
                           const int bottom)
{
  *s = (_scan_t){ .whole = whole, .left = left, .top = top, .width = right - left,
                  .height = bottom - top };
  s->size = (size_t)s->width * s->height;
  s->image = dt_alloc_align_float(s->size);
  s->ground = dt_alloc_align_float(s->size);
  s->gap = dt_alloc_align_float(s->size);
  s->grain = dt_alloc_align_float(s->size);
  s->z = dt_alloc_align_float(s->size);
  gboolean done = s->image && s->ground && s->gap && s->grain && s->z;
  if(done)
  {
    const _scan_t *t = s;
    DT_OMP_FOR()
    for(int y = 0; y < t->height; y++)
    {
      const uint8_t *const restrict rgb = _row(t, y);
      float *const restrict image = t->image + (size_t)t->width * y;
      for(int x = 0; x < t->width; x++)
        image[x] = 0.299f * rgb[3 * x] + 0.587f * rgb[3 * x + 1] + 0.114f * rgb[3 * x + 2];
    }
    done = dt_app_filter_mean(s->image, s->image, s->width, s->height, 3)
           && _find_ground(s->image, s->ground, s->width, s->height, 2, 9) && _find_grain(s);
  }
  if(done) _find_gap(s);
  return done;
}

static gboolean _measure_tile(_scan_t *tile,
                              const _run_t *run,
                              _spot_t *all,
                              const int *list,
                              const int count,
                              const dt_app_search_watch_t *watch,
                              const float from,
                              const float until)
{
  _scan_t *s = tile;
  const float part = (until - from) / 6.0f;
  if(!s->fine) s->fine = dt_alloc_align_float(s->size);
  if(!s->fine || !_find_fine(s)) return FALSE;
  DT_OMP_PRAGMA(parallel for default(firstprivate) schedule(dynamic, 16)
                num_threads(darktable.num_openmp_threads))
  for(int i = 0; i < count; i++) _measure_shape(s, run, all + list[i]);
  if(!dt_app_search_step(watch, from + part)) return FALSE;
  // the maps that follow take its place
  dt_free_align(s->fine);
  s->fine = NULL;
  for(int c = 0; c < 3; c++)
    if(!_measure_color(s, run, all, list, count, c)
       || !dt_app_search_step(watch, from + (2 + c) * part))
      return FALSE;
  if(!_measure_tilt(s, run, all, list, count) || !dt_app_search_step(watch, from + 5 * part))
    return FALSE;
  DT_OMP_PRAGMA(parallel for default(firstprivate) schedule(dynamic, 16)
                num_threads(darktable.num_openmp_threads))
  for(int i = 0; i < count; i++) _measure_all(s, all + list[i]);
  return TRUE;
}

// from the grain of the pixels, close enough: a copy to sort would take as much
// as the picture
#define GRAIN_BINS (1 << 20)
#define GRAIN_MOST 400.0f

static double _middle_grain(const size_t *count,
                            const size_t size)
{
  size_t below = 0;
  int bin = 0;
  while(bin < GRAIN_BINS - 1 && below + count[bin] <= size / 2) below += count[bin++];
  return MAX(0.7, (bin + 0.5) * GRAIN_MOST / GRAIN_BINS);
}

dt_app_defects_t *dt_app_search_scan_tiled(const uint8_t *rgb,
                                           const int width,
                                           const int height,
                                           const size_t tile_size,
                                           const dt_app_search_watch_t *watch)
{
  // under that size there is no ground to speak of
  if(width < 8 || height < 8) return dt_app_defects_new(g_array_new(FALSE, FALSE, sizeof(dt_app_defect_t)));
  _whole_t p = { .rgb = rgb, .width = width, .height = height, .size = (size_t)width * height,
                 .half_width = width / 2, .half_height = height / 2 };
  const size_t half = (size_t)p.half_width * p.half_height;
  p.bright = dt_alloc_align_float(half);
  p.dark = dt_alloc_align_float(half);
  p.flags = g_try_malloc(p.size);
  size_t *grains = g_new0(size_t, GRAIN_BINS);
  GArray *spots = g_array_new(FALSE, FALSE, sizeof(_spot_t));
  GArray *runs = g_array_new(FALSE, FALSE, sizeof(_run_t));
  GArray *found = g_array_new(FALSE, FALSE, sizeof(dt_app_defect_t));
  gboolean done = p.bright && p.dark && p.flags && dt_app_search_step(watch, 0.0f);

  // the contrast, by bands
  _scan_t s = { 0 };
  int rows = MAX(1, (int)(tile_size / width / TILE_MARGIN)) * TILE_MARGIN;
  if(height <= rows + 2 * TILE_MARGIN) rows = height;
  const gboolean one = rows == height;
  for(int from = 0; from < height && done; from += rows)
  {
    const int until = MIN(height, from + rows);
    int top, bottom;
    _widen(from, until, height, &top, &bottom);
    done = _open_tile(&s, &p, 0, top, width, bottom)
           && dt_app_search_step(watch, 0.45f * (from + 0.7f * (until - from)) / height)
           && _find_lines(&s, &p, from, until);
    if(!done) break;
    _note_contrast(&s, &p, from, until);
    for(size_t i = (size_t)width * (from - top); i < (size_t)width * (until - top); i++)
      grains[MIN(GRAIN_BINS - 1, (int)(s.grain[i] * (GRAIN_BINS / GRAIN_MOST)))]++;
    if(!one) _free_scan(&s);
    done = dt_app_search_step(watch, 0.45f * until / height);
  }
  p.usual_grain = _middle_grain(grains, p.size);
  g_free(grains);
  done = done && _level_lines(&p);
  if(done)
  {
    _find_flags(&p);
    _find_spots(&p, 0, spots, runs);
    _find_spots(&p, 1, spots, runs);
    done = dt_app_search_step(watch, 0.5f);
  }

  // their measures: those that begin in a band together, a very tall one alone
  _spot_t *all = (_spot_t *)spots->data;
  const _run_t *run = (const _run_t *)runs->data;
  const int count = spots->len;
  int *list = g_new(int, count + 1);
  for(int from = 0; from < height && done; from += rows)
  {
    const int until = MIN(height, from + rows);
    int n = 0, tall = 0, lowest = from;
    for(int i = 0; i < count; i++)
    {
      const int *box = all[i].box;
      if(box[1] < from || box[1] >= until) continue;
      if(one || box[3] <= until + MIN(TILE_BELOW, rows))
      {
        list[n++] = i;
        lowest = MAX(lowest, box[3]);
      }
      else
        list[count - ++tall] = i;
    }
    const float begun = 0.5f + 0.45f * from / height, over = 0.5f + 0.45f * until / height;
    if(n)
    {
      int top, bottom;
      _widen(from, MAX(until, lowest), height, &top, &bottom);
      done = (one || _open_tile(&s, &p, 0, top, width, bottom))
             && _measure_tile(&s, run, all, list, n, watch, begun, over);
      _free_scan(&s);
    }
    for(int i = count - tall; i < count && done; i++)
    {
      const int *box = all[list[i]].box;
      int left, right, top, bottom;
      _widen(box[0], box[2], width, &left, &right);
      _widen(box[1], box[3], height, &top, &bottom);
      done = _open_tile(&s, &p, left, top, right, bottom)
             && _measure_tile(&s, run, all, list + i, 1, watch, over, over);
      _free_scan(&s);
    }
    done = done && dt_app_search_step(watch, over);
  }
  g_free(list);
  _free_scan(&s);
  dt_free_align(p.bright);
  dt_free_align(p.dark);
  g_free(p.flags);

  const float least = dt_app_search_scan_threshold(1.0f);
  for(int i = 0; i < count && done; i++)
  {
    if(all[i].measures[DT_APP_SCAN_MEASURES - 1] <= BEYOND) continue;
    const float score = dt_app_search_score(dt_app_scan_weights, all[i].measures,
                                            DT_APP_SCAN_MEASURES, DT_APP_SCAN_BIAS);
    if(score < least) continue;
    if(!(i % 256)) done = dt_app_search_step(watch, 0.95f + 0.05f * i / count);
    _add_defect(run, all + i, score, found);
  }
  g_array_free(spots, TRUE);
  g_array_free(runs, TRUE);
  if(done) return dt_app_defects_new(found);
  dt_app_defects_clear(found);
  return NULL;
}

dt_app_defects_t *dt_app_search_scan(const uint8_t *rgb,
                                     const int width,
                                     const int height,
                                     const dt_app_search_watch_t *watch)
{
  return dt_app_search_scan_tiled(rgb, width, height, TILE_SIZE, watch);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
