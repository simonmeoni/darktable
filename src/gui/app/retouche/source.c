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

#include "gui/app/retouche/source.h"
#include "common/darktable.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// enough to judge a place; a large defect is only looked at more loosely
#define MAX_LOOKED 900
#define DIRECTIONS 40
#define SECTORS 64
#define HOURS 12
#define BLOCK 8

typedef struct _spots_t
{
  int *at; // x, y of pixels of the map, and the part of the seam they are in
  int count;
} _spots_t;

typedef struct _near_t
{
  const dt_app_source_map_t *map;
  uint8_t *defect;   // 1 in the defect
  float *fine;       // what is left of the light once blurred
  _spots_t inside, around;
  float light_dev;   // of the light around the defect
  float grain;       // and of its grain, or of the edges that cross it
  float film;        // the grain the photo has everywhere
  struct _heal_t *heal; // NULL for a clone: its light is copied as it is
} _near_t;

#define NOWHERE G_MININT

// what darktable will compute once a source is chosen, on the pixels of the map
typedef struct _heal_t
{
  int count;
  int *at;            // x, y, the part they are in
  int (*next)[4];     // their neighbors: one of them, -1 - a pixel of the map, NOWHERE
  float *linear;      // the map in linear light, where the difference is added
  float (*low)[3], (*high)[3]; // what is seen around, per part
  int parts;
  int smooth;          // how many times the result is, as much as low and high are
  float *add, *result; // 3 per pixel
  float uneven;        // how much the change of the source varies inside, in the part
                       // where it does most, by as much as it is seen there
} _heal_t;

static float _light(const float *rgb)
{
  return 0.25f * rgb[0] + 0.6f * rgb[1] + 0.15f * rgb[2];
}

static float _linear(const float seen)
{
  return powf(MAX(0.0f, seen), 2.2f);
}

static float _seen(const float linear)
{
  return powf(CLAMPS(linear, 0.0f, 1.0f), 1.0f / 2.2f);
}

// one pixel of what the defect takes and of what is around it
typedef struct _place_t
{
  float distance; // to the line
  float along;    // where on the line, in pixels from its beginning
  gboolean left;  // the side of it
} _place_t;

// which of the parts of the line it is beside
static int _part(const _place_t *place,
                 const float length,
                 const int parts)
{
  return MIN(parts - 1, (int)(place->along / MAX(length, 1e-3f) * parts));
}

// the places up to out from the line. Only looks near each of its lengths: a
// scratch may cross a map of a million pixels
static float _places(const float *points,
                     const int count,
                     const float out,
                     const int left,
                     const int top,
                     const int width,
                     const int height,
                     _place_t *places)
{
  for(size_t k = 0; k < (size_t)width * height; k++) places[k] = (_place_t){ .distance = FLT_MAX };
  float before = 0.0f;
  for(int i = 0; i < MAX(1, count - 1); i++)
  {
    const float px = points[2 * i] - left, py = points[2 * i + 1] - top;
    const float bx = count > 1 ? points[2 * i + 2] - points[2 * i] : 0.0f;
    const float by = count > 1 ? points[2 * i + 3] - points[2 * i + 1] : 0.0f;
    const float square = bx * bx + by * by, length = sqrtf(square);
    const int x1 = MIN(width - 1, (int)ceilf(px + MAX(0.0f, bx) + out));
    const int y1 = MIN(height - 1, (int)ceilf(py + MAX(0.0f, by) + out));
    for(int y = MAX(0, (int)(py + MIN(0.0f, by) - out)); y <= y1; y++)
      for(int x = MAX(0, (int)(px + MIN(0.0f, bx) - out)); x <= x1; x++)
      {
        const float ax = x - px, ay = y - py;
        const float t = square > 0.0f ? CLAMPS((ax * bx + ay * by) / square, 0.0f, 1.0f) : 0.0f;
        const float d = hypotf(ax - t * bx, ay - t * by);
        _place_t *at = places + (size_t)y * width + x;
        if(d < at->distance)
          *at = (_place_t){ d, before + t * length, ax * by - ay * bx > 0.0f };
      }
    before += length;
  }
  return before;
}

// keeps one pixel out of several, evenly
static void _thin(_spots_t *s)
{
  if(s->count <= MAX_LOOKED) return;
  for(int i = 0; i < MAX_LOOKED; i++)
  {
    const int from = (int)((int64_t)i * s->count / MAX_LOOKED);
    memmove(s->at + 3 * i, s->at + 3 * from, 3 * sizeof(int));
  }
  s->count = MAX_LOOKED;
}

// light minus its mean over 5 x 5: grain, dust and edges, not the slow changes
static void _fine(const dt_app_source_map_t *map,
                  float *fine)
{
  const int w = map->width, h = map->height;
  DT_OMP_FOR()
  for(int y = 0; y < h; y++)
    for(int x = 0; x < w; x++)
    {
      float sum = 0.0f;
      int n = 0;
      for(int j = MAX(0, y - 2); j <= MIN(h - 1, y + 2); j++)
        for(int i = MAX(0, x - 2); i <= MIN(w - 1, x + 2); i++)
        {
          const size_t k = (size_t)j * w + i;
          if(map->state[k] == DT_APP_SOURCE_OUTSIDE) continue;
          sum += _light(map->rgb + 3 * k);
          n++;
        }
      const size_t k = (size_t)y * w + x;
      fine[k] = n ? _light(map->rgb + 3 * k) - sum / n : 0.0f;
    }
}

static int _by_value(const void *a,
                     const void *b)
{
  const float d = *(const float *)a - *(const float *)b;
  return (d > 0.0f) - (d < 0.0f);
}

// what most of the values stay under: a defect that goes out of its circle
// must not count as grain
static float _usual(float *values,
                    const int count)
{
  if(!count) return 0.0f;
  qsort(values, count, sizeof(float), _by_value);
  return values[count / 2] * 1.4826f;
}

static void _heal_free(_heal_t *h)
{
  if(!h) return;
  free(h->at);
  free(h->next);
  free(h->linear);
  free(h->low);
  free(h->high);
  free(h->add);
  free(h->result);
  free(h);
}

// darktable copies the source plus the difference at the edge, smoothed inside.
// It does so in linear light: a dark source plus a negative difference falls
// below black, which nothing in the colors the eye sees tells
static void _heal(const _near_t *n,
                  const int dx,
                  const int dy)
{
  const dt_app_source_map_t *map = n->map;
  _heal_t *h = n->heal;
  const int w = map->width, tall = map->height;
  float sum[3] = { 0.0f };
  int known = 0;
  for(int i = 0; i < h->count; i++)
    for(int j = 0; j < 4; j++)
    {
      const int k = -1 - h->next[i][j];
      if(h->next[i][j] >= 0 || h->next[i][j] == NOWHERE) continue;
      const int x = k % w + dx, y = k / w + dy;
      if(x < 0 || y < 0 || x >= w || y >= tall) continue;
      for(int c = 0; c < 3; c++) sum[c] += h->linear[3 * k + c] - h->linear[3 * (y * w + x) + c];
      known++;
    }
  for(int i = 0; i < h->count; i++)
    for(int c = 0; c < 3; c++) h->add[3 * i + c] = known ? sum[c] / known : 0.0f;

  for(int step = 0; step < 24; step++)
    for(int i = 0; i < h->count; i++)
    {
      float mean[3] = { 0.0f };
      int count = 0;
      for(int j = 0; j < 4; j++)
      {
        const int next = h->next[i][j];
        if(next >= 0)
          for(int c = 0; c < 3; c++) mean[c] += h->add[3 * next + c];
        else
        {
          if(next == NOWHERE) continue;
          const int k = -1 - next, x = k % w + dx, y = k / w + dy;
          if(x < 0 || y < 0 || x >= w || y >= tall) continue;
          for(int c = 0; c < 3; c++) mean[c] += h->linear[3 * k + c] - h->linear[3 * (y * w + x) + c];
        }
        count++;
      }
      if(!count) continue;
      for(int c = 0; c < 3; c++)
        h->add[3 * i + c] += 1.7f * (mean[c] / count - h->add[3 * i + c]);
    }

  float mean[SECTORS][3] = { { 0.0f } }, square[SECTORS] = { 0.0f }, light[SECTORS] = { 0.0f };
  int count[SECTORS] = { 0 };
  for(int i = 0; i < h->count; i++)
  {
    const int part = h->at[3 * i + 2];
    const int x = CLAMP(h->at[3 * i] + dx, 0, w - 1), y = CLAMP(h->at[3 * i + 1] + dy, 0, tall - 1);
    for(int c = 0; c < 3; c++)
    {
      const size_t s = 3 * (y * w + x) + c;
      const float v = _seen(h->linear[s] + h->add[3 * i + c]), d = v - map->rgb[s];
      h->result[3 * i + c] = v;
      mean[part][c] += d;
      square[part] += d * d;
    }
    light[part] += _light(h->result + 3 * i);
    count[part]++;
  }
  h->uneven = 0.0f;
  for(int i = 0; i < h->parts; i++)
  {
    if(!count[i]) continue;
    float v = square[i] / count[i];
    for(int c = 0; c < 3; c++) v -= (mean[i][c] / count[i]) * (mean[i][c] / count[i]);
    v = sqrtf(MAX(0.0f, v / 3.0f));
    // a grain added to a grain is nothing more, and the same change is seen
    // more in the dark
    if(v > 0.9f * n->film)
      h->uneven = MAX(h->uneven, v / (1.0f + 2.0f * light[i] / count[i]));
  }
  // a spot is seen, not the grain
  for(int step = 0; step < h->smooth; step++)
  {
    for(int i = 0; i < h->count; i++)
      for(int c = 0; c < 3; c++)
      {
        float total = h->result[3 * i + c];
        int near = 1;
        for(int j = 0; j < 4; j++)
        {
          const int next = h->next[i][j];
          if(next == NOWHERE) continue;
          total += next >= 0 ? h->result[3 * next + c] : map->rgb[3 * (-1 - next) + c];
          near++;
        }
        h->add[3 * i + c] = total / near;
      }
    float *swap = h->add;
    h->add = h->result;
    h->result = swap;
  }
}

// how far the result of the source goes out of what is seen around, in the part
// where it does most: a black spot on lit water
static float _beyond(const _near_t *n)
{
  const _heal_t *h = n->heal;
  float out[SECTORS] = { 0.0f };
  int count[SECTORS] = { 0 };
  for(int i = 0; i < h->count; i++)
  {
    const int part = h->at[3 * i + 2];
    float most = 0.0f;
    for(int c = 0; c < 3; c++)
    {
      const float v = h->result[3 * i + c];
      most = MAX(most, MAX(h->low[part][c] - v, v - h->high[part][c]));
    }
    out[part] += most * most;
    count[part]++;
  }
  float worst = 0.0f;
  for(int i = 0; i < h->parts; i++)
    if(count[i]) worst = MAX(worst, out[i] / count[i]);
  return sqrtf(worst);
}

// FALSE: not to be copied. The cost says how much it would be seen: the seam,
// the change of light, another grain, an edge or a spot in what is copied.
// worst: how much the part of the seam that fits least differs, which the mean
// of the whole hides: a roof on a skyline, a notch in an edge
static gboolean _look(const _near_t *n,
                      const int dx,
                      const int dy,
                      const gboolean exact,
                      float *cost,
                      float *worst)
{
  const dt_app_source_map_t *map = n->map;
  const int w = map->width, h = map->height;

  float light = 0.0f, light2 = 0.0f, fine2 = 0.0f, peak = 0.0f;
  for(int i = 0; i < n->inside.count; i++)
  {
    const int x = n->inside.at[3 * i] + dx, y = n->inside.at[3 * i + 1] + dy;
    if(x < 0 || y < 0 || x >= w || y >= h) return FALSE;
    const size_t k = (size_t)y * w + x;
    if(map->state[k] || n->defect[k]) return FALSE;
    const float l = _light(map->rgb + 3 * k);
    light += l;
    light2 += l * l;
    fine2 += n->fine[k] * n->fine[k];
    peak = MAX(peak, fabsf(n->fine[k]));
  }
  light /= n->inside.count;
  const float dev = sqrtf(MAX(0.0f, light2 / n->inside.count - light * light));
  const float grain = sqrtf(fine2 / n->inside.count);

  float mean[3] = { 0.0f }, square = 0.0f;
  float part[SECTORS][3] = { { 0.0f } };
  int part_count[SECTORS] = { 0 };
  int count = 0;
  for(int i = 0; i < n->around.count; i++)
  {
    const int x = n->around.at[3 * i], y = n->around.at[3 * i + 1];
    const int sx = x + dx, sy = y + dy;
    if(sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
    const size_t k = (size_t)y * w + x, s = (size_t)sy * w + sx;
    if(map->state[s] || n->defect[s]) continue;
    const int sector = n->around.at[3 * i + 2];
    for(int c = 0; c < 3; c++)
    {
      const float d = map->rgb[3 * k + c] - map->rgb[3 * s + c];
      mean[c] += d;
      part[sector][c] += d;
      square += d * d;
    }
    part_count[sector]++;
    count++;
  }
  // its surroundings are out of the photo, or are the defect itself
  if(count < MAX(3, n->around.count / 3)) return FALSE;
  float shift = 0.0f;
  for(int c = 0; c < 3; c++) shift += (mean[c] / count) * (mean[c] / count) / 3.0f;
  const float seam = sqrtf(MAX(0.0f, square / (3 * count) - shift));
  shift = sqrtf(shift);

  *worst = 0.0f;
  for(int i = 0; i < SECTORS; i++)
  {
    if(part_count[i] < 4) continue;
    float g = 0.0f;
    for(int c = 0; c < 3; c++)
    {
      const float d = part[i][c] / part_count[i] - (exact ? 0.0f : mean[c] / count);
      g += d * d / 3.0f;
    }
    *worst = MAX(*worst, sqrtf(g));
  }

  // two grains side by side differ by more than each of them
  const float grain_seam = MIN(n->grain, n->film);
  *cost = MAX(0.0f, seam - grain_seam) + (exact ? 1.0f : 0.25f) * shift
    + 1.5f * fabsf(grain - n->grain) + 0.5f * MAX(0.0f, dev - n->light_dev)
    + 0.5f * MAX(0.0f, peak - 4.5f * n->grain - 0.01f)
    + 0.1f * (1.0f - (float)count / n->around.count);
  return TRUE;
}

// how much what is around the disc differs from its source, once the difference
// that grows evenly from one side to the other is taken away: healing hides that
// one. By as much as the surroundings differ from one side to the other: a line
// that does not meet its other half, on a photo that has nothing else there
static float _broken(const _near_t *n,
                     const int dx,
                     const int dy)
{
  const dt_app_source_map_t *map = n->map;
  const int w = map->width, h = map->height;
  float seen[HOURS][3] = { { 0.0f } }, apart[HOURS][3] = { { 0.0f } };
  int count[HOURS] = { 0 };
  for(int i = 0; i < n->around.count; i++)
  {
    const int x = n->around.at[3 * i], y = n->around.at[3 * i + 1], part = n->around.at[3 * i + 2];
    const int sx = x + dx, sy = y + dy;
    if(sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
    const size_t k = (size_t)y * w + x, s = (size_t)sy * w + sx;
    if(map->state[s] || n->defect[s]) continue;
    for(int c = 0; c < 3; c++)
    {
      seen[part][c] += map->rgb[3 * k + c];
      apart[part][c] += map->rgb[3 * k + c] - map->rgb[3 * s + c];
    }
    count[part]++;
  }
  float most = 0.0f, own = 0.0f;
  float rest[HOURS] = { 0.0f }, differs[HOURS] = { 0.0f };
  for(int c = 0; c < 3; c++)
  {
    float mean = 0.0f, mean_seen = 0.0f, across = 0.0f, down = 0.0f;
    int known = 0;
    for(int i = 0; i < HOURS; i++)
    {
      if(count[i] < 4) continue;
      mean += apart[i][c] / count[i];
      mean_seen += seen[i][c] / count[i];
      known++;
    }
    if(!known) return 0.0f;
    mean /= known;
    mean_seen /= known;
    for(int i = 0; i < HOURS; i++)
    {
      if(count[i] < 4) continue;
      const float angle = 2.0f * (float)M_PI * (i + 0.5f) / HOURS;
      across += 2.0f * (apart[i][c] / count[i] - mean) * cosf(angle) / known;
      down += 2.0f * (apart[i][c] / count[i] - mean) * sinf(angle) / known;
    }
    for(int i = 0; i < HOURS; i++)
    {
      if(count[i] < 4) continue;
      const float angle = 2.0f * (float)M_PI * (i + 0.5f) / HOURS;
      const float r = apart[i][c] / count[i] - mean - across * cosf(angle) - down * sinf(angle);
      const float o = seen[i][c] / count[i] - mean_seen;
      rest[i] += r * r / 3.0f;
      differs[i] += o * o / 3.0f;
    }
  }
  for(int i = 0; i < HOURS; i++)
  {
    most = MAX(most, rest[i]);
    own = MAX(own, differs[i]);
  }
  return sqrtf(most) / (sqrtf(own) + 0.03f);
}

static int _by_cost(const void *a,
                    const void *b)
{
  const dt_app_source_t *s = a, *t = b;
  if(s->cost != t->cost) return s->cost < t->cost ? -1 : 1;
  // qsort() may order equals as it likes: the same defect has the same source
  if(s->dy != t->dy) return s->dy < t->dy ? -1 : 1;
  return (s->dx > t->dx) - (s->dx < t->dx);
}

// a grain is everywhere, an edge is not: what the calm parts of the map have.
// Around the defect only, a roof would pass for a grain, and excuse anything
static float _film(const _near_t *n)
{
  const dt_app_source_map_t *map = n->map;
  const int across = map->width / BLOCK, down = map->height / BLOCK;
  float *blocks = malloc(sizeof(float) * MAX(1, across * down));
  if(!blocks) return 0.0f;
  int count = 0;
  for(int j = 0; j < down; j++)
    for(int i = 0; i < across; i++)
    {
      float square = 0.0f;
      int known = 0;
      for(int y = BLOCK * j; y < BLOCK * (j + 1); y++)
        for(int x = BLOCK * i; x < BLOCK * (i + 1); x++)
        {
          const size_t k = (size_t)y * map->width + x;
          if(map->state[k]) continue;
          square += n->fine[k] * n->fine[k];
          known++;
        }
      if(known > BLOCK * BLOCK / 2) blocks[count++] = sqrtf(square / known);
    }
  float film = 0.0f;
  if(count)
  {
    qsort(blocks, count, sizeof(float), _by_value);
    film = blocks[count / 5];
  }
  free(blocks);
  return film;
}

// what _heal() needs. places: those of the box of width x height at left, top
static void _heal_prepare(_near_t *n,
                          const _place_t *places,
                          const int left,
                          const int top,
                          const int width,
                          const int height,
                          const float radius,
                          const float ring,
                          const float length,
                          const int parts)
{
  const dt_app_source_map_t *map = n->map;
  const int w = map->width;
  const size_t area = (size_t)width * height, size = (size_t)w * map->height;
  _heal_t *h = n->heal = calloc(1, sizeof(_heal_t));
  if(!h) return;
  h->parts = parts;
  h->at = malloc(sizeof(int) * 3 * area);
  h->next = malloc(sizeof(*h->next) * area);
  h->linear = malloc(sizeof(float) * 3 * size);
  h->low = malloc(sizeof(*h->low) * parts);
  h->high = malloc(sizeof(*h->high) * parts);
  int *number = malloc(sizeof(int) * area);
  float *values = malloc(sizeof(float) * area), *blurred = malloc(sizeof(float) * area);
  if(!h->at || !h->next || !h->linear || !h->low || !h->high || !number || !values || !blurred) goto failed;

  DT_OMP_FOR()
  for(size_t k = 0; k < 3 * size; k++) h->linear[k] = _linear(map->rgb[k]);

  for(size_t p = 0; p < area; p++)
  {
    number[p] = -1;
    if(places[p].distance > radius) continue;
    number[p] = h->count;
    int *at = h->at + 3 * h->count++;
    at[0] = left + p % width;
    at[1] = top + p / width;
    at[2] = _part(places + p, length, parts);
  }
  for(int i = 0; i < h->count; i++)
  {
    static const int side[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    for(int j = 0; j < 4; j++)
    {
      const int x = h->at[3 * i] + side[j][0], y = h->at[3 * i + 1] + side[j][1];
      int next = NOWHERE;
      if(x >= left && y >= top && x < left + width && y < top + height)
      {
        const int k = number[(size_t)(y - top) * width + x - left];
        if(k >= 0)
          next = k;
        else if(!map->state[(size_t)y * w + x])
          next = -1 - (y * w + x);
      }
      h->next[i][j] = next;
    }
  }

  h->smooth = CLAMP((int)(0.1f * radius * radius), 1, 8);
  for(int c = 0; c < 3; c++)
  {
    for(size_t p = 0; p < area; p++)
      values[p] = map->rgb[3 * ((top + p / width) * w + left + p % width) + c];
    for(int step = 0; step < h->smooth; step++)
    {
      for(int y = 0; y < height; y++)
        for(int x = 0; x < width; x++)
        {
          const size_t p = (size_t)y * width + x;
          blurred[p] = 0.2f * (values[p] + values[x ? p - 1 : p] + values[x < width - 1 ? p + 1 : p]
                               + values[y ? p - width : p] + values[y < height - 1 ? p + width : p]);
        }
      float *swap = values;
      values = blurred;
      blurred = swap;
    }
    for(int part = 0; part < parts; part++)
    {
      h->low[part][c] = 1.0f;
      h->high[part][c] = 0.0f;
    }
    for(size_t p = 0; p < area; p++)
    {
      const size_t k = (top + p / width) * w + left + p % width;
      if(places[p].distance <= radius + 1.0f || places[p].distance > radius + ring || map->state[k]) continue;
      const int part = _part(places + p, length, parts);
      for(int i = MAX(0, part - 1); i <= MIN(parts - 1, part + 1); i++)
      {
        h->low[i][c] = MIN(h->low[i][c], values[p]);
        h->high[i][c] = MAX(h->high[i][c], values[p]);
      }
    }
  }
  // nothing is known around: nothing is beyond it
  for(int part = 0; part < parts; part++)
    for(int c = 0; c < 3; c++)
      if(h->low[part][c] > h->high[part][c])
      {
        h->low[part][c] = 0.0f;
        h->high[part][c] = 1.0f;
      }

  h->add = malloc(sizeof(float) * 3 * MAX(1, h->count));
  h->result = malloc(sizeof(float) * 3 * MAX(1, h->count));
  free(number);
  free(values);
  free(blurred);
  if(h->count && h->add && h->result) return;
  number = NULL;
  values = blurred = NULL;

failed:
  free(number);
  free(values);
  free(blurred);
  _heal_free(h);
  n->heal = NULL;
}

static gboolean _prepare(_near_t *n,
                         const float *points,
                         const int count,
                         const float radius,
                         const gboolean exact)
{
  const dt_app_source_map_t *map = n->map;
  const int w = map->width, h = map->height;
  const float ring = MAX(2.5f, 0.5f * radius);
  // on a small map the defect spreads a little out of its circle: what touches
  // it is neither copied nor compared
  const float gap = 1.0f;

  float x0 = FLT_MAX, y0 = FLT_MAX, x1 = -FLT_MAX, y1 = -FLT_MAX;
  for(int i = 0; i < count; i++)
  {
    x0 = MIN(x0, points[2 * i]);
    x1 = MAX(x1, points[2 * i]);
    y0 = MIN(y0, points[2 * i + 1]);
    y1 = MAX(y1, points[2 * i + 1]);
  }
  const float out = MAX(radius, 0.75f) + gap + MAX(ring, radius) + 1.0f;
  const int left = CLAMP((int)(x0 - out), 0, w), right = CLAMP((int)ceilf(x1 + out) + 1, 0, w);
  const int top = CLAMP((int)(y0 - out), 0, h), bottom = CLAMP((int)ceilf(y1 + out) + 1, 0, h);
  if(right <= left || bottom <= top) return FALSE;

  const size_t area = (size_t)(right - left) * (bottom - top);
  n->inside.at = malloc(sizeof(int) * 3 * area);
  n->around.at = malloc(sizeof(int) * 3 * area);
  _place_t *places = malloc(sizeof(_place_t) * area);
  if(!n->inside.at || !n->around.at || !places)
  {
    free(places);
    return FALSE;
  }

  // the parts of what is around: like the hours of a clock around a disc, the
  // lengths of each side along a line
  const float length = _places(points, count, out, left, top, right - left, bottom - top, places);
  const int parts = count > 1 ? CLAMP((int)(length / (3.0f * radius)), 1, SECTORS / 2) : HOURS;

  // what is around is judged without the other defects, unless there is hardly
  // anything else
  int ring_size = 0;
  for(int dirty = FALSE; dirty <= TRUE; dirty++)
  {
    n->inside.count = n->around.count = ring_size = 0;
    for(int y = top; y < bottom; y++)
      for(int x = left; x < right; x++)
      {
        const _place_t *place = places + (size_t)(y - top) * (right - left) + x - left;
        const float d = place->distance;
        const size_t k = (size_t)y * w + x;
        _spots_t *s = NULL;
        if(d <= MAX(radius, 0.75f))
        {
          n->defect[k] = 1;
          s = &n->inside;
        }
        else if(d > radius + gap && d <= radius + gap + ring)
        {
          ring_size++;
          if(!map->state[k] || (dirty && map->state[k] == DT_APP_SOURCE_DIRTY)) s = &n->around;
        }
        if(!s) continue;
        int *at = s->at + 3 * s->count;
        at[0] = x;
        at[1] = y;
        at[2] = count > 1 ? 2 * _part(place, length, parts) + place->left
          : (int)((atan2f(y - points[1], x - points[0]) / (2.0f * (float)M_PI) + 0.5f) * parts) % parts;
        s->count++;
      }
    if(3 * n->around.count > ring_size) break;
  }
  if(!exact)
    _heal_prepare(n, places, left, top, right - left, bottom - top,
                  // on such large pixels the defect goes out of its circle: the edge
                  // of the healing is a little farther
                  MAX(radius, 0.75f) + (radius < 2.3f ? gap : 0.0f), MAX(ring, radius), length,
                  count > 1 ? parts : 1);
  free(places);
  if(!n->inside.count || !n->around.count) return FALSE;
  _thin(&n->inside);
  _thin(&n->around);

  float light = 0.0f, light2 = 0.0f;
  float *fine = malloc(sizeof(float) * n->around.count);
  if(!fine) return FALSE;
  for(int i = 0; i < n->around.count; i++)
  {
    const size_t k = (size_t)n->around.at[3 * i + 1] * w + n->around.at[3 * i];
    const float l = _light(map->rgb + 3 * k);
    light += l;
    light2 += l * l;
    fine[i] = fabsf(n->fine[k]);
  }
  light /= n->around.count;
  n->light_dev = sqrtf(MAX(0.0f, light2 / n->around.count - light * light));
  n->grain = _usual(fine, n->around.count);
  free(fine);
  return TRUE;
}

int dt_app_source_find(const dt_app_source_map_t *map,
                       const float *points,
                       const int count,
                       const float radius,
                       const gboolean exact,
                       dt_app_source_t *sources,
                       const int max)
{
  if(!points || count < 1 || max < 1 || map->width < 3 || map->height < 3) return 0;
  const size_t size = (size_t)map->width * map->height;
  _near_t n = { .map = map };
  n.defect = calloc(size, 1);
  n.fine = malloc(sizeof(float) * size);

  // from just beside the defect to the ends of the map, in steps that grow
  const float nearest = MAX(2.0f * radius + 1.0f, 3.0f);
  const float farthest = hypotf(map->width, map->height);
  // a long line crosses many things: a step aside is what fits most of them
  const float pull = count > 1 ? 0.03f : 0.004f;
  int rings = 1;
  for(float d = nearest; d < farthest; d *= 1.18f) rings++;
  dt_app_source_t *found = malloc(sizeof(dt_app_source_t) * rings * DIRECTIONS);
  int n_found = 0, kept = 0;

  if(n.defect && n.fine && found)
  {
    _fine(map, n.fine);
    n.film = _film(&n);
    if(_prepare(&n, points, count, radius, exact))
    {
      float d = nearest;
      for(int r = 0; r < rings; r++, d *= 1.18f)
        for(int a = 0; a < DIRECTIONS; a++)
        {
          const float angle = 2.0f * (float)M_PI * a / DIRECTIONS;
          const int dx = lroundf(d * cosf(angle)), dy = lroundf(d * sinf(angle));
          float cost, worst;
          if(!_look(&n, dx, dy, exact, &cost, &worst)) continue;
          // of two that look the same, the near one: light and focus change
          // slowly over a photo
          cost += pull * (d - nearest) / (d + 4.0f * nearest);
          found[n_found++] = (dt_app_source_t){ .dx = dx, .dy = dy, .cost = cost };
        }
      qsort(found, n_found, sizeof(dt_app_source_t), _by_cost);

      // the best ones are refined to the pixel: a line must meet its other half
      for(int i = 0; i < n_found && i < 24; i++)
      {
        const dt_app_source_t from = found[i];
        const int reach = MAX(1, (int)(0.12f * hypotf(from.dx, from.dy)));
        for(int step = MAX(1, reach / 2); step; step /= 2)
        {
          const dt_app_source_t at = found[i];
          for(int j = -1; j <= 1; j++)
            for(int k = -1; k <= 1; k++)
            {
              float cost, worst;
              const int dx = at.dx + k * step, dy = at.dy + j * step;
              if((!j && !k) || !_look(&n, dx, dy, exact, &cost, &worst)) continue;
              const float far = hypotf(dx, dy);
              cost += pull * MAX(0.0f, far - nearest) / (far + 4.0f * nearest);
              if(cost < found[i].cost)
                found[i] = (dt_app_source_t){ .dx = dx, .dy = dy, .cost = cost };
            }
        }
      }
      qsort(found, n_found, sizeof(dt_app_source_t), _by_cost);

      if(n.heal)
      {
        const int tried = MIN(n_found, CLAMP(40000 / n.heal->count, 16, 80));
        for(int i = 0; i < tried; i++)
        {
          _heal(&n, found[i].dx, found[i].dy);
          found[i].cost += 2.0f * _beyond(&n);
        }
        // those that were not tried stay after them
        float last = 0.0f;
        for(int i = 0; i < tried; i++) last = MAX(last, found[i].cost);
        for(int i = tried; i < n_found; i++) found[i].cost += last;
        qsort(found, n_found, sizeof(dt_app_source_t), _by_cost);
      }

      const float apart = MAX(radius, 2.0f);
      // of the many parts of a line, one goes a little out by chance
      const float beyond = MAX(count > 1 ? 0.009f : 0.0045f, 0.35f * n.film);
      for(int i = 0; i < n_found && kept < max; i++)
      {
        gboolean new = TRUE;
        for(int j = 0; j < kept && new; j++)
          new = hypotf(found[i].dx - sources[j].dx, found[i].dy - sources[j].dy) >= apart;
        if(!new) continue;
        sources[kept] = found[i];
        if(n.heal)
        {
          _heal(&n, found[i].dx, found[i].dy);
          const float broken = count == 1 ? _broken(&n, found[i].dx, found[i].dy) : 0.0f;
          // a little of both is as visible as much of one
          sources[kept].doubt = n.heal->uneven > 0.0205f || _beyond(&n) > beyond
            || broken > 0.65f || (n.heal->uneven > 0.0168f && broken > 0.38f);
        }
        else
        {
          float cost, worst;
          _look(&n, found[i].dx, found[i].dy, exact, &cost, &worst);
          sources[kept].doubt = cost + worst > 0.06f + 2.0f * n.film;
        }
        kept++;
      }
    }
  }
  _heal_free(n.heal);
  free(n.defect);
  free(n.fine);
  free(n.inside.at);
  free(n.around.at);
  free(found);
  return kept;
}

/* ---- the area of a click ---- */

// a square moved over the map: the darkest or the lightest place under it
static void _extreme(const float *from,
                     float *to,
                     const int width,
                     const int height,
                     const int reach,
                     const gboolean most,
                     float *row)
{
  for(int pass = 0; pass < 2; pass++)
  {
    const int length = pass ? height : width, lines = pass ? width : height;
    const int step = pass ? width : 1, next = pass ? 1 : width;
    const float *source = pass ? to : from;
    for(int k = 0; k < lines; k++)
    {
      for(int i = 0; i < length; i++) row[i] = source[(size_t)k * next + (size_t)i * step];
      for(int i = 0; i < length; i++)
      {
        float v = row[i];
        for(int j = MAX(0, i - reach); j <= MIN(length - 1, i + reach); j++)
          v = most ? MAX(v, row[j]) : MIN(v, row[j]);
        to[(size_t)k * next + (size_t)i * step] = v;
      }
    }
  }
}

#define OTHERS 32

/* the part of light that is a spot smaller than the square: what is left of it
   once it was worn away and grown again. An edge or a slope leaves nothing. */
static void _spots(const float *light,
                   float *spots,
                   float *work,
                   float *row,
                   const int width,
                   const int height,
                   const int reach,
                   const gboolean bright)
{
  const size_t size = (size_t)width * height;
  _extreme(light, work, width, height, reach, !bright, row);
  _extreme(work, spots, width, height, reach, bright, row);
  for(size_t k = 0; k < size; k++) spots[k] = fabsf(light[k] - spots[k]);
}

// a pixel of a spot
typedef struct _spot_t
{
  float away; // from the place clicked
  gboolean clicked;
} _spot_t;

// a spot is on the edge, or the clicked one is not all inside
static gboolean _on_edge(const _spot_t *of,
                         const int count,
                         const float full,
                         const float edge,
                         const float margin,
                         const float room)
{
  // the heal reads its border just inside the edge: the spots around may be
  // nearer to it than the clicked one. Never under it: once exported at its
  // full size, the photo would have them spread over the area
  const float shift = 0.675f * margin;
  const float inside = full - shift - 1.225f * room;
  const float outside = edge + MAX(0.25f * margin, 1.225f * room - shift);
  for(int k = 0; k < count; k++)
    if(of[k].away > inside && (of[k].away < outside || of[k].clicked)) return TRUE;
  return FALSE;
}

// marks the spot that start is a part of; middle, if not NULL: the middle of it
static void _grow(const float *spots,
                  uint8_t *marks,
                  int *todo,
                  const int width,
                  const int height,
                  const int start,
                  float *middle)
{
  float sx = 0.0f, sy = 0.0f;
  int left = 1, count = 0;
  todo[0] = start;
  marks[start] = 1;
  while(left)
  {
    const int k = todo[--left], i = k % width, j = k / width;
    sx += i;
    sy += j;
    count++;
    const int next[4] = { i ? k - 1 : -1, i < width - 1 ? k + 1 : -1, j ? k - width : -1,
                          j < height - 1 ? k + width : -1 };
    for(int n = 0; n < 4; n++)
      if(next[n] >= 0 && !marks[next[n]] && spots[next[n]] > 0.0f)
      {
        marks[next[n]] = 1;
        todo[left++] = next[n];
      }
  }
  if(!middle) return;
  middle[0] = sx / count;
  middle[1] = sy / count;
}

// a radius of full takes a spot that the one asked for does not
static gboolean _takes(const float *middles,
                       const int count,
                       const float x,
                       const float y,
                       const float asked,
                       const float full)
{
  for(int i = 0; i < count; i++)
  {
    const float d = hypotf(middles[2 * i] - x, middles[2 * i + 1] - y);
    if(d > asked && d <= full) return TRUE;
  }
  return FALSE;
}

static gboolean _is_done(const float *done,
                         const int count,
                         const float x,
                         const float y)
{
  for(int i = 0; i < count; i++)
    if(hypotf(done[3 * i] - x, done[3 * i + 1] - y) <= done[3 * i + 2]) return TRUE;
  return FALSE;
}

// one at least of the areas is inside the circle, and none is on it
static gboolean _goes_around(const float *done,
                             const int count,
                             const float x,
                             const float y,
                             const float edge,
                             const float margin)
{
  gboolean one = FALSE;
  for(int i = 0; i < count; i++)
  {
    const float d = hypotf(done[3 * i] - x, done[3 * i + 1] - y);
    if(d + done[3 * i + 2] + 0.5f * margin <= edge)
      one = TRUE;
    else if(d - done[3 * i + 2] < edge)
      return FALSE;
  }
  return one;
}

// the light of the spots along a circle: what is spread over the area
static float _leak(const float *spots,
                   const int width,
                   const int height,
                   const float x,
                   const float y,
                   const float edge)
{
  float sum = 0.0f;
  for(int a = 0; a < 64; a++)
  {
    const int i = roundf(x + edge * cosf(a * (float)G_PI / 32.0f));
    const int j = roundf(y + edge * sinf(a * (float)G_PI / 32.0f));
    if(i >= 0 && j >= 0 && i < width && j < height) sum += spots[(size_t)j * width + i];
  }
  return sum / 64.0f;
}

gboolean dt_app_source_fit(const dt_app_source_map_t *map,
                           const float x,
                           const float y,
                           const float margin,
                           const float *done,
                           const int done_count,
                           float *radius,
                           float *soft)
{
  const int width = map->width, height = map->height;
  const size_t size = (size_t)width * height;
  const float edge = *radius * (1.0f + *soft);
  const int reach = (int)ceilf(edge);
  if(!(x >= 0.0f && y >= 0.0f && x <= width - 1 && y <= height - 1) || reach < 2) return FALSE;

  gboolean better = FALSE;
  float *light = malloc(sizeof(float) * size), *work = malloc(sizeof(float) * size);
  float *spots = malloc(sizeof(float) * size), *sorted = malloc(sizeof(float) * size);
  float *row = malloc(sizeof(float) * MAX(width, height));
  float *own = malloc(sizeof(float) * size), *faint = malloc(sizeof(float) * size);
  float *others = calloc(size, sizeof(float));
  uint8_t *clicked = calloc(size, 1), *seen = malloc(size);
  int *todo = malloc(sizeof(int) * size);
  _spot_t *of = malloc(sizeof(_spot_t) * size);
  if(!of || !light || !work || !spots || !sorted || !row || !own || !faint || !others || !clicked || !seen || !todo)
    goto end;

  float mean = 0.0f;
  size_t known = 0;
  for(size_t k = 0; k < size; k++)
  {
    light[k] = (map->rgb[3 * k] + map->rgb[3 * k + 1] + map->rgb[3 * k + 2]) / 3.0f;
    if(map->state[k] == DT_APP_SOURCE_OUTSIDE) continue;
    mean += light[k];
    known++;
  }
  if(!known) goto end;
  // beside the photo nothing is a spot
  for(size_t k = 0; k < size; k++)
    if(map->state[k] == DT_APP_SOURCE_OUTSIDE) light[k] = mean / known;

  // the one under the click, light or dark: only others like it are looked at
  // on clean ground, those the edge may be on
  int start = -1;
  float peak = 0.0f, grain = 0.0f;
  gboolean bright = TRUE, under = TRUE;
  for(int wide = 0; wide < 2 && (peak < 0.06f || peak < 6.0f * grain); wide++)
  {
    under = !wide;
    peak = 0.0f;
    // the nearest counts more: the ground between two light dusts looks like a
    // dark one, as strong as they are
    float strongest = 0.0f;
    for(int kind = 0; kind < 2; kind++)
    {
      _spots(light, spots, work, row, width, height, reach, kind == 0);
      memcpy(sorted, spots, sizeof(float) * size);
      qsort(sorted, size, sizeof(float), _by_value);
      const float noise = sorted[size / 2];
      const float near = wide ? edge + margin : MAX(1.5f, 0.5f * *radius);
      for(int j = MAX(0, (int)(y - near)); j <= MIN(height - 1, (int)(y + near) + 1); j++)
        for(int i = MAX(0, (int)(x - near)); i <= MIN(width - 1, (int)(x + near) + 1); i++)
        {
          const float v = spots[(size_t)j * width + i];
          const float d = hypotf(i - x, j - y), strength = v * (1.0f - 0.5f * d / near);
          if(d > near || strength <= strongest) continue;
          strongest = strength;
          peak = v;
          grain = noise;
          start = j * width + i;
          bright = kind == 0;
        }
    }
  }
  // but only a dust: an ordinary photo has faint spots everywhere
  if(start < 0 || peak < (under ? 0.06f : 0.25f) || peak < (under ? 6.0f : 20.0f) * grain) goto end;
  if(bright) _spots(light, spots, work, row, width, height, reach, TRUE);
  // a reduced photo has a faint skirt around a spot, then a dark ring, that makes
  // the ground between two of them look like a part of both. There is hardly any
  // light in these: the values are those of the eye
  const float least = MAX(3.0f * grain, 0.22f * peak);
  memcpy(own, spots, sizeof(float) * size);
  for(size_t k = 0; k < size; k++)
  {
    faint[k] = MAX(0.0f, spots[k] - 2.0f * grain);
    if(spots[k] < least) spots[k] = 0.0f;
  }

  // the others are on the edge too, dark beside a light one or the other way.
  // What is between two light ones is not dark: they are taken away first
  for(size_t k = 0; k < size; k++) light[k] += bright ? -own[k] : own[k];
  _spots(light, own, work, row, width, height, reach, !bright);
  for(size_t k = 0; k < size; k++)
    if(spots[k] <= 0.0f && own[k] > MAX(0.06f, 0.25f * peak)) others[k] = own[k];
  for(size_t k = 0; k < size; k++) faint[k] = MAX(faint[k], others[k]);

  // the one under the click is wholly inside, whatever the others are
  if(under) _grow(spots, clicked, todo, width, height, start, NULL);

  for(size_t k = 0; k < size; k++) spots[k] = MAX(spots[k], others[k]);
  float middles[2 * OTHERS];
  int around = 0;
  memcpy(seen, clicked, size);
  for(size_t k = 0; k < size && around < OTHERS; k++)
    if(spots[k] > 0.0f && !seen[k])
      _grow(spots, seen, todo, width, height, k, middles + 2 * around++);
  float own_reach = 0.0f;
  int pixels = 0;
  for(size_t k = 0; k < size; k++)
    if(spots[k] > 0.0f)
    {
      const float away = hypotf((int)(k % width) - x, (int)(k / width) - y);
      if(clicked[k]) own_reach = MAX(own_reach, away);
      of[pixels++] = (_spot_t){ away, clicked[k] };
    }
  if(!_on_edge(of, pixels, *radius, edge, margin, margin)) goto end;
  // what is not under the click stays, unless the middle of it is in the area
  // asked for: a click only removes what its ring shows
  const float largest = MAX(1.3f * *radius, own_reach + 1.5f * margin);
  float least_change = FLT_MAX, full = 0.0f, softness = 0.0f, had = -1.0f;
  const float softs[] = { *soft, 0.5f * *soft, 0.0f };
  // with some room, but near what was asked for. When there is none, where the
  // least of them is on the edge
  const float most = 1.1f, none = -0.5f;
  for(float room = most; room > none - 0.1f; room -= 0.1f)
    for(int s = 0; s < G_N_ELEMENTS(softs); s++)
      for(int i = -34; i <= 18; i++)
      {
        const float e = edge * powf(1.035f, i), f = MAX(1.0f, e / (1.0f + softs[s]));
        if(f > largest || (room < none && f < own_reach)) continue;
        const float leak = _leak(faint, width, height, x, y, e) / peak;
        const float change = logf(e / edge) * (i > 0 ? 2.0f : -1.0f) + 0.05f * s
                             + 0.5f * (most - room) + 3.0f * MAX(0.0f, leak - 0.02f)
                             + (room < none ? 10.0f : 0.0f);
        if(change >= least_change || _takes(middles, around, x, y, *radius, f)
           || (room >= none && _on_edge(of, pixels, f, e, margin, room * margin)))
          continue;
        least_change = change;
        full = f;
        softness = softs[s];
        had = room;
      }
  /* On a reduced photo two dusts that are near have no pixel between them that is
     clean, and the border of the heal is on one: around both there is one. The
     others must have been corrected, as this area hides what it covers. */
  if(done_count && had < 0.75f)
  {
    int left = 0;
    for(int k = 0; k < around; k++)
      if(!_is_done(done, done_count, middles[2 * k], middles[2 * k + 1]))
      {
        middles[2 * left] = middles[2 * k];
        middles[2 * left++ + 1] = middles[2 * k + 1];
      }
    gboolean found = FALSE;
    for(float room = most; room > had + 0.15f && !found; room -= 0.1f)
      for(float e = edge; e < 2.9f * edge && !found; e *= 1.035f)
      {
        if(!_goes_around(done, done_count, x, y, e, margin) || _takes(middles, left, x, y, *radius, e)
           || _on_edge(of, pixels, e, e, margin, room * margin))
          continue;
        found = TRUE;
        full = e;
        softness = 0.0f;
      }
  }
  if(full > 0.0f)
  {
    *radius = full;
    *soft = softness;
    better = TRUE;
  }

end:
  free(of);
  free(light);
  free(work);
  free(spots);
  free(sorted);
  free(row);
  free(own);
  free(faint);
  free(others);
  free(clicked);
  free(seen);
  free(todo);
  return better;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
