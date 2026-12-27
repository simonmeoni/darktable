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

#include "gui/app/importer/importer_disk.h"

#include <glib/gstdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif
#ifdef __linux__
#include <sys/sysmacros.h>
#endif

#ifndef _WIN32
// the first word of a small file, NULL if there is none. To free.
static char *_word(const char *folder,
                   const char *name)
{
  char *path = g_build_filename(folder, name, NULL), *text = NULL;
  if(!g_file_get_contents(path, &text, NULL, NULL)) text = NULL;
  g_free(path);
  return text ? g_strstrip(text) : NULL;
}
#endif

dt_app_media_t dt_app_disk_media_of_block(const char *block)
{
#ifdef _WIN32
  return DT_APP_MEDIA_UNKNOWN;
#else
  char *disk = realpath(block, NULL);
  if(!disk) return DT_APP_MEDIA_UNKNOWN;
  char *removable = _word(disk, "removable");
  if(!removable)
  {
    // a partition is in the folder of its disk
    *strrchr(disk, '/') = '\0';
    removable = _word(disk, "removable");
  }
  dt_app_media_t media = DT_APP_MEDIA_UNKNOWN;
  // an encrypted disk or a file mounted as one does not say what it is on
  char *name = g_path_get_basename(disk);
  const gboolean on_another = g_str_has_prefix(name, "dm-") || g_str_has_prefix(name, "loop")
                              || g_str_has_prefix(name, "md");
  if(!g_strcmp0(removable, "1"))
    media = DT_APP_MEDIA_REMOVABLE;
  else if(!g_strcmp0(removable, "0") && !on_another)
  {
    // for the kernel the card of a built-in reader comes and goes with its disk
    char *type = _word(disk, "device/type");
    media = !g_strcmp0(type, "SD") ? DT_APP_MEDIA_REMOVABLE : DT_APP_MEDIA_FIXED;
    g_free(type);
  }
  g_free(name);
  g_free(removable);
  free(disk);
  return media;
#endif
}

#ifdef __APPLE__
dt_app_media_t dt_app_disk_media(const char *path)
{
  CFURLRef url = CFURLCreateFromFileSystemRepresentation(kCFAllocatorDefault, (const UInt8 *)path,
                                                         strlen(path), true);
  if(!url) return DT_APP_MEDIA_UNKNOWN;
  // this one is about the media; kCFURLVolumeIsEjectableKey is true for an SSD
  CFBooleanRef removable = NULL;
  dt_app_media_t media = DT_APP_MEDIA_UNKNOWN;
  if(CFURLCopyResourcePropertyForKey(url, kCFURLVolumeIsRemovableKey, &removable, NULL) && removable)
  {
    media = CFBooleanGetValue(removable) ? DT_APP_MEDIA_REMOVABLE : DT_APP_MEDIA_FIXED;
    CFRelease(removable);
  }
  CFRelease(url);
  return media;
}
#elif defined(__linux__)
dt_app_media_t dt_app_disk_media(const char *path)
{
  GStatBuf st;
  if(g_stat(path, &st)) return DT_APP_MEDIA_UNKNOWN;
  char *block = g_strdup_printf("/sys/dev/block/%u:%u", major(st.st_dev), minor(st.st_dev));
  const dt_app_media_t media = dt_app_disk_media_of_block(block);
  g_free(block);
  return media;
}
#else
dt_app_media_t dt_app_disk_media(const char *path)
{
  return DT_APP_MEDIA_UNKNOWN;
}
#endif

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
