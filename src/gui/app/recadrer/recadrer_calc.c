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

#include "gui/app/recadrer/recadrer_calc.h"

#include "common/image.h"

#include <float.h>
#include <math.h>
#include <string.h>

/* ---- formats ---- */

static const int _sides[DT_APP_FORMATS][2] =
  { { 0, 0 }, { 3, 2 }, { 4, 5 }, { 1, 1 }, { 16, 9 } };

gboolean dt_app_format_sides(const dt_app_format_t format,
                             int *width,
                             int *height)
{
  if(format <= DT_APP_FORMAT_FREE || format >= DT_APP_FORMATS) return FALSE;
  *width = _sides[format][0];
  *height = _sides[format][1];
  return TRUE;
}

double dt_app_format_ratio(const dt_app_format_t format,
                           const gboolean turned,
                           const double aspect)
{
  int w, h;
  if(!dt_app_format_sides(format, &w, &h)) return 0.0;
  return (turned ? (double)h / w : (double)w / h) / aspect;
}

// ratio_d is the long side, negative when the frame does not lie as the photo
void dt_app_format_to_module(const dt_app_format_t format,
                             const gboolean turned,
                             const double aspect,
                             int *ratio_d,
                             int *ratio_n)
{
  int w, h;
  *ratio_d = *ratio_n = 0;
  if(!dt_app_format_sides(format, &w, &h)) return;
  const gboolean lying = w == h ? aspect >= 1.0 : (w > h) != turned;
  *ratio_d = lying == (aspect >= 1.0) ? MAX(w, h) : -MAX(w, h);
  *ratio_n = MIN(w, h);
}

gboolean dt_app_format_from_module(const int ratio_d,
                                   const int ratio_n,
                                   const double aspect,
                                   dt_app_format_t *format,
                                   gboolean *turned)
{
  *format = DT_APP_FORMAT_FREE;
  *turned = FALSE;
  // -1, -1: never used
  if(ratio_n <= 0) return ratio_n < 0 || ratio_d == 0;
  for(int f = DT_APP_FORMAT_FREE + 1; f < DT_APP_FORMATS; f++)
  {
    const int w = _sides[f][0], h = _sides[f][1];
    if(abs(ratio_d) * MIN(w, h) != ratio_n * MAX(w, h)) continue;
    *format = f;
    const gboolean lying = (ratio_d > 0) == (aspect >= 1.0);
    *turned = w != h && (w > h) != lying;
    return TRUE;
  }
  return FALSE;
}

/* ---- the frame ---- */

dt_app_frame_t dt_app_frame_biggest(const double ratio)
{
  if(ratio <= 0.0) return (dt_app_frame_t){ 0.0, 0.0, 1.0, 1.0 };
  const double w = MIN(ratio, 1.0), h = MIN(1.0 / ratio, 1.0);
  return (dt_app_frame_t){ (1.0 - w) / 2.0, (1.0 - h) / 2.0, w, h };
}

int dt_app_frame_grip(const dt_app_frame_t *f,
                      const double width,
                      const double height,
                      const double x,
                      const double y,
                      const double reach)
{
  const double left = f->x * width, right = left + f->w * width;
  const double top = f->y * height, bottom = top + f->h * height;
  if(x < left - reach || x > right + reach || y < top - reach || y > bottom + reach)
    return DT_APP_GRIP_NONE;

  // in a small frame the middle still moves it
  const double rx = MIN(reach, (right - left) / 4.0), ry = MIN(reach, (bottom - top) / 4.0);
  int grip = 0;
  if(x < left + rx)
    grip |= DT_APP_GRIP_LEFT;
  else if(x > right - rx)
    grip |= DT_APP_GRIP_RIGHT;
  if(y < top + ry)
    grip |= DT_APP_GRIP_TOP;
  else if(y > bottom - ry)
    grip |= DT_APP_GRIP_BOTTOM;
  return grip ? grip : DT_APP_GRIP_INSIDE;
}

dt_app_frame_t dt_app_frame_drag(const dt_app_frame_t *start,
                                 const int grip,
                                 const double dx,
                                 const double dy,
                                 const double ratio)
{
  dt_app_frame_t f = *start;
  if(grip == DT_APP_GRIP_NONE) return f;
  if(grip & DT_APP_GRIP_INSIDE)
  {
    f.x = CLAMP(f.x + dx, 0.0, 1.0 - f.w);
    f.y = CLAMP(f.y + dy, 0.0, 1.0 - f.h);
    return f;
  }

  double x1 = f.x + f.w, y1 = f.y + f.h;
  if(grip & DT_APP_GRIP_LEFT) f.x = CLAMP(f.x + dx, 0.0, x1 - DT_APP_FRAME_MIN);
  if(grip & DT_APP_GRIP_RIGHT) x1 = CLAMP(x1 + dx, f.x + DT_APP_FRAME_MIN, 1.0);
  if(grip & DT_APP_GRIP_TOP) f.y = CLAMP(f.y + dy, 0.0, y1 - DT_APP_FRAME_MIN);
  if(grip & DT_APP_GRIP_BOTTOM) y1 = CLAMP(y1 + dy, f.y + DT_APP_FRAME_MIN, 1.0);
  f.w = x1 - f.x;
  f.h = y1 - f.y;
  if(ratio <= 0.0) return f;

  // the side that is held leads, the other one follows
  const double least = MAX(DT_APP_FRAME_MIN, DT_APP_FRAME_MIN * ratio);
  const double most = MIN(1.0, ratio);
  const double w = grip & (DT_APP_GRIP_LEFT | DT_APP_GRIP_RIGHT) ? f.w : f.h * ratio;
  f.w = CLAMP(w, MIN(least, most), most);
  f.h = f.w / ratio;
  if(grip & DT_APP_GRIP_LEFT) f.x = x1 - f.w;
  if(grip & DT_APP_GRIP_TOP) f.y = y1 - f.h;
  f.x = CLAMP(f.x, 0.0, 1.0 - f.w);
  f.y = CLAMP(f.y, 0.0, 1.0 - f.h);
  return f;
}

dt_app_frame_t dt_app_frame_mirrored(const dt_app_frame_t *f)
{
  return (dt_app_frame_t){ MAX(0.0, 1.0 - f->x - f->w), f->y, f->w, f->h };
}

gboolean dt_app_frame_is_whole(const dt_app_frame_t *f)
{
  return f->x < 1e-4 && f->y < 1e-4 && f->w > 1.0 - 1e-4 && f->h > 1.0 - 1e-4;
}

/* ---- straightening and perspective ---- */

int dt_app_orientation_mirrored(const int orientation)
{
  // darktable mirrors first and exchanges x and y last
  return orientation ^ (orientation & ORIENTATION_SWAP_XY ? ORIENTATION_FLIP_Y
                                                          : ORIENTATION_FLIP_X);
}

static double _turning(const int orientation)
{
  const gboolean odd = ((orientation & ORIENTATION_FLIP_X) != 0)
    ^ ((orientation & ORIENTATION_FLIP_Y) != 0) ^ ((orientation & ORIENTATION_SWAP_XY) != 0);
  return odd ? -1.0 : 1.0;
}

// lensshift at 100: one side is 1.8 times smaller. Further, with both, little
// would be left of the photo.
#define STRONGEST 0.6

// ashift counts all three the other way round
void dt_app_tilt_to_module(const dt_app_tilt_t *t,
                           const int orientation,
                           float *rotation,
                           float *vertical,
                           float *horizontal)
{
  const gboolean swap = (orientation & ORIENTATION_SWAP_XY) != 0;
  const double v = swap ? t->horizontal : t->vertical;
  const double h = swap ? t->vertical : t->horizontal;
  // adding 0 turns a -0 into 0
  *rotation = -t->angle * _turning(orientation) + 0.0;
  *vertical = (orientation & ORIENTATION_FLIP_Y ? v : -v) * STRONGEST / 100.0 + 0.0;
  *horizontal = (orientation & ORIENTATION_FLIP_X ? h : -h) * STRONGEST / 100.0 + 0.0;
}

static double _rounded(const double value,
                       const double steps)
{
  return round(value * steps) / steps + 0.0;
}

void dt_app_tilt_from_module(const float rotation,
                             const float vertical,
                             const float horizontal,
                             const int orientation,
                             dt_app_tilt_t *t)
{
  const gboolean swap = (orientation & ORIENTATION_SWAP_XY) != 0;
  const double v = orientation & ORIENTATION_FLIP_Y ? vertical : -vertical;
  const double h = orientation & ORIENTATION_FLIP_X ? horizontal : -horizontal;
  t->angle = _rounded(-rotation * _turning(orientation), 1000.0);
  t->vertical = _rounded(100.0 / STRONGEST * (swap ? h : v), 100.0);
  t->horizontal = _rounded(100.0 / STRONGEST * (swap ? v : h), 100.0);
}

// iop/ashift.c, _homography() in its generic mode, without what is neutral
static void _place(const double width,
                   const double height,
                   const double rotation,
                   const double vertical,
                   const double horizontal,
                   double *x,
                   double *y)
{
  const double phi = rotation * G_PI / 180.0, c = cos(phi), s = sin(phi);
  const double dx = *x - width / 2.0, dy = *y - height / 2.0;
  const double down = c * dy - s * dx + height / 2.0;
  const double right = s * dy + c * dx + width / 2.0;

  const double ev = exp(vertical), eh = exp(horizontal);
  const double x1 = 0.5 * (ev - 1.0) * width / height * down + 2.0 * ev / (ev + 1.0) * right
                    - 0.5 * (ev - 1.0) * width / (ev + 1.0);
  const double y1 = ev * down;
  const double w1 = (ev - 1.0) / height * down + 1.0;

  const double y2 = 0.5 * (eh - 1.0) * height / width * x1 + 2.0 * eh / (eh + 1.0) * y1
                    - 0.5 * (eh - 1.0) * height / (eh + 1.0) * w1;
  const double w2 = (eh - 1.0) / width * x1 + w1;
  *x = eh * x1 / w2;
  *y = y2 / w2;
}

static gboolean _solve(const double a[3][4],
                       double out[3])
{
  double m[3][4];
  memcpy(m, a, sizeof(m));
  for(int i = 0; i < 3; i++)
  {
    int p = i;
    for(int r = i + 1; r < 3; r++)
      if(fabs(m[r][i]) > fabs(m[p][i])) p = r;
    if(fabs(m[p][i]) < 1e-9) return FALSE;
    for(int k = 0; k < 4; k++)
    {
      const double swap = m[i][k];
      m[i][k] = m[p][k];
      m[p][k] = swap;
    }
    for(int r = 0; r < 3; r++)
    {
      if(r == i) continue;
      const double f = m[r][i] / m[i][i];
      for(int k = i; k < 4; k++) m[r][k] -= f * m[i][k];
    }
  }
  for(int i = 0; i < 3; i++) out[i] = m[i][3] / m[i][i];
  return TRUE;
}

void dt_app_tilt_box(const double width,
                     const double height,
                     const float rotation,
                     const float vertical,
                     const float horizontal,
                     double box[4])
{
  box[0] = box[1] = 0.0;
  box[2] = box[3] = 1.0;
  if(rotation == 0.0f && vertical == 0.0f && horizontal == 0.0f) return;

  double x[4] = { 0.0, width, width, 0.0 }, y[4] = { 0.0, 0.0, height, height };
  double x0 = DBL_MAX, y0 = DBL_MAX, x1 = -DBL_MAX, y1 = -DBL_MAX, mx = 0.0, my = 0.0;
  for(int i = 0; i < 4; i++)
  {
    _place(width, height, rotation, vertical, horizontal, &x[i], &y[i]);
    x0 = MIN(x0, x[i]);
    y0 = MIN(y0, y[i]);
    x1 = MAX(x1, x[i]);
    y1 = MAX(y1, y[i]);
    mx += x[i] / 4.0;
    my += y[i] / 4.0;
  }

  // a box around cx, cy, t times the photo, is on the right side of an edge of
  // normal n when n.c + t (|nx| width + |ny| height) / 2 <= d. The biggest t is
  // where three of the four edges stop it.
  double edge[4][4];
  for(int i = 0; i < 4; i++)
  {
    const int j = (i + 1) % 4;
    double nx = y[j] - y[i], ny = x[i] - x[j];
    const double length = hypot(nx, ny);
    if(length < 1e-9) return;
    if(nx * (mx - x[i]) + ny * (my - y[i]) > 0.0)
    {
      nx = -nx;
      ny = -ny;
    }
    nx /= length;
    ny /= length;
    edge[i][0] = nx;
    edge[i][1] = ny;
    edge[i][2] = (fabs(nx) * width + fabs(ny) * height) / 2.0;
    edge[i][3] = nx * x[i] + ny * y[i];
  }
  double best[3] = { mx, my, 0.0 };
  int ties = 0;
  for(int without = 0; without < 4; without++)
  {
    double three[3][4], found[3];
    for(int i = 0, k = 0; i < 4; i++)
      if(i != without) memcpy(three[k++], edge[i], sizeof(edge[i]));
    if(!_solve(three, found) || found[2] < best[2] - 1e-9) continue;
    const double *e = edge[without];
    if(e[0] * found[0] + e[1] * found[1] + e[2] * found[2] > e[3] + 1e-6 * width) continue;
    // between two parallel edges the box may slide: it stays in the middle
    ties = found[2] > best[2] + 1e-9 ? 0 : ties;
    for(int i = 0; i < 2; i++) best[i] = (best[i] * ties + found[i]) / (ties + 1);
    best[2] = found[2];
    ties++;
  }
  if(best[2] <= 0.0) return;

  // a pixel less: the ones of the edge are mixed with black
  const double w = MAX(best[2] * width / 2.0 - 1.0, 1.0);
  const double h = w * height / width;
  box[0] = CLAMP((best[0] - w - x0) / (x1 - x0), 0.0, 1.0);
  box[1] = CLAMP((best[1] - h - y0) / (y1 - y0), 0.0, 1.0);
  box[2] = CLAMP((best[0] + w - x0) / (x1 - x0), 0.0, 1.0);
  box[3] = CLAMP((best[1] + h - y0) / (y1 - y0), 0.0, 1.0);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
