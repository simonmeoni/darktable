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

/* what the system says of the media of a disk: can it be taken out of its
   reader, as the card of a camera or a USB stick, or not, as an external SSD
   or a network disk? */

typedef enum dt_app_media_t
{
  DT_APP_MEDIA_UNKNOWN = 0,
  DT_APP_MEDIA_FIXED,
  DT_APP_MEDIA_REMOVABLE,
} dt_app_media_t;

/** path: a folder of that disk. From any thread. */
dt_app_media_t dt_app_disk_media(const char *path);

/** the same, for a folder of /sys/dev/block. For the tests. */
dt_app_media_t dt_app_disk_media_of_block(const char *block);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
