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

// marks the spot that start is a part of, and writes its pixels in at. Returns
// how many
static int _grow(const float *spots,
                 uint8_t *marks,
                 int *at,
                 const int width,
                 const int height,
                 const int start)
{
  int count = 1;
  at[0] = start;
  marks[start] = 1;
  for(int done = 0; done < count; done++)
  {
    const int k = at[done], i = k % width, j = k / width;
    const int next[4] = { i ? k - 1 : -1, i < width - 1 ? k + 1 : -1, j ? k - width : -1,
                          j < height - 1 ? k + width : -1 };
    for(int n = 0; n < 4; n++)
      if(next[n] >= 0 && !marks[next[n]] && spots[next[n]] > 0.0f)
      {
        marks[next[n]] = 1;
        at[count++] = next[n];
      }
  }
  return count;
}

typedef enum _side_t
{
  _OUT = 0, // nobody asked for it to go
  _EITHER,  // wholly inside or wholly outside
  _IN,
} _side_t;

typedef struct _blob_t
{
  _side_t side;
  gboolean painted;   // a part of what a stroke is made for
  gboolean left;      // it must stay
  int from, count;    // its pixels
  float middle[2];
  float reach;        // from its middle to its farthest pixel
  float middle_away;  // from the line of the area to its middle,
  float least, most;  // to its nearest and to its farthest pixel
} _blob_t;

static void _finish_blob(_blob_t *blob,
                         const int *pixels,
                         const int width)
{
  for(int i = blob->from; i < blob->from + blob->count; i++)
  {
    blob->middle[0] += (float)(pixels[i] % width) / blob->count;
    blob->middle[1] += (float)(pixels[i] / width) / blob->count;
  }
  for(int i = blob->from; i < blob->from + blob->count; i++)
    blob->reach = MAX(blob->reach, hypotf(pixels[i] % width - blob->middle[0],
                                          pixels[i] / width - blob->middle[1]));
}

typedef struct _fit_t
{
  int width, height;
  const float *faint; // light of the spots, even of those hardly seen
  const float *light; // of the photo
  const float *spot;  // more than 0 on the spots and near them
  int *pixels;        // of all the blobs
  _blob_t *blobs;
  int count;
  _place_t *places;
  float *leak;        // along the edge, for each distance: of the spots, then
  float *uneven;      // how much the light changes, an edge of the photo
  float *most;        // the strongest of what is hardly seen
  float thinner;      // what a smaller area costs: a scratch is thin, a stroke may be
  int leaks;
  float peak, margin;
  float radius, soft; // asked for
} _fit_t;

typedef struct _found_t
{
  float room, cost, full, soft;
} _found_t;

// how far everything is from that line
static void _measure(_fit_t *f,
                     const float *points,
                     const int count)
{
  _places(points, count, f->leaks, 0, 0, f->width, f->height, f->places);
  for(int b = 0; b < f->count; b++)
  {
    _blob_t *blob = f->blobs + b;
    blob->least = FLT_MAX;
    blob->most = 0.0f;
    for(int k = blob->from; k < blob->from + blob->count; k++)
    {
      const float d = f->places[f->pixels[k]].distance;
      blob->least = MIN(blob->least, d);
      blob->most = MAX(blob->most, d);
    }
    const int x = CLAMP((int)(blob->middle[0] + 0.5f), 0, f->width - 1);
    const int y = CLAMP((int)(blob->middle[1] + 0.5f), 0, f->height - 1);
    blob->middle_away = f->places[(size_t)y * f->width + x].distance;
  }
  float *sum = f->leak, *uneven = f->uneven;
  float *n = sum + 3 * f->leaks, *lit = sum + 4 * f->leaks, *light = sum + 5 * f->leaks;
  memset(f->leak, 0, sizeof(float) * 6 * f->leaks);
  const size_t size = (size_t)f->width * f->height;
  for(size_t k = 0; k < size; k++)
  {
    const float d = f->places[k].distance;
    if(d > f->leaks - 1.5f) continue;
    const int i = (int)(d + 0.5f);
    sum[i] += f->faint[k];
    n[i] += 1.0f;
    if(f->spot[k] > 0.0f) continue;
    f->most[i] = MAX(f->most[i], f->faint[k]);
    lit[i] += 1.0f;
    light[i] += f->light[k];
    uneven[i] += f->light[k] * f->light[k];
  }
  for(int i = 0; i < f->leaks; i++)
  {
    sum[i] /= MAX(1.0f, n[i]);
    const float mean = light[i] / MAX(1.0f, lit[i]);
    uneven[i] = sqrtf(MAX(0.0f, uneven[i] / MAX(1.0f, lit[i]) - mean * mean));
  }
}

/* The heal reads its border just inside the edge: the spots around may be nearer
   to it than those inside. Never under it: once exported at its full size, the
   photo would have them spread over the area. */
static gboolean _on_edge(const _fit_t *f,
                         const float full,
                         const float edge,
                         const float room)
{
  const float shift = 0.675f * f->margin;
  const float inside = full - shift - 1.225f * room * f->margin;
  const float outside = edge + MAX(0.25f * f->margin, (1.225f * room - 0.4f) * f->margin);
  for(int b = 0; b < f->count; b++)
  {
    const _blob_t *blob = f->blobs + b;
    if(blob->side == _IN ? blob->most > inside : blob->most > inside && blob->least < outside)
      return TRUE;
  }
  return FALSE;
}

// the strongest of the faint spots that would be cut
static float _faint_cut(const _fit_t *f,
                        const float full,
                        const float edge)
{
  float most = 0.0f;
  const int last = MIN(f->leaks - 1, (int)(edge + 0.25f * f->margin + 0.5f));
  for(int i = MAX(0, (int)(full - 0.675f * f->margin)); i <= last; i++) most = MAX(most, f->most[i]);
  return most;
}

// how much more the light changes along the edge than a little inside: slow light
// is no edge of the photo
static float _crossed(const _fit_t *f,
                      const float edge)
{
  const int at = MIN(f->leaks - 1, (int)(edge + 0.55f * f->margin + 0.5f)), inside = 0.7f * edge;
  return MAX(0.0f, MAX(f->uneven[at], f->uneven[MIN(at, (int)(edge + 0.5f))])
                     - 1.4f * f->uneven[inside] - 0.01f);
}

// a click only removes what its ring shows
static gboolean _takes(const _fit_t *f,
                       const float full)
{
  for(int b = 0; b < f->count; b++)
    if(f->blobs[b].side == _OUT && f->blobs[b].middle_away <= full) return TRUE;
  return FALSE;
}

#define ROOM_MOST 1.1f
#define ROOM_NONE -0.5f
// under that something is seen of the spots on a small photo
#define ROOM_GOOD 1.0f
// and under that much is
#define ROOM_LITTLE 0.7f

/* The best area along the line that was measured, near the size asked for, with
   room between its edge and the spots. When there is none, where the least of
   them is on the edge. */
static _found_t _search(const _fit_t *f,
                        const float smallest,
                        const float largest,
                        const float farthest)
{
  _found_t best = { .room = -FLT_MAX, .cost = FLT_MAX };
  const float asked = f->radius * (1.0f + f->soft);
  const float softs[] = { f->soft, 0.5f * f->soft, 0.0f };
  float inside = 0.0f;
  for(int b = 0; b < f->count; b++)
    if(f->blobs[b].side == _IN) inside = MAX(inside, f->blobs[b].most);
  for(float room = ROOM_MOST; room > ROOM_NONE - 0.05f; room -= 0.05f)
    for(int s = 0; s < G_N_ELEMENTS(softs); s++)
      for(int i = -34; i <= 18; i++)
      {
        float edge = asked * powf(1.035f, i), full = MAX(1.0f, edge / (1.0f + softs[s]));
        // the largest one is tried too
        if(full > largest && full < 1.035f * largest)
        {
          full = largest;
          edge = full * (1.0f + softs[s]);
        }
        if(full > largest || full < smallest || edge > MAX(largest, farthest) * 1.001f
           || (room < ROOM_NONE && full < inside))
          continue;
        const int at = MIN(f->leaks - 1, (int)(edge + 0.5f));
        const float leak = f->leak[at] / f->peak;
        const float cost = logf(edge / asked) * (i > 0 ? 2.0f : -f->thinner) + 0.05f * s
                           + 0.5f * (ROOM_MOST - room) + 0.7f * MAX(0.0f, 0.9f - room) + 3.0f * MAX(0.0f, leak - 0.02f)
                           + 12.0f * _crossed(f, edge)
                           + 20.0f * MAX(0.0f, _faint_cut(f, full, edge) - 0.03f)
                           + (room < ROOM_NONE ? 10.0f : 0.0f);
        if(cost >= best.cost || _takes(f, full) || (room >= ROOM_NONE && _on_edge(f, full, edge, room)))
          continue;
        best = (_found_t){ room, cost, full, softs[s] };
      }
  return best;
}

// the strongest spot near a place, light or dark. FALSE: hardly anything
static gboolean _strongest(const float *light,
                           float *spots,
                           float *work,
                           float *sorted,
                           float *row,
                           const int width,
                           const int height,
                           const int reach,
                           const _place_t *places,
                           const float near,
                           gboolean *bright,
                           int *start,
                           float *peak,
                           float *grain)
{
  const size_t size = (size_t)width * height;
  // the nearest counts more: the ground between two light dusts looks like a
  // dark one, as strong as they are
  float strongest = 0.0f;
  *peak = 0.0f;
  for(int kind = 0; kind < 2; kind++)
  {
    _spots(light, spots, work, row, width, height, reach, kind == 0);
    // the middle of some thousands is that of all
    const size_t step = 1 + size / 20000;
    size_t n = 0;
    for(size_t k = 0; k < size; k += step) sorted[n++] = spots[k];
    qsort(sorted, n, sizeof(float), _by_value);
    for(size_t k = 0; k < size; k++)
    {
      const float d = places[k].distance;
      if(d > near) continue;
      const float strength = spots[k] * (1.0f - 0.5f * d / near);
      if(strength <= strongest) continue;
      strongest = strength;
      *peak = spots[k];
      *grain = sorted[n / 2];
      *start = k;
      *bright = kind == 0;
    }
  }
  return *peak >= 0.06f && *peak >= 6.0f * *grain;
}

static float *_light_map(const dt_app_source_map_t *map)
{
  const size_t size = (size_t)map->width * map->height;
  float *light = malloc(sizeof(float) * size);
  if(!light) return NULL;
  float mean = 0.0f;
  size_t known = 0;
  for(size_t k = 0; k < size; k++)
  {
    light[k] = (map->rgb[3 * k] + map->rgb[3 * k + 1] + map->rgb[3 * k + 2]) / 3.0f;
    if(map->state[k] == DT_APP_SOURCE_OUTSIDE) continue;
    mean += light[k];
    known++;
  }
  if(!known)
  {
    free(light);
    return NULL;
  }
  // beside the photo nothing is a spot
  for(size_t k = 0; k < size; k++)
    if(map->state[k] == DT_APP_SOURCE_OUTSIDE) light[k] = mean / known;
  return light;
}

gboolean dt_app_source_spot(const dt_app_source_map_t *map,
                            const float x,
                            const float y,
                            const float radius,
                            const float near,
                            float *at)
{
  const size_t size = (size_t)map->width * map->height;
  float *light = _light_map(map), *work = malloc(sizeof(float) * size);
  float *spots = malloc(sizeof(float) * size), *sorted = malloc(sizeof(float) * size);
  float *row = malloc(sizeof(float) * MAX(map->width, map->height));
  _place_t *places = malloc(sizeof(_place_t) * size);
  gboolean found = FALSE;
  if(light && work && spots && sorted && row && places)
  {
    const float place[2] = { x, y };
    _places(place, 1, near + 1.0f, 0, 0, map->width, map->height, places);
    gboolean bright;
    int start = 0;
    float peak, grain = 0.0f;
    found = _strongest(light, spots, work, sorted, row, map->width, map->height, (int)ceilf(radius),
                       places, near, &bright, &start, &peak, &grain);
    at[0] = start % map->width;
    at[1] = start / map->width;
  }
  free(light);
  free(work);
  free(spots);
  free(sorted);
  free(row);
  free(places);
  return found;
}

static float _length(const float *points,
                     const int count)
{
  float length = 0.0f;
  for(int i = 1; i < count; i++)
    length += hypotf(points[2 * i] - points[2 * i - 2], points[2 * i + 1] - points[2 * i - 1]);
  return length;
}

// the line goes to that place too, from where it is nearest, and back
static int _detour(float *points,
                   const int count,
                   const int max,
                   const float *to)
{
  int nearest = 0;
  float least = FLT_MAX, from[2] = { 0.0f, 0.0f };
  gboolean at_end = FALSE, at_point = FALSE;
  for(int i = 0; i < MAX(1, count - 1); i++)
  {
    const float *a = points + 2 * i, *b = count > 1 ? a + 2 : a;
    const float dx = b[0] - a[0], dy = b[1] - a[1], square = dx * dx + dy * dy;
    const float t =
      square > 0.0f ? CLAMPS(((to[0] - a[0]) * dx + (to[1] - a[1]) * dy) / square, 0.0f, 1.0f) : 0.0f;
    const float d = hypotf(a[0] + t * dx - to[0], a[1] + t * dy - to[1]);
    if(d >= least) continue;
    least = d;
    nearest = i;
    // the points that are there are not written again: they are compared
    from[0] = t == 0.0f ? a[0] : t == 1.0f ? b[0] : a[0] + t * dx;
    from[1] = t == 0.0f ? a[1] : t == 1.0f ? b[1] : a[1] + t * dy;
    at_point = t == 1.0f;
    at_end = count < 2 || (i == count - 2 && t == 1.0f);
  }
  const int more = at_end ? 1 : at_point ? 2 : 3;
  if(count + more > max) return count;
  const int place = at_end ? count : at_point ? nearest + 2 : nearest + 1;
  memmove(points + 2 * (place + more), points + 2 * place, sizeof(float) * 2 * (count - place));
  if(!at_end)
  {
    if(!at_point) memcpy(points + 2 * place, from, sizeof(from));
    memcpy(points + 2 * (place + more - 1), from, sizeof(from));
  }
  memcpy(points + 2 * (more == 3 ? place + 1 : place), to, 2 * sizeof(float));
  return count + more;
}

// the far part of a spot that is longer than it is wide, two that touch: where
// the middle of that part is
static void _far_part(const _fit_t *f,
                      const _blob_t *blob,
                      float *at)
{
  float most = -1.0f;
  int x = 0, y = 0;
  for(int k = blob->from; k < blob->from + blob->count; k++)
  {
    const float d = f->places[f->pixels[k]].distance;
    if(d <= most) continue;
    most = d;
    x = f->pixels[k] % f->width;
    y = f->pixels[k] / f->width;
  }
  const float dx = blob->middle[0] - x, dy = blob->middle[1] - y, far = MAX(1.0f, hypotf(dx, dy));
  const float back = MIN(1.0f, sqrtf(0.5f * blob->count / (float)G_PI) / far);
  at[0] = x + back * dx;
  at[1] = y + back * dy;
}

static gboolean _is_long(const _blob_t *blob)
{
  return blob->count < 0.5f * (float)G_PI * blob->reach * blob->reach;
}

gboolean dt_app_source_fit(const dt_app_source_map_t *map,
                           float *points,
                           int *count,
                           const int max,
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
  const gboolean click = *count == 1;
  if(reach < 2 || *count < 1) return FALSE;
  for(int i = 0; i < 2 * *count; i += 2)
    if(!(points[i] >= 0.0f && points[i + 1] >= 0.0f && points[i] <= width - 1 && points[i + 1] <= height - 1))
      return FALSE;

  gboolean better = FALSE;
  float *light = _light_map(map), *work = malloc(sizeof(float) * size);
  float *spots = malloc(sizeof(float) * size), *own = malloc(sizeof(float) * size);
  float *row = malloc(sizeof(float) * MAX(width, height)), *faint = malloc(sizeof(float) * size);
  float *photo = malloc(sizeof(float) * size);
  float *others = calloc(size, sizeof(float)), *line = malloc(sizeof(float) * 2 * max);
  uint8_t *seen = calloc(size, 1);
  _fit_t f = { .width = width, .height = height, .faint = faint, .margin = margin,
               .radius = *radius, .soft = *soft, .leaks = (int)ceilf(3.0f * edge) + 2 };
  // twice: what is left of a hair is written again
  f.pixels = malloc(sizeof(int) * 2 * size);
  f.places = malloc(sizeof(_place_t) * size);
  f.leak = malloc(sizeof(float) * 6 * f.leaks);
  f.uneven = f.leak + f.leaks;
  f.most = f.leak + 2 * f.leaks;
  f.thinner = click ? 1.0f : 0.5f;
  GArray *blobs = g_array_new(FALSE, FALSE, sizeof(_blob_t));
  if(!light || !work || !spots || !own || !row || !faint || !others || !line || !seen || !f.pixels
     || !f.places || !f.leak || !photo)
    goto end;
  memcpy(photo, light, sizeof(float) * size);
  f.light = photo;

  // the one under the click, light or dark: only others like it are looked at
  // on clean ground, those the edge may be on
  _places(points, *count, edge + margin + 1.0f, 0, 0, width, height, f.places);
  int start = -1;
  float grain = 0.0f;
  gboolean bright = TRUE;
  const gboolean under = _strongest(light, spots, work, own, row, width, height, reach, f.places,
                                    MAX(1.5f, 0.5f * *radius), &bright, &start, &f.peak, &grain);
  // but only a dust: an ordinary photo has faint spots everywhere
  if(!under && (!_strongest(light, spots, work, own, row, width, height, reach, f.places, edge + margin,
                            &bright, &start, &f.peak, &grain)
                || f.peak < 0.25f || f.peak < 20.0f * grain))
    goto end;
  if(bright) _spots(light, spots, work, row, width, height, reach, TRUE);
  // a reduced photo has a faint skirt around a spot, then a dark ring, that makes
  // the ground between two of them look like a part of both. There is hardly any
  // light in these: the values are those of the eye
  const float least = MAX(3.0f * grain, 0.22f * f.peak);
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
    if(spots[k] <= 0.0f && own[k] > MAX(0.06f, 0.25f * f.peak)) others[k] = own[k];
  for(size_t k = 0; k < size; k++) faint[k] = MAX(faint[k], own[k] - 2.0f * grain);

  // the one under the click is all of one kind, whatever the others are
  int pixels = 0;
  for(size_t next = 0; next <= size; next++)
  {
    const gboolean first = next == 0;
    const size_t k = first ? (size_t)start : next - 1;
    if(first ? !under || !click : spots[k] <= 0.0f && others[k] <= 0.0f) continue;
    if(seen[k]) continue;
    _blob_t blob = { .side = first ? _IN : _OUT, .from = pixels };
    blob.count = _grow(others[k] > 0.0f && !first ? others : spots, seen, f.pixels + pixels, width,
                       height, k);
    _finish_blob(&blob, f.pixels, width);
    pixels += blob.count;
    g_array_append_val(blobs, blob);
  }
  // a spot has a skirt around it, that says nothing of the photo
  for(size_t k = 0; k < size; k++) spots[k] = seen[k];
  _extreme(spots, own, width, height, (int)ceilf(1.3f * margin), TRUE, row);
  f.spot = own;
  f.blobs = (_blob_t *)blobs->data;
  f.count = blobs->len;
  _measure(&f, points, *count);

  // what is on the edge of a photo of something is no dust
  const float dust = 1.1f * edge + margin;
  for(int b = 0; b < f.count; b++)
  {
    _blob_t *blob = f.blobs + b;
    if(blob->side == _IN) continue;
    if(!click)
      // what a stroke touches goes with it
      blob->side = blob->reach > dust ? _EITHER : blob->least <= *radius ? _IN : _OUT;
    else if(blob->middle_away <= *radius)
      // what the ring shows goes with the click
      blob->side = blob->reach > dust ? _EITHER : _IN;
    for(int i = 0; i < done_count && click && blob->side != _EITHER; i++)
    {
      const float d = hypotf(done[3 * i] - blob->middle[0], done[3 * i + 1] - blob->middle[1]);
      if(d <= done[3 * i + 2])
      {
        blob->side = _EITHER;
        blob->left = FALSE;
      }
      else if(d <= -done[3 * i + 2])
        blob->left = TRUE;
    }
    if(blob->left && blob->side == _IN) blob->side = _OUT;
  }
  if(!click)
  {
    // a hair goes on farther than what is painted of it: only what is beside the
    // line is inside. On a small photo it is one with a dust that is near
    const float whole = _length(points, *count);
    memset(spots, 0, sizeof(float) * size);
    int kept = 0;
    for(int b = 0; b < f.count; b++)
    {
      _blob_t *blob = f.blobs + b;
      if(blob->reach > dust)
      {
        int inside = 0;
        for(int i = blob->from; i < blob->from + blob->count; i++)
        {
          const _place_t *p = f.places + f.pixels[i];
          if(p->along <= 0.0f || p->along >= whole) continue;
          if(p->distance < 0.8f * *radius)
            f.pixels[blob->from + inside++] = f.pixels[i];
          else
            spots[f.pixels[i]] = 1.0f;
        }
        if(!inside) continue;
        blob->count = inside;
        blob->side = _IN;
        blob->painted = TRUE;
        blob->most = 0.0f;
        for(int i = blob->from; i < blob->from + inside; i++)
          blob->most = MAX(blob->most, f.places[f.pixels[i]].distance);
      }
      f.blobs[kept++] = *blob;
    }
    g_array_set_size(blobs, kept);
    memset(seen, 0, size);
    for(size_t k = 0; k < size; k++)
    {
      if(spots[k] <= 0.0f || seen[k]) continue;
      _blob_t blob = { .side = _IN, .from = pixels, .least = FLT_MAX };
      blob.count = _grow(spots, seen, f.pixels + pixels, width, height, k);
      _finish_blob(&blob, f.pixels, width);
      for(int i = pixels; i < pixels + blob.count; i++)
      {
        const float d = f.places[f.pixels[i]].distance;
        blob.least = MIN(blob.least, d);
        blob.most = MAX(blob.most, d);
      }
      // another hair goes on
      if(blob.count < 4 || blob.reach > dust || blob.most > 2.0f * edge || blob.least > *radius) continue;
      pixels += blob.count;
      g_array_append_val(blobs, blob);
    }
    f.blobs = (_blob_t *)blobs->data;
    f.count = blobs->len;
  }
  if(!_on_edge(&f, *radius, edge, 1.0f)) goto end;

  const float smallest = click ? 0.0f : 0.8f * *radius, largest = 1.3f * *radius;
  int length = *count;
  memcpy(line, points, sizeof(float) * 2 * length);
  _found_t best = _search(&f, smallest, largest, edge);
  if(best.room < 0.0f)
  {
    // it cannot stay
    gboolean again = FALSE;
    for(int b = 0; b < f.count; b++)
      if(f.blobs[b].left)
      {
        f.blobs[b].left = FALSE;
        f.blobs[b].side = f.blobs[b].middle_away <= *radius ? _IN : _OUT;
        again = TRUE;
      }
    if(again) best = _search(&f, smallest, largest, edge);
  }
  if(click && under && best.room >= ROOM_LITTLE && best.full > *radius)
  {
    // the dust needs more than was asked: a larger brush must still be seen to
    // make a larger area, not the same one until it is large enough
    const float need = f.blobs[0].most + 1.9f * margin;
    const float full = MIN(1.15f * sqrtf(need * *radius), largest), outer = full * (1.0f + best.soft);
    if(full > *radius && !_takes(&f, full) && !_on_edge(&f, full, outer, best.room - 0.05f)
       && _crossed(&f, outer) <= _crossed(&f, best.full * (1.0f + best.soft))
       && _faint_cut(&f, full, outer) <= MAX(0.04f, _faint_cut(&f, best.full, best.full * (1.0f + best.soft))))
      best.full = full;
  }

  /* On a reduced photo two dusts that are near have no pixel between them that is
     clean, and the border of the heal is on one. The area then goes along a line
     from one to the other: around both the border is clean, and hardly more
     ground is changed. Only to a dust that is corrected before this one, or that
     the ring touches. */
  const float skirt = click ? 0.35f * margin : 0.0f;
  gboolean alone = TRUE; // it goes to no other one
  for(int turn = 0; turn < 8 && best.room < ROOM_GOOD; turn++)
  {
    float to[2];
    const float full = best.cost < FLT_MAX ? best.full : *radius;
    int chosen = -1;
    float nearest = FLT_MAX;
    gboolean corrected = FALSE;
    for(int b = 0; b < f.count; b++)
    {
      const _blob_t *blob = f.blobs + b;
      if(blob->painted || blob->left || blob->most <= full - 0.675f * margin - 0.3f * margin) continue;
      int by = -1;
      float away = FLT_MAX;
      for(int i = 0; i < done_count; i++)
      {
        const float d = hypotf(done[3 * i] - blob->middle[0], done[3 * i + 1] - blob->middle[1]);
        if(d > done[3 * i + 2] || d >= away) continue;
        away = d;
        by = i;
      }
      const gboolean here = click && blob == f.blobs && under;
      float at[2] = { blob->middle[0], blob->middle[1] };
      if(by >= 0)
        memcpy(at, done + 3 * by, sizeof(at));
      else if(_is_long(blob))
        _far_part(&f, blob, at);
      // the hand was beside it
      else if(here && blob->middle_away < 0.3f * *radius)
        continue;
      if(by < 0 && !here && (blob->least + skirt > *radius || best.room > ROOM_LITTLE)) continue;
      if(blob->most > 2.2f * edge + margin) continue;
      gboolean there = FALSE;
      for(int i = 0; i < length && !there; i++)
        there = hypotf(line[2 * i] - at[0], line[2 * i + 1] - at[1]) < 1.0f;
      if(there || blob->least >= nearest) continue;
      nearest = blob->least;
      chosen = b;
      corrected = by >= 0;
      memcpy(to, at, sizeof(to));
    }
    if(chosen < 0) break;
    const int longer = _detour(line, length, max, to);
    if(longer == length) break;
    length = longer;
    if(!corrected || f.blobs[chosen].side == _OUT) f.blobs[chosen].side = _IN;
    _measure(&f, line, length);
    _found_t found = _search(&f, smallest, *radius, 0.0f);
    // around two, hardly more than the dusts need: more ground is changed already
    if(found.room < ROOM_GOOD)
    {
      const _found_t wide = _search(&f, smallest, largest, edge);
      if(wide.room >= found.room + 0.15f) found = wide;
    }
    if(found.room < best.room + (corrected ? 0.05f : 0.15f)) continue;
    best = found;
    alone = alone && chosen == 0;
    *count = length;
    memcpy(points, line, sizeof(float) * 2 * length);
  }
  if(click && best.room < ROOM_GOOD && alone && under && f.blobs[0].reach + margin > *radius)
  {
    // the brush is hardly larger than the dust, or smaller: what the dust needs
    const float more =
      f.blobs[0].most + 1.15f * margin + MAX(0.0f, f.blobs[0].reach - 1.1f * *radius);
    for(int b = 0; b < f.count; b++)
      if(b && f.blobs[b].side == _IN) f.blobs[b].side = _OUT;
    _measure(&f, points, 1);
    const _found_t found = _search(&f, 0.0f, MAX(largest, more), edge);
    if(found.room >= best.room + 0.15f || best.cost == FLT_MAX)
    {
      best = found;
      *count = 1;
    }
  }
  if(best.cost < FLT_MAX && (click || best.room >= 0.0f))
  {
    *radius = best.full;
    *soft = best.soft;
    better = TRUE;
  }

end:
  g_array_free(blobs, TRUE);
  free(light);
  free(work);
  free(spots);
  free(own);
  free(row);
  free(faint);
  free(others);
  free(line);
  free(photo);
  free(seen);
  free(f.pixels);
  free(f.places);
  free(f.leak);
  return better;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
