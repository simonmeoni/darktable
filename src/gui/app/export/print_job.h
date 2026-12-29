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
#include "gui/app/export/export_pixels.h"

#if defined(HAVE_PRINT) && !defined(_WIN32)
#define DT_APP_PRINT 1
#include "common/printing.h"
#endif

G_BEGIN_DECLS

#ifdef DT_APP_PRINT

/* prints one photo on one sheet of paper. Papers, layout, PDF and what is said
   to CUPS are those of darktable's print view; the pixels are those of an
   export with the same profile. */

typedef struct dt_app_printer_t
{
  dt_printer_info_t info;
  char label[128]; // as the person knows it
  GList *papers; // dt_paper_info_t
  GList *media;  // dt_medium_info_t, NULL when the printer has no choice
} dt_app_printer_t;

/** asks CUPS, in the background, the default printer first; changed() is then
 *  called on the GUI thread, also when nothing changed */
void dt_app_print_search(void (*changed)(void));

/** the last answer: dt_app_printer_t, valid until the next changed(). NULL
 *  before the first one, and when there is no printer: see known */
const GList *dt_app_printers(gboolean *known);

typedef struct dt_app_print_t
{
  dt_imgid_t imgid;
  char printer[128];     // its label
  dt_print_info_t info;  // printer, paper, medium, margins. Its profile and
                         // whether it is landscape are filled by the job
  double width, height;  // cm, in either direction. 0: as large as it can be
  char icc[256];         // see export_icc.h; "": colors left to the printer
  dt_app_export_sharpen_t sharpen;
} dt_app_print_t;

/** where a photo of width x height goes on the page: box 0 of page, by the
 *  layout of darktable. FALSE if it does not fit within the margins. */
gboolean dt_app_print_layout(dt_app_print_t *print,
                             const int width,
                             const int height,
                             dt_images_box *page);

/** in the background; says when the printer has it, or why not. GUI thread. */
void dt_app_print_start(const dt_app_print_t *print);

/** those that wait too. GUI thread */
gboolean dt_app_print_is_running(void);

/** what the printer does not have yet never goes there. GUI thread */
void dt_app_print_stop_all(void);

/** for the tests */
void dt_app_print_describe(GString *json);

#endif

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
