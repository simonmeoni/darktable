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

#include "common/darktable.h"

G_BEGIN_DECLS

/* The corrections of the photo in the photo view: discs and strokes, each
   copied from its source. They are darktable's own: shapes of its "retouch"
   module, that darktable 5.8.0 reads and shows. The module holds 300 of them;
   beyond, another instance of it is opened: a pass.

   For the GUI thread, in the photo view only (dt_app_photo()); elsewhere
   nothing is done. The list and the ids come from the history in memory: they
   stay the same after undo and redo.

   Each change is one undo step. To make one of several:

     dt_app_corrections_begin();
     dt_app_corrections_add(list, count, NULL);
     dt_app_corrections_remove(ids, n);
     dt_app_corrections_end();

   Places are u, v and lengths a fraction of the smallest side: see
   app_shell.h. */

typedef enum dt_app_correction_tool_t
{
  DT_APP_ERASE = 0, // an object painted over: heals, from a source looked for farther
  DT_APP_HEAL,      // copies the texture and matches the light at the edges
  DT_APP_CLONE,     // copies as it is
  DT_APP_OTHER,     // made in advanced mode (blur, fill): can be moved, turned
                    // off and removed
} dt_app_correction_tool_t;

/** softness of the edge at most */
#define DT_APP_CORRECTION_SOFT_MAX 1.0f

typedef struct dt_app_correction_t
{
  dt_mask_id_t id;
  dt_app_correction_tool_t tool;
  /** 1: a disc. More: the line followed by a stroke, a hair or a scratch.
   *  2 * count floats. Of an ellipse or a path of advanced mode: its center,
   *  or its corners. */
  int count;
  float *points;
  /** made by a click: only the first point is a place that was asked for. When
   *  another dust is too near for a clean edge between them, its area goes
   *  along a line to that one: see dt_app_correction_fit(). */
  gboolean clicked;
  float radius;     // of the full part: what is inside is all replaced
  float soft;       // how far the edge fades beyond it, as a part of radius, 0
                    // to DT_APP_CORRECTION_SOFT_MAX (more if made in darktable)
  /** the area asked for. radius and soft are those of the photo, that
   *  dt_app_correction_fit() set near them. The same until another photo is
   *  opened: they are not in the sidecar. */
  float asked_radius, asked_soft;
  float opacity;    // 0 to 1
  float source[2];  // where the first point is copied from
  gboolean disabled;// kept, without effect
  int pass;         // 1 for the first instance of the module

  /** the source was chosen by the app, not by hand. When adding: TRUE looks
   *  for one, FALSE takes source as given. */
  gboolean auto_source;

  /** the source was placed by hand since the app was started: it stays there,
   *  whatever becomes of the area */
  gboolean by_hand;
  /** and nothing good was found: "À vérifier". Known until another photo is
   *  opened. */
  gboolean doubt;
  /** when adding, with auto_source: radius, soft, asked_radius, asked_soft,
   *  source and doubt were already found, by another thread */
  gboolean found;
} dt_app_correction_t;

/** to the outer edge: nothing is changed beyond */
static inline float dt_app_correction_edge(const dt_app_correction_t *c)
{
  return c->radius * (1.0f + c->soft);
}

/** where the colors of the photo are read, to choose sources. sample() gets
 *  count places u, v and writes 3 values from 0 to 1 for each, gamma encoded,
 *  and 0 in state, or 1 where nothing is known. */
typedef struct dt_app_sampler_t
{
  void (*sample)(gpointer data,
                 const float *points,
                 const size_t count,
                 float *rgb,
                 uint8_t *state);
  gpointer data;
  float detail; // its smallest detail (a pixel), as a length
} dt_app_sampler_t;

/** all of them, in the order they are applied: dt_app_correction_t, to free
 *  with dt_app_corrections_free() */
GList *dt_app_corrections_list(void);
void dt_app_corrections_free(GList *corrections);

/** NULL if there is no such one; free with dt_app_correction_free() */
dt_app_correction_t *dt_app_correction_get(const dt_mask_id_t id);
dt_app_correction_t *dt_app_correction_copy(const dt_app_correction_t *c);
void dt_app_correction_free(dt_app_correction_t *c);

/** how many, and in how many passes (may be NULL) */
int dt_app_corrections_count(int *passes);

/** shapes made in darktable on a scale of the wavelets: they correct a part of
 *  the detail only. They work as they did, and are nowhere else here: neither
 *  in the list, nor counted, nor found by their id. */
int dt_app_corrections_elsewhere(void);

/** the module of darktable that has some, of ours or not, is turned off: none
 *  of them is seen. Adding one turns it on again. */
gboolean dt_app_corrections_off(void);

/** turns it on, in one step */
void dt_app_corrections_turn_on(void);

/** adds them all, in one step, over the ones already there. id, pass, source
 *  and doubt are written in the list. A source never falls on another defect
 *  of the list nor on a correction. The areas are fitted, as by
 *  dt_app_correction_fit() from radius and soft, where auto_source. sampler
 *  NULL: the photo as it is on screen, less precise than the photo itself unless it is shown at 100 %.
 *  Returns how many were added: all, or 0. */
int dt_app_corrections_add(dt_app_correction_t *corrections,
                           const int count,
                           const dt_app_sampler_t *sampler);

/** adds them to a photo that is not on screen: dev belongs to the calling
 *  thread and has no interface. Their sources are already found. Nothing is
 *  shown, remembered nor recorded for an undo: the history is to be written by
 *  the caller, unless fewer than count were added. */
int dt_app_corrections_add_closed(struct dt_develop_t *dev,
                                  dt_app_correction_t *corrections,
                                  const int count);

/** as dt_app_corrections_list(), for a photo that is not on screen: from any
 *  thread. What is only remembered (asked_radius, auto_source, doubt) is not
 *  known. */
GList *dt_app_corrections_list_closed(struct dt_develop_t *dev);

/** gives the correction of that id its new tool, points, radius, softness,
 *  opacity, source and state. What is as dt_app_correction_get() gives it
 *  stays to the byte in darktable's shape, even what c does not tell: the
 *  widths along a brush, its density, its curve, its name. FALSE if there is
 *  no such one. */
gboolean dt_app_correction_change(const dt_app_correction_t *c);

/** these return how many were found */
int dt_app_corrections_remove(const dt_mask_id_t *ids,
                              const int count);
/** all of ours, or all of those of dt_app_corrections_elsewhere() */
int dt_app_corrections_remove_all(const gboolean elsewhere);
int dt_app_corrections_enable(const dt_mask_id_t *ids,
                              const int count,
                              const gboolean enabled);

/** sets radius and soft near asked_radius and asked_soft, so that no dust is on
 *  the edge: it would be spread all over the area. A dust that a stroke touches
 *  is inside. Exactly as asked for a clone, or where nothing is better.
 *  A click too near to another dust for that goes along a line around both, if
 *  that one is corrected before it or is under the ring; it is fitted again, in
 *  the same step, when that one changes. */
void dt_app_correction_fit(dt_app_correction_t *c,
                           const dt_app_sampler_t *sampler);

/** it reads what it is to remove */
gboolean dt_app_correction_on_its_source(const dt_app_correction_t *c);

/** looks again for the best source of c, that is not changed in the photo
 *  until dt_app_correction_change() */
void dt_app_correction_find_source(dt_app_correction_t *c,
                                   const dt_app_sampler_t *sampler);

/** proposes another source, each time a new one, then the first again.
 *  FALSE: there is no other. */
gboolean dt_app_correction_other_source(const dt_mask_id_t id,
                                        const dt_app_sampler_t *sampler);

/** a dust is under that place, or almost, that no correction covers */
gboolean dt_app_corrections_leave_a_dust(const float u,
                                         const float v);

/** shows the photo without that correction, and changes nothing else: no
 *  history, no undo step. NO_MASKID: with all of them again. */
void dt_app_correction_leave_out(const dt_mask_id_t id);

/** several changes in one undo step; may be nested. The photo follows each
 *  change. */
void dt_app_corrections_begin(void);
void dt_app_corrections_end(void);

/** what is only remembered (sources chosen, doubts) belongs to one photo */
void dt_app_corrections_forget(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
