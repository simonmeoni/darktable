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

#include "gui/app/revue/revue_photo.h"

G_BEGIN_DECLS

/* the contact sheet: each correction before and after, side by side, before any
   is made. */

typedef struct dt_app_pair_t
{
  const dt_app_picture_t *picture;
  const dt_app_patch_t *patch;
  int index;        // for who opened it
  float score;      // the first ones are those of the smallest score
  gboolean unsure;  // "À vérifier"
  gboolean refused;
} dt_app_pair_t;

typedef struct dt_app_pairs_t
{
  dt_app_pair_t *list; // taken
  int count;
  /** the button: with %d for how many are kept; when there is one only */
  const char *keep, *keep_one;
  /** the button was clicked: refused tells which are not to be. The sheet is
   *  closed after it. */
  void (*kept)(const dt_app_pair_t *list,
               const int count);
  /** always, in the end: what the pairs point to is not used any more */
  void (*closed)(void);
} dt_app_pairs_t;

void dt_app_pairs_register(void);
void dt_app_pairs_open(const dt_app_pairs_t *pairs);

/** for the tests */
void dt_app_pairs_describe(GString *json);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
