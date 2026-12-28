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

#include "gui/app/masques/masques_cut.h"

G_BEGIN_DECLS

/* the model that cuts out what a point shows: the one of darktable's AI object
   mask. It runs on this computer. Without USE_AI everything here is still
   there, and says that there is none. */

typedef enum dt_app_model_state_t
{
  DT_APP_MODEL_NONE = 0, // this app was built without it
  DT_APP_MODEL_MISSING,  // to be downloaded
  DT_APP_MODEL_READY,
} dt_app_model_state_t;

/** any thread */
dt_app_model_state_t dt_app_model_state(void);

/* one thread at a time, not the GUI's: they take seconds */

/** key: what the picture is, so that the same one is not read twice */
gboolean dt_app_model_look(const guint64 key,
                           const uint8_t *rgb,
                           const int width,
                           const int height);

/** about the picture last looked at; a dt_app_cut_ask_t, data is not used */
float *dt_app_model_ask(const dt_app_cut_point_t *points,
                        const int count,
                        gpointer data);

/** gives its memory back */
void dt_app_model_forget(void);

/** what the download weighs, in bytes, 0 if it was not told. Asks GitHub about
 *  that file only: nothing about the photos is sent. */
gint64 dt_app_model_size(void);

/** blocks until it is there. fraction: 0 to 1, from the thread of the caller;
 *  *stop may be set by another thread. The error is a detail for a report; free
 *  it with g_free(). NULL: it is there. */
gchar *dt_app_model_download(void (*fraction)(const double done, gpointer data),
                             gpointer data,
                             const gboolean *stop);

/** for the tests: another model in place of the real one, NULL to give it back */
typedef struct dt_app_model_t
{
  dt_app_model_state_t (*state)(void);
  gboolean (*look)(const guint64 key, const uint8_t *rgb, const int width, const int height);
  dt_app_cut_ask_t ask;
  void (*forget)(void);
  gint64 (*size)(void);
  gchar *(*download)(void (*fraction)(const double done, gpointer data),
                     gpointer data, const gboolean *stop);
} dt_app_model_t;

void dt_app_model_replace(const dt_app_model_t *model);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
