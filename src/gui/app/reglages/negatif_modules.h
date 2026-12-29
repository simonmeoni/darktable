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

#include "develop/develop.h"
#include "gui/app/reglages/negatif_calc.h"
#include "gui/app/reglages/reglages_calc.h"

G_BEGIN_DECLS

/* the conversion of a negative in the modules of a photo, that on screen or any
   other.

   darktable's negadoctor turns the photo. The modules before it see the
   negative, where lighter is darker and warmer is colder. So the instances of
   the app that would be there are moved after it as long as it is on (the
   order of the modules is a part of the settings of each photo), and
   temperature and tint go to DT_APP_PART_WARMTH. A tone mapper that darktable
   put on a raw is switched off: negadoctor gives a finished print already. */

typedef struct dt_app_negative_state_t
{
  gboolean converted; // turned, or it would be without the closed eye
  gboolean off;       // the eye is closed: the negative is shown
  gboolean elsewhere; // set in darktable, n is the nearest
  dt_app_negative_t n;
} dt_app_negative_state_t;

void dt_app_negative_read(const dt_develop_t *dev, dt_app_negative_state_t *state);

/** the photo is shown as a positive now */
gboolean dt_app_negative_is_on(const dt_develop_t *dev);

/** how it is turned, for what is before it. FALSE if it is not */
gboolean dt_app_negative_params(const dt_develop_t *dev, dt_app_negative_params_t *params);

/** the camera of the photo becomes that of a positive if it is one */
void dt_app_negative_camera(const dt_develop_t *dev, dt_app_camera_t *camera);

/** FALSE: the photo is like that already */
gboolean dt_app_negative_differs(const dt_develop_t *dev, const dt_app_negative_state_t *state);

/** writes it in the history. The undo step is up to the caller. After a
 *  conversion, or the end of one, read the other settings again */
void dt_app_negative_write(dt_develop_t *dev, const dt_app_negative_state_t *state);

/** TRUE: before that state is written, DT_APP_PART_WARMTH has to be made. The
 *  white balance of the negative waits there for its return */
gboolean dt_app_negative_needs_place(const dt_develop_t *dev,
                                     const dt_app_negative_state_t *state);

/** puts the instances of the app after the conversion, if there is one: to be
 *  called when one was made. TRUE if some were moved */
gboolean dt_app_negative_order(dt_develop_t *dev);

/** the same question, without moving them */
gboolean dt_app_negative_in_order(const dt_develop_t *dev);

/* ---- looking at the scan ---- */

typedef struct dt_app_negative_look_t
{
  int film;           // as in dt_app_negative_ask_t
  gboolean shared;    // base and slopes are those of another photo of the roll
  gboolean has_base;
  float base[3], slope[3];
  gboolean pick;      // the film is bare at that place: it gives the base
  gboolean sample;    // only what the scan is at that place
  float at[2];        // in the original, 0 to 1
} dt_app_negative_look_t;

typedef struct dt_app_negative_seen_t
{
  dt_app_negative_doubt_t doubt;
  dt_app_negative_film_t film;
  gboolean positive;  // the film of another photo was asked for, on no negative
  gboolean colors;    // a film said to be black and white has some
  gboolean sampled;
  float rgb[3];       // the scan at that place, as negadoctor receives it
  double XYZ[3];      // the positive there
} dt_app_negative_seen_t;

/** to put the conversion of a photo on another one: what to look for there, and
 *  what comes out of it */
dt_app_negative_look_t dt_app_negative_roll(const dt_app_negative_state_t *from);
dt_app_negative_t dt_app_negative_for_roll(const dt_app_negative_state_t *from,
                                           const dt_app_negative_seen_t *seen);

/** dev is one that no view shows, with its photo loaded: it is converted, not
 *  written. Slow, for a job */
void dt_app_negative_look(dt_develop_t *dev,
                          const dt_app_negative_look_t *look,
                          dt_app_negative_seen_t *seen);

/** what was asked for */
typedef enum dt_app_negative_reason_t
{
  DT_APP_NEGATIVE_CONVERT = 0, // everything anew
  DT_APP_NEGATIVE_FILM,        // the sliders stay
  DT_APP_NEGATIVE_GRAY
} dt_app_negative_reason_t;

/** what was seen goes in the conversion. FALSE: there is nothing to do with it */
gboolean dt_app_negative_apply(dt_app_negative_state_t *state,
                               const dt_app_negative_reason_t reason,
                               const dt_app_negative_seen_t *seen);

/** the same for the photo on screen, in a job, after those asked before. done
 *  runs on the GUI thread; the photo on screen may be another one by then. FALSE:
 *  that photo is being looked at already, and the person is told */
typedef void (*dt_app_negative_done_t)(const dt_imgid_t imgid,
                                       const dt_app_negative_seen_t *seen,
                                       gpointer data);
gboolean dt_app_negative_look_start(const dt_app_negative_look_t *look,
                                    dt_app_negative_done_t done,
                                    gpointer data);
gboolean dt_app_negative_looking(void);

/** whether a photo looks like a negative, from the small image darktable has of it:
 *  neither the library nor the history is read. done runs on the GUI thread */
typedef void (*dt_app_negative_guessed_t)(const dt_imgid_t imgid,
                                          const gboolean likely);
void dt_app_negative_guess(const dt_imgid_t imgid,
                           dt_app_negative_guessed_t done);

G_END_DECLS


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
