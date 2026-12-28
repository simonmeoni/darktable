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

#include "gui/app/prereglages/prereglages_read.h"
#include "gui/app/reglages/reglages_calc.h"

G_BEGIN_DECLS

/* from the settings of Lightroom to our sliders, with what became of each one.
   Numbers in, numbers out, as reglages_calc.h. No Lightroom was at hand to
   compare: "repris" means the same setting on a scale still to be adjusted, not
   the same image.

   The scale of each, and where it comes from:
   - vignette, clarity, grain: that of develop/lightroom.c, which darktable's
     developers compared with Lightroom's renders, set on our own sliders
     through dt_app_part_encode() and dt_app_part_decode()
   - the four sliders of the parametric curve: the model of develop/lightroom.c,
     put in the curve with its points
   - exposure: 1 for 1, both are in EV; temperature: 1 for 1, both are in K
   - the hues of the grading: 1 for 1, both are degrees with red at 0
   - the temperature of a file that is not raw, -100 to 100: the same distance
     on both sides for the eye, which goes by 1 / K. Our choice, develop/
     lightroom.c has none: a full slider is the way from the light of the day to
     the end of our slider, 54 mired, about the 9 steps of a camera
   - all the others: 1 for 1, our sliders have the range of Lightroom's by
     design (app/DESIGN.md)
   - the process versions before 2012: from the values of their neutral sliders,
     see _old_process() */

typedef enum dt_app_verdict_t
{
  DT_APP_VERDICT_KEPT = 0, // "Repris"
  DT_APP_VERDICT_NEAR,     // "Approché"
  DT_APP_VERDICT_LEFT,     // "Ignoré"
  DT_APP_VERDICTS
} dt_app_verdict_t;

/** a line of the report */
typedef struct dt_app_report_line_t
{
  char *label; // "Hautes lumières"
  char *value; // of the file, as it is written here: "-0,30"
  const char *why;
  dt_app_verdict_t verdict;
} dt_app_report_line_t;

typedef struct dt_app_translation_t
{
  dt_app_settings_t s;           // only what is in has and in has_curve
  gboolean has[DT_APP_SETTINGS];
  gboolean has_curve[DT_APP_CURVES];
  /** the temperature is -100 to 100 from that of the photo, not in K */
  gboolean relative;
  GPtrArray *lines;              // dt_app_report_line_t
  int zero;                      // settings in the file that change nothing
  GPtrArray *words;              // char *: names of the file that say nothing of the image
} dt_app_translation_t;

/** photo: these are the settings of a photo, not a preset: its frame and its
 *  retouch are taken care of elsewhere, the report says so */
dt_app_translation_t *dt_app_lr_translate(const dt_app_lr_file_t *file,
                                          const gboolean photo);

/** the file has the switch of this section, "EnableToneCurve", and it is off */
gboolean dt_app_lr_is_off(const dt_app_lr_file_t *file,
                          const char *section);

/** nothing in it, to be filled by hand */
dt_app_translation_t *dt_app_translation_new(void);

void dt_app_translation_free(dt_app_translation_t *t);

/** adds a line to the report; a number gets its comma. why is not copied. */
void dt_app_translation_say(dt_app_translation_t *t,
                            const char *label,
                            const char *value,
                            const dt_app_verdict_t verdict,
                            const char *why);

int dt_app_translation_count(const dt_app_translation_t *t,
                             const dt_app_verdict_t verdict);

/** the parts that a translation writes */
guint32 dt_app_translation_parts(const dt_app_translation_t *t);

/** puts the translation in s, the settings of a photo before it. amount: 0
 *  gives base, 100 the preset, 200 twice the way. A hue, black and white and
 *  the choices have no middle: they are those of the preset from 1 on. */
void dt_app_translation_mix(const dt_app_translation_t *t,
                            const double amount,
                            const dt_app_settings_t *base,
                            const dt_app_camera_t *camera,
                            dt_app_settings_t *s);

/** "Repris", "Approché", "Ignoré" */
const char *dt_app_verdict_text(const dt_app_verdict_t verdict);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
