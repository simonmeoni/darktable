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

/* the line icons of the app, our own drawings: SVG path data in a 24 x 24 box,
   stroked with 1.6 and round ends in the color of the widget they sit in.
   A tool that needs one more icon passes its own path data the same way. */

#define DT_APP_ICON_IMPORT "M12 4v10M8 10l4 4 4-4M4 16v4h16v-4"
#define DT_APP_ICON_ALBUMS "M3 7h6l2 2h10v10H3z"
#define DT_APP_ICON_FILTER "M4 5h16l-6 8v6l-4-2v-4z"
#define DT_APP_ICON_KEYBOARD "M3 6h18v12H3zM7 10h.1M11 10h.1M15 10h.1M8 14h8"
#define DT_APP_ICON_ADJUST "M4 7h9M17 7h3M4 17h3M11 17h9M15 5v4M9 15v4"
#define DT_APP_ICON_PRESETS "M9 5a6 6 0 1 0 .1 0M15 8a6 6 0 1 1-5 9"
#define DT_APP_ICON_VERSIONS "M4 12a8 8 0 1 0 3-6M4 4v4h4M12 8v5l3 2"
#define DT_APP_ICON_CROP "M7 3v14h14M3 7h14v14"
#define DT_APP_ICON_RETOUCH "M4 15l9-10 7 6-8 9H8zM9 10l6 6"
#define DT_APP_ICON_MASKS "M12 4a8 8 0 1 0 .1 0M12 8a4 4 0 1 0 .1 0"
#define DT_APP_ICON_INFO "M12 4a8 8 0 1 0 .1 0M12 11v5M12 8v.1"
#define DT_APP_ICON_GRID "M4 4h6v6H4zM14 4h6v6h-6zM4 14h6v6H4zM14 14h6v6h-6z"
#define DT_APP_ICON_PHOTO "M4 5h16v14H4z"
#define DT_APP_ICON_BEFORE_AFTER "M12 3v18M4 6h5v12H4M20 6h-5v12h5"
#define DT_APP_ICON_FILMSTRIP "M3 6h18v12H3zM8 6v12M16 6v12"
#define DT_APP_ICON_UNDO "M8 5L4 9l4 4M4 9h10a5 5 0 0 1 0 10h-3"
#define DT_APP_ICON_REDO "M16 5l4 4-4 4M20 9H10a5 5 0 0 0 0 10h3"
#define DT_APP_ICON_FLAG_KEEP "M5 21V4h13l-3 4 3 4H5"
#define DT_APP_ICON_FLAG_REJECT "M6 6l12 12M18 6L6 18"
#define DT_APP_ICON_EYE "M2 12q10-13 20 0q-10 13-20 0zM12 9.5a2.5 2.5 0 1 0 .1 0"
#define DT_APP_ICON_EYE_OFF "M2 12q10-13 20 0q-10 13-20 0zM4 20L20 4"
#define DT_APP_ICON_ERASE "M8 20h12M5 14l8-9 6 5-8 9H8z"
#define DT_APP_ICON_HEAL "M9 3.5a5.5 5.5 0 1 0 .1 0M16 11a5 5 0 1 0 .1 0M9 6.500v5M6.500 9h5"
#define DT_APP_ICON_CLONE "M12 4a3 3 0 0 1 2 5l1 4H9l1-4a3 3 0 0 1 2-5M5 13h14v4H5zM5 20h14"
#define DT_APP_ICON_SUBJECT "M12 4a3.500 3.500 0 1 0 .1 0M5 20q1-8 7-8t7 8z"
#define DT_APP_ICON_SKY "M7 17a4 4 0 0 1 0-8a5 5 0 0 1 9-1a4 4 0 0 1 1 9z"
#define DT_APP_ICON_BACKGROUND "M4 4h16v16H4zM12 8a4 4 0 1 0 .1 0"
#define DT_APP_ICON_OBJECT "M4 8V4h4M16 4h4v4M20 16v4h-4M8 20H4v-4M9 9h6v6H9z"
#define DT_APP_ICON_BRUSH "M20 4L10 14M10 14c-3 0-4 2-4 5c3 1 6-1 6-3z"
#define DT_APP_ICON_GRADIENT_LINEAR "M4 6h16M4 12h16M4 18h16M12 3v18"
#define DT_APP_ICON_GRADIENT_RADIAL "M12 5a7 7 0 1 0 .1 0M12 9a3 3 0 1 0 .1 0"
#define DT_APP_ICON_LUMINANCE "M12 4a8 8 0 1 0 .1 0M12 4v16M12 8h6M12 12h8M12 16h6"
#define DT_APP_ICON_COPY "M8 8h12v12H8zM16 8V4H4v12h4"
#define DT_APP_ICON_PASTE "M7 5H4v16h16V5h-3M8 3h8v4H8zM8 13h8M8 16h5"
#define DT_APP_ICON_PLUS "M12 5v14M5 12h14"
#define DT_APP_ICON_PICKER "M14 6l4 4M12 8l4 4-8 8H4v-4zM15 5a2.500 2.500 0 0 1 4 4"
#define DT_APP_ICON_CHEVRON "M9 6l6 6-6 6"
#define DT_APP_ICON_TRASH "M5 7h14M9 7V4h6v3M7 7l1 13h8l1-13"
#define DT_APP_ICON_NEXT "M6 5l8 7-8 7zM17 5v14"
#define DT_APP_ICON_DOTS "M5 12h.1M12 12h.1M19 12h.1"

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
