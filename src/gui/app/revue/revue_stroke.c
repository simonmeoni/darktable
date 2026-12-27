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

#include "gui/app/revue/revue_stroke.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// a step costs 10 or 14, times what is lost by not being in the middle
#define COSTS 512
#define SIDE_MAX 8
#define BRANCHES 24

static const int _dx[8] = { 1, 0, -1, 0, 1, 1, -1, -1 };
static const int _dy[8] = { 0, 1, 0, -1, 1, -1, 1, -1 };

typedef struct _shape_t
{
  int count;
  const int *pixels;
  int x0, y0, width, height; // with a border of one pixel
  int *at;                   // the number of the pixel there, or -1
  int *depth;                // 1 at the edge
  int deepest;
  int *cost, *parent, *next; // of _spread()
  uint8_t *covered;
} _shape_t;

static inline int _number(const _shape_t *s,
                          const int x,
                          const int y)
{
  return s->at[(size_t)s->width * (y - s->y0) + (x - s->x0)];
}

// what each pixel is at from those of the list, by the middle of the shape. The
// farthest of those that are not covered yet, or -1.
static int _spread(_shape_t *s,
                   const int *from,
                   const int count,
                   const gboolean middle)
{
  int head[COSTS];
  for(int i = 0; i < COSTS; i++) head[i] = -1;
  for(int i = 0; i < s->count; i++) s->cost[i] = G_MAXINT;
  for(int i = 0; i < count; i++)
  {
    if(!s->cost[from[i]]) continue;
    s->cost[from[i]] = 0;
    s->parent[from[i]] = -1;
    s->next[from[i]] = head[0];
    head[0] = from[i];
  }
  // a pixel is in the list of its cost modulo COSTS: no step costs that much.
  // One whose cost went down is taken out of its former list first.
  int farthest = -1, empty = 0;
  for(int cost = 0; empty < COSTS; cost++)
  {
    int *list = &head[cost % COSTS];
    empty = *list < 0 ? empty + 1 : 0;
    while(*list >= 0)
    {
      const int p = *list;
      *list = s->next[p];
      if(!s->covered[p]) farthest = p;
      for(int k = 0; k < 8; k++)
      {
        const int q = _number(s, s->pixels[2 * p] + _dx[k], s->pixels[2 * p + 1] + _dy[k]);
        if(q < 0) continue;
        const int side = middle ? MIN(SIDE_MAX, s->deepest - s->depth[q]) : 0;
        const int there = cost + (k < 4 ? 10 : 14) * (1 + 3 * side);
        if(there >= s->cost[q]) continue;
        if(s->cost[q] < G_MAXINT)
        {
          int *l = &head[s->cost[q] % COSTS];
          while(*l != q) l = &s->next[*l];
          *l = s->next[q];
        }
        s->cost[q] = there;
        s->parent[q] = p;
        s->next[q] = head[there % COSTS];
        head[there % COSTS] = q;
      }
    }
  }
  return farthest;
}

static void _find_depth(_shape_t *s)
{
  int *queue = s->next, begin = 0, end = 0;
  for(int i = 0; i < s->count; i++)
  {
    s->depth[i] = 0;
    for(int k = 0; k < 4 && !s->depth[i]; k++)
      if(_number(s, s->pixels[2 * i] + _dx[k], s->pixels[2 * i + 1] + _dy[k]) < 0) s->depth[i] = 1;
    if(s->depth[i]) queue[end++] = i;
  }
  s->deepest = 1;
  while(begin < end)
  {
    const int p = queue[begin++];
    for(int k = 0; k < 8; k++)
    {
      const int q = _number(s, s->pixels[2 * p] + _dx[k], s->pixels[2 * p + 1] + _dy[k]);
      if(q < 0 || s->depth[q]) continue;
      s->depth[q] = s->deepest = s->depth[p] + 1;
      queue[end++] = q;
    }
  }
}

static void _cover(_shape_t *s,
                   const int p,
                   const float radius)
{
  const int r = ceilf(radius), x = s->pixels[2 * p], y = s->pixels[2 * p + 1];
  for(int j = MAX(s->y0, y - r); j <= MIN(s->y0 + s->height - 1, y + r); j++)
    for(int i = MAX(s->x0, x - r); i <= MIN(s->x0 + s->width - 1, x + r); i++)
    {
      const int q = _number(s, i, j);
      if(q >= 0 && (i - x) * (i - x) + (j - y) * (j - y) <= radius * radius) s->covered[q] = 1;
    }
}

// the mean of the shape around the pixel: between two pixels where it is even
static void _center(const _shape_t *s,
                    const int p,
                    float *point)
{
  const int r = s->depth[p] + 1, x = s->pixels[2 * p], y = s->pixels[2 * p + 1];
  int n = 0, sx = 0, sy = 0;
  for(int j = MAX(s->y0, y - r); j <= MIN(s->y0 + s->height - 1, y + r); j++)
    for(int i = MAX(s->x0, x - r); i <= MIN(s->x0 + s->width - 1, x + r); i++)
    {
      if(_number(s, i, j) < 0 || (i - x) * (i - x) + (j - y) * (j - y) > r * r) continue;
      n++;
      sx += i - x;
      sy += j - y;
    }
  point[0] = x + (float)sx / n;
  point[1] = y + (float)sy / n;
}

static float _distance2(const float *p,
                        const float *a,
                        const float *b)
{
  const float dx = b[0] - a[0], dy = b[1] - a[1];
  const float length2 = dx * dx + dy * dy;
  const float t = length2 > 0.0f
    ? CLAMP(((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / length2, 0.0f, 1.0f) : 0.0f;
  const float ex = p[0] - a[0] - t * dx, ey = p[1] - a[1] - t * dy;
  return ex * ex + ey * ey;
}

// keeps the points without which the line would be somewhere else. The line may
// be long: no recursion
static int _simplify(float *points,
                     const int count,
                     const float tolerance,
                     uint8_t *keep,
                     int *stack)
{
  memset(keep, 0, count);
  keep[0] = keep[count - 1] = 1;
  int depth = 0;
  stack[depth++] = 0;
  stack[depth++] = count - 1;
  while(depth)
  {
    const int b = stack[--depth], a = stack[--depth];
    int worst = -1;
    float most = tolerance * tolerance;
    for(int i = a + 1; i < b; i++)
    {
      const float d = _distance2(points + 2 * i, points + 2 * a, points + 2 * b);
      if(d <= most) continue;
      most = d;
      worst = i;
    }
    if(worst < 0) continue;
    keep[worst] = 1;
    stack[depth++] = a;
    stack[depth++] = worst;
    stack[depth++] = worst;
    stack[depth++] = b;
  }
  int n = 0;
  for(int i = 0; i < count; i++)
  {
    if(!keep[i]) continue;
    points[2 * n] = points[2 * i];
    points[2 * n + 1] = points[2 * i + 1];
    n++;
  }
  return n;
}

// the pixels of the line
static GArray *_find_line(_shape_t *s,
                          const float radius)
{
  GArray *line = g_array_new(FALSE, FALSE, sizeof(int));
  const int first = 0;
  const int a = _spread(s, &first, 1, FALSE);
  const int b = _spread(s, &a, 1, FALSE);
  _spread(s, &a, 1, TRUE);
  for(int p = b; p >= 0; p = s->parent[p])
  {
    g_array_append_val(line, p);
    _cover(s, p, radius);
  }
  for(int branch = 0; branch < BRANCHES; branch++)
  {
    const int tip = _spread(s, (int *)line->data, line->len, TRUE);
    if(tip < 0) break;
    GArray *trip = g_array_new(FALSE, FALSE, sizeof(int));
    int root = tip;
    for(int p = tip; p >= 0; p = s->parent[p])
    {
      _cover(s, p, radius);
      root = p;
      g_array_append_val(trip, p);
    }
    // from the root, that is in the line, to the tip and back
    int at = 0;
    while(g_array_index(line, int, at) != root) at++;
    const int length = trip->len;
    for(int i = length - 2; i >= 0; i--)
    {
      const int p = g_array_index(trip, int, i);
      g_array_append_val(trip, p);
    }
    int *way = (int *)trip->data;
    for(int i = 0; i < length - 1 - i; i++)
    {
      const int t = way[i];
      way[i] = way[length - 1 - i];
      way[length - 1 - i] = t;
    }
    for(int i = 0; i < length; i++) way[length - 1 + i] = way[length - 1 - i];
    g_array_insert_vals(line, at + 1, way + 1, 2 * length - 2);
    g_array_free(trip, TRUE);
  }
  return line;
}

int dt_app_stroke_trace(const int *pixels,
                        const int count,
                        float **points,
                        float *reach)
{
  *points = NULL;
  *reach = 0.0f;
  if(count < 1) return 0;
  _shape_t s = { .count = count, .pixels = pixels };
  int x1 = pixels[0], y1 = pixels[1];
  s.x0 = x1;
  s.y0 = y1;
  for(int i = 1; i < count; i++)
  {
    s.x0 = MIN(s.x0, pixels[2 * i]);
    s.y0 = MIN(s.y0, pixels[2 * i + 1]);
    x1 = MAX(x1, pixels[2 * i]);
    y1 = MAX(y1, pixels[2 * i + 1]);
  }
  s.x0--;
  s.y0--;
  s.width = x1 - s.x0 + 2;
  s.height = y1 - s.y0 + 2;
  s.at = g_try_malloc_n((size_t)s.width * s.height, sizeof(int));
  int *work = g_try_malloc_n(count, 4 * sizeof(int));
  s.covered = g_try_malloc0(count);
  int n = 0;
  if(s.at && work && s.covered)
  {
    s.depth = work;
    s.cost = work + count;
    s.parent = work + 2 * (size_t)count;
    s.next = work + 3 * (size_t)count;
    memset(s.at, 0xff, sizeof(int) * s.width * s.height);
    for(int i = 0; i < count; i++)
      s.at[(size_t)s.width * (pixels[2 * i + 1] - s.y0) + (pixels[2 * i] - s.x0)] = i;
    _find_depth(&s);
    // what is beyond that is a branch, not the thickness
    const float radius = MAX(2.5f, 1.5f * s.deepest);
    GArray *line = _find_line(&s, radius);
    const int length = line->len;
    float *found = g_new(float, 2 * MAX(length, 2));
    for(int i = 0; i < length; i++) _center(&s, g_array_index(line, int, i), found + 2 * i);
    if(length > 2)
    {
      uint8_t *keep = g_malloc(length);
      int *stack = g_new(int, 4 * length);
      n = _simplify(found, length, 0.4f, keep, stack);
      g_free(keep);
      g_free(stack);
    }
    else
    {
      if(length == 1) memcpy(found + 2, found, sizeof(float) * 2);
      n = 2;
    }
    float most = 0.0f;
    for(int i = 0; i < count; i++)
    {
      const float p[2] = { pixels[2 * i], pixels[2 * i + 1] };
      float least = G_MAXFLOAT;
      for(int k = 0; k + 1 < n; k++) least = MIN(least, _distance2(p, found + 2 * k, found + 2 * k + 2));
      most = MAX(most, least);
    }
    *reach = sqrtf(most);
    *points = found;
    g_array_free(line, TRUE);
  }
  g_free(s.at);
  g_free(work);
  g_free(s.covered);
  return n;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
