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

#include <glib.h>

G_BEGIN_DECLS

/* drives the app from a file, for the tests under src/tests/gui/ and for the
   trial on a Mac: darktable --conf app/probe=<file>. The file may be a FIFO:
   each line is run when it comes. A line prints "[app] ..." on stdout when it
   is done.

     show grid|photo         tool <id>      close <id>     sheet <id>|-
     key <accelerator>       run <command>  click <name>   advanced on|off
     press <x> <y>           a click on the photo, from 0 to 1 across it
     ready                   wait until the photo is computed (60 s at most)
     sleep <seconds>
     state                   prints everything as JSON
     where <name>            prints [x,y,width,height] in the window, or null
     capture <file.png>      the whole window, whatever the size of the screen;
                             also says how many colors the middle has
     cairo on|off            on a Mac: on before a capture with a photo
     font <name>             the font that was found for that text
     text <name>             all the texts and values shown in it
     log                     the messages of darktable itself
     toast <text>            error <text>   progress <text>|<0 to 1>|end
     quit

   names are those given with gtk_widget_set_name(): "app-tool-<id>" for the
   icons, "app-zone-<zone>" for the zones. */

/** argument is what follows the name of the command, never NULL. Text to
 *  print goes in answer. */
typedef void (*dt_app_probe_t)(const char *argument,
                               GString *answer);

/** for the state: JSON whatever the language of the Mac, that writes 1,5 */
void dt_app_probe_number(GString *json,
                         const double value);
void dt_app_probe_string(GString *json,
                         const char *text);

/** one more command, for the tests of a tool: prefix it with its id */
void dt_app_probe_connect(const char *name,
                          dt_app_probe_t command);

void dt_app_probe_start(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
