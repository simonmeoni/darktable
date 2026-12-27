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

#include "gui/app/masques/masques_file.h"

#include "common/darktable.h"
#include "common/dtdata.h"

#include <archive.h>
#include <archive_entry.h>
#include <errno.h>
#include <glib/gstdio.h>
#include <string.h>

// what a damaged header may announce is not to be believed
#define MOST ((size_t)256 << 20)

typedef struct _entry_t
{
  gchar *name;
  GByteArray *data;
} _entry_t;

static void _free_entry(void *data)
{
  _entry_t *e = data;
  g_free(e->name);
  g_byte_array_unref(e->data);
  g_free(e);
}

// "mask-<sha1>.png": the name tells whether the pixels are the right ones
static gboolean _is_whole(const _entry_t *e)
{
  const char *dash = strrchr(e->name, '-');
  if(!dash) return TRUE;
  gchar *sum = g_compute_checksum_for_data(G_CHECKSUM_SHA1, e->data->data, e->data->len);
  const gboolean same = g_str_has_prefix(dash + 1, sum);
  g_free(sum);
  return same;
}

// what can still be read of it; whole: nothing is wrong. NULL: it cannot even
// be opened, which says nothing about what is in it
static GPtrArray *_read(const char *path,
                        gboolean *whole)
{
  FILE *f = g_fopen(path, "rb");
  if(!f) return NULL;
  GPtrArray *entries = g_ptr_array_new_with_free_func(_free_entry);
  struct archive *r = archive_read_new();
  struct archive_entry *header = NULL;
  archive_read_support_format_zip(r);
  *whole = archive_read_open_FILE(r, f) == ARCHIVE_OK;
  int end = *whole ? ARCHIVE_OK : ARCHIVE_FATAL;
  while(end != ARCHIVE_FATAL
        && ((end = archive_read_next_header(r, &header)) == ARCHIVE_OK || end == ARCHIVE_WARN))
  {
    const char *name = archive_entry_pathname(header);
    if(!name) continue;
    _entry_t *e = g_new(_entry_t, 1);
    e->name = g_strdup(name);
    e->data = g_byte_array_new();
    const void *part = NULL;
    size_t size = 0;
    int64_t offset = 0;
    int more;
    while(((more = archive_read_data_block(r, &part, &size, &offset)) == ARCHIVE_OK
           || more == ARCHIVE_WARN)
          && e->data->len + size <= MOST)
      g_byte_array_append(e->data, part, size);
    if(more == ARCHIVE_EOF && _is_whole(e))
      g_ptr_array_add(entries, e);
    else
    {
      *whole = FALSE;
      _free_entry(e);
      if(more == ARCHIVE_FATAL) break;
    }
  }
  if(end != ARCHIVE_EOF) *whole = FALSE;
  archive_read_free(r);
  fclose(f);
  return entries;
}

static gboolean _write(const char *path,
                       const GPtrArray *entries)
{
  FILE *f = g_fopen(path, "wb");
  if(!f) return FALSE;
  struct archive *w = archive_write_new();
  archive_write_set_format_zip(w);
  // as dtdata.c
  archive_write_set_format_option(w, "zip", "compression", "store");
  archive_write_set_bytes_in_last_block(w, 1);
  gboolean ok = archive_write_open_FILE(w, f) == ARCHIVE_OK;
  for(guint i = 0; i < entries->len && ok; i++)
  {
    const _entry_t *e = g_ptr_array_index(entries, i);
    struct archive_entry *header = archive_entry_new();
    archive_entry_set_pathname(header, e->name);
    archive_entry_set_size(header, e->data->len);
    archive_entry_set_filetype(header, AE_IFREG);
    archive_entry_set_perm(header, 0644);
    ok = archive_write_header(w, header) == ARCHIVE_OK
         && (!e->data->len
             || archive_write_data(w, e->data->data, e->data->len) == (ssize_t)e->data->len);
    archive_entry_free(header);
  }
  if(archive_write_close(w) != ARCHIVE_OK) ok = FALSE;
  archive_write_free(w);
  return fclose(f) == 0 && ok;
}

gchar *dt_app_zone_file_mend(const char *path)
{
  gboolean whole = TRUE;
  GPtrArray *entries = g_file_test(path, G_FILE_TEST_IS_REGULAR) ? _read(path, &whole) : NULL;
  if(!entries) return NULL;
  gchar *aside = NULL, *mended = g_strdup_printf("%s.neuf", path);
  gboolean ok = !whole;
  // its version is written with the next zone
  guint zones = 0;
  for(guint i = 0; i < entries->len; i++)
    zones += dt_dtdata_entry_kind(((_entry_t *)g_ptr_array_index(entries, i))->name) >= 0;
  if(ok && zones) ok = _write(mended, entries);
  if(ok)
  {
    aside = g_strdup_printf("%s.abime", path);
    for(int i = 2; g_file_test(aside, G_FILE_TEST_EXISTS); i++)
    {
      g_free(aside);
      aside = g_strdup_printf("%s.abime%d", path, i);
    }
    ok = !g_rename(path, aside);
    if(ok && zones && g_rename(mended, path))
    {
      dt_print(DT_DEBUG_ALWAYS, "[app] cannot replace '%s': %s", path, g_strerror(errno));
      ok = g_rename(aside, path) != 0;
    }
  }
  if(!ok)
  {
    if(!whole) g_unlink(mended);
    g_free(aside);
    aside = NULL;
  }
  g_free(mended);
  g_ptr_array_free(entries, TRUE);
  return aside;
}


// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
