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

#include "gui/app/prereglages/prereglages_store.h"

#include <errno.h>
#include <fcntl.h>
#include <glib/gstdio.h>
#include <string.h>
#include <sys/stat.h>

#define NAME_MAX_LETTERS 60
#define ASIDE "corbeille"

// of a pack: beyond, the folder is that of something else
#define FILES_MAX 5000
#define FOLDERS_DEEP 12

static struct
{
  GMutex mutex;
  char *folder;
  GPtrArray *provided, *imported; // dt_app_preset_t
} _s;

/* ---- a preset ---- */

static dt_app_preset_t *_preset_new(const char *name,
                                    char *path,
                                    dt_app_translation_t *t)
{
  dt_app_preset_t *preset = g_new0(dt_app_preset_t, 1);
  preset->name = g_strdup(name);
  preset->path = path;
  preset->t = t;
  preset->holders = 1;
  return preset;
}

dt_app_preset_t *dt_app_preset_ref(dt_app_preset_t *preset)
{
  if(preset) g_atomic_int_inc(&preset->holders);
  return preset;
}

void dt_app_preset_unref(dt_app_preset_t *preset)
{
  if(!preset || !g_atomic_int_dec_and_test(&preset->holders)) return;
  g_free(preset->name);
  g_free(preset->path);
  dt_app_translation_free(preset->t);
  g_free(preset);
}

static void _unref(gpointer data)
{
  dt_app_preset_unref(data);
}

/* ---- ours ---- */

// those of the mock-up
static const struct
{
  const char *name;
  struct
  {
    dt_app_setting_t setting;
    double value;
  } set[6];
} _provided[] =
{
  { "Neutre doux", { { DT_APP_SET_CONTRAST, -12 }, { DT_APP_SET_SHADOWS, 18 },
                     { DT_APP_SET_HIGHLIGHTS, -15 } } },
  { "Contraste franc", { { DT_APP_SET_CONTRAST, 32 }, { DT_APP_SET_CLARITY, 18 },
                         { DT_APP_SET_BLACKS, -10 } } },
  { "Noir et blanc argentique", { { DT_APP_SET_BW, 1 }, { DT_APP_SET_CONTRAST, 22 },
                                  { DT_APP_SET_GRAIN, 28 } } },
  { "Film chaud", { { DT_APP_SET_TEMPERATURE, 6300 }, { DT_APP_SET_VIGNETTE, -22 },
                    { DT_APP_SET_GRAIN, 18 }, { DT_APP_SET_GRADE_HUE + 2, 45 },
                    { DT_APP_SET_GRADE_STRENGTH + 2, 22 } } },
  { "Bleu du soir", { { DT_APP_SET_TEMPERATURE, 4500 }, { DT_APP_SET_EXPOSURE, -0.2 },
                      { DT_APP_SET_GRADE_HUE, 225 }, { DT_APP_SET_GRADE_STRENGTH, 30 },
                      { DT_APP_SET_VIBRANCE, 10 } } },
};

static void _provide(void)
{
  for(int i = 0; i < G_N_ELEMENTS(_provided); i++)
  {
    dt_app_translation_t *t = dt_app_translation_new();
    for(int k = 0; k < G_N_ELEMENTS(_provided[i].set); k++)
    {
      const dt_app_setting_t setting = _provided[i].set[k].setting;
      if(_provided[i].set[k].value == 0.0) continue;
      t->has[setting] = TRUE;
      t->s.v[setting] = _provided[i].set[k].value;
    }
    g_ptr_array_add(_s.provided, _preset_new(_provided[i].name, NULL, t));
  }
}

/* ---- names ---- */

// what a disk that ignores the case, and writes accents its own way, takes for
// the same name
static gboolean _same(const char *a,
                      const char *b)
{
  char *na = g_utf8_normalize(a, -1, G_NORMALIZE_ALL), *nb = g_utf8_normalize(b, -1, G_NORMALIZE_ALL);
  char *fa = g_utf8_casefold(na ? na : a, -1), *fb = g_utf8_casefold(nb ? nb : b, -1);
  const gboolean same = !strcmp(fa, fb);
  g_free(fa);
  g_free(fb);
  g_free(na);
  g_free(nb);
  return same;
}

static gint _by_name(gconstpointer a,
                     gconstpointer b)
{
  const dt_app_preset_t *pa = *(dt_app_preset_t *const *)a, *pb = *(dt_app_preset_t *const *)b;
  char *ka = g_utf8_collate_key_for_filename(pa->name, -1);
  char *kb = g_utf8_collate_key_for_filename(pb->name, -1);
  const int order = strcmp(ka, kb);
  g_free(ka);
  g_free(kb);
  return order ? order : strcmp(pa->name, pb->name);
}

static gboolean _is_taken(const char *name)
{
  for(int k = 0; k < 2; k++)
  {
    const GPtrArray *list = k ? _s.imported : _s.provided;
    for(guint i = 0; i < list->len; i++)
      if(_same(((const dt_app_preset_t *)g_ptr_array_index(list, i))->name, name)) return TRUE;
  }
  return FALSE;
}

// one line, without what cannot be seen, of 60 letters at most
static char *_clean_name(const char *title,
                         const char *file_name)
{
  for(int k = 0; k < 2; k++)
  {
    char *text = k ? g_path_get_basename(file_name) : g_strdup(title ? title : "");
    if(k)
    {
      char *dot = strrchr(text, '.');
      if(dot && dot > text) *dot = 0;
    }
    char *valid = g_utf8_make_valid(text, -1);
    g_free(text);
    GString *name = g_string_new(NULL);
    int letters = 0;
    for(const char *c = valid; *c && letters < NAME_MAX_LETTERS; c = g_utf8_next_char(c))
    {
      const gunichar letter = g_utf8_get_char(c);
      const gboolean space = g_unichar_isspace(letter);
      if(!space && !g_unichar_isprint(letter)) continue;
      if(space && (!name->len || name->str[name->len - 1] == ' ')) continue;
      if(space) g_string_append_c(name, ' ');
      else g_string_append_unichar(name, letter);
      letters++;
    }
    g_free(valid);
    g_strchomp(name->str);
    if(name->str[0]) return g_string_free(name, FALSE);
    g_string_free(name, TRUE);
  }
  return g_strdup("Preset");
}

static char *_free_name(const char *name)
{
  char *other = g_strdup(name);
  for(int i = 2; _is_taken(other); i++)
  {
    g_free(other);
    other = g_strdup_printf("%s %d", name, i);
  }
  return other;
}

// a name may hold a "/": the file has it as "%2F"
static char *_file_of(const char *name,
                      const char *extension)
{
  char *text = g_uri_escape_string(name, " !$&'()+,;=@", TRUE);
  char *file = g_strconcat(text[0] == '.' ? "%2E" : "", text[0] == '.' ? text + 1 : text,
                           extension, NULL);
  g_free(text);
  char *path = g_build_filename(_s.folder, file, NULL);
  g_free(file);
  return path;
}

static char *_name_of(const char *file)
{
  char *text = g_strdup(file);
  *strrchr(text, '.') = 0;
  char *name = g_uri_unescape_string(text, NULL);
  if(name && g_utf8_validate(name, -1, NULL) && name[0])
  {
    g_free(text);
    return name;
  }
  g_free(name);
  return text;
}

static const char *_extension(const char *path)
{
  const char *dot = strrchr(path, '.');
  if(dot && !g_ascii_strcasecmp(dot, ".xmp")) return ".xmp";
  if(dot && !g_ascii_strcasecmp(dot, ".lrtemplate")) return ".lrtemplate";
  return NULL;
}

gboolean dt_app_presets_is_file(const char *path)
{
  return _extension(path) != NULL;
}

/* ---- the folder ---- */

static void _empty_aside(void)
{
  char *aside = g_build_filename(_s.folder, ASIDE, NULL);
  GDir *dir = g_dir_open(aside, 0, NULL);
  const char *file;
  while(dir && (file = g_dir_read_name(dir)))
  {
    // only what was put there
    if(!_extension(file)) continue;
    char *path = g_build_filename(aside, file, NULL);
    g_unlink(path);
    g_free(path);
  }
  if(dir) g_dir_close(dir);
  g_free(aside);
}

void dt_app_presets_open(const char *folder)
{
  g_mutex_lock(&_s.mutex);
  if(!_s.folder)
  {
    _s.folder = g_strdup(folder);
    _s.provided = g_ptr_array_new_with_free_func(_unref);
    _s.imported = g_ptr_array_new_with_free_func(_unref);
    _provide();
    _empty_aside();
    GDir *dir = g_dir_open(folder, 0, NULL);
    const char *file;
    while(dir && (file = g_dir_read_name(dir)))
    {
      if(file[0] == '.' || !_extension(file)) continue;
      char *path = g_build_filename(folder, file, NULL);
      dt_app_lr_error_t error;
      dt_app_lr_file_t *read = dt_app_lr_read(path, DT_APP_LR_PRESET_MAX, &error);
      if(read)
      {
        char *name = _name_of(file);
        g_ptr_array_add(_s.imported, _preset_new(name, path, dt_app_lr_translate(read, FALSE)));
        g_free(name);
      }
      else g_free(path);
      dt_app_lr_file_free(read);
    }
    if(dir) g_dir_close(dir);
    g_ptr_array_sort(_s.imported, _by_name);
  }
  g_mutex_unlock(&_s.mutex);
}

void dt_app_presets_close(void)
{
  g_mutex_lock(&_s.mutex);
  if(_s.folder)
  {
    g_ptr_array_unref(_s.provided);
    g_ptr_array_unref(_s.imported);
    g_free(_s.folder);
    _s.provided = _s.imported = NULL;
    _s.folder = NULL;
  }
  g_mutex_unlock(&_s.mutex);
}

GPtrArray *dt_app_presets_list(void)
{
  GPtrArray *all = g_ptr_array_new_with_free_func(_unref);
  g_mutex_lock(&_s.mutex);
  for(int k = 0; k < 2 && _s.folder; k++)
  {
    const GPtrArray *list = k ? _s.imported : _s.provided;
    for(guint i = 0; i < list->len; i++)
      g_ptr_array_add(all, dt_app_preset_ref(g_ptr_array_index(list, i)));
  }
  g_mutex_unlock(&_s.mutex);
  return all;
}

dt_app_preset_t *dt_app_presets_find(const char *name)
{
  GPtrArray *all = dt_app_presets_list();
  dt_app_preset_t *found = NULL;
  for(guint i = 0; i < all->len && !found; i++)
  {
    dt_app_preset_t *preset = g_ptr_array_index(all, i);
    if(!g_strcmp0(preset->name, name)) found = dt_app_preset_ref(preset);
  }
  g_ptr_array_unref(all);
  return found;
}

// never over a file that is there
static gboolean _write_new(const char *path,
                           const char *data,
                           const gsize size,
                           gboolean *there)
{
  int flags = O_CREAT | O_EXCL | O_WRONLY;
#ifdef O_BINARY
  flags |= O_BINARY;
#endif
  const int fd = g_open(path, flags, 0644);
  *there = fd < 0 && errno == EEXIST;
  if(fd < 0) return FALSE;
  FILE *f = fdopen(fd, "wb");
  if(!f)
  {
    g_close(fd, NULL);
    g_unlink(path);
    return FALSE;
  }
  const gboolean written = fwrite(data, 1, size, f) == size;
  if(fclose(f) == 0 && written) return TRUE;
  g_unlink(path);
  return FALSE;
}

dt_app_preset_t *dt_app_presets_add(const char *data,
                                    const gsize size,
                                    const char *file_name,
                                    dt_app_lr_error_t *error)
{
  const char *extension = _extension(file_name);
  if(!extension)
  {
    *error = DT_APP_LR_DAMAGED;
    return NULL;
  }
  dt_app_lr_file_t *read = dt_app_lr_parse(data, size, file_name, error);
  if(!read) return NULL;
  char *wanted = _clean_name(read->title, file_name);
  dt_app_preset_t *preset = NULL;

  g_mutex_lock(&_s.mutex);
  gboolean there = _s.folder && !g_mkdir_with_parents(_s.folder, 0755);
  // a file with that name that is not in the list could not be read before
  for(int i = 0; there && !preset && i < 1000; i++)
  {
    char *numbered = i ? g_strdup_printf("%s %d", wanted, i + 1) : g_strdup(wanted);
    if(_is_taken(numbered))
    {
      g_free(numbered);
      continue;
    }
    char *path = _file_of(numbered, extension);
    if(_write_new(path, data, size, &there))
    {
      preset = _preset_new(numbered, path, dt_app_lr_translate(read, FALSE));
      g_ptr_array_add(_s.imported, dt_app_preset_ref(preset));
      g_ptr_array_sort(_s.imported, _by_name);
    }
    else g_free(path);
    g_free(numbered);
  }
  g_mutex_unlock(&_s.mutex);
  if(!preset) *error = DT_APP_LR_NOT_WRITTEN;
  g_free(wanted);
  dt_app_lr_file_free(read);
  return preset;
}

dt_app_preset_t *dt_app_presets_import(const char *path,
                                       dt_app_lr_error_t *error)
{
  gsize size = 0;
  char *data = dt_app_lr_load(path, DT_APP_LR_PRESET_MAX, &size, error);
  if(!data) return NULL;
  dt_app_preset_t *preset = dt_app_presets_add(data, size, path, error);
  g_free(data);
  return preset;
}

static char *_aside_path(const dt_app_preset_t *preset)
{
  char *file = g_path_get_basename(preset->path);
  char *path = g_build_filename(_s.folder, ASIDE, file, NULL);
  g_free(file);
  return path;
}

gboolean dt_app_presets_remove(dt_app_preset_t *preset)
{
  gboolean done = FALSE;
  g_mutex_lock(&_s.mutex);
  guint place = 0;
  if(preset->path && _s.folder && g_ptr_array_find(_s.imported, preset, &place))
  {
    char *aside = _aside_path(preset);
    char *folder = g_path_get_dirname(aside);
    g_mkdir_with_parents(folder, 0755);
    done = !g_rename(preset->path, aside);
    if(done) g_ptr_array_remove_index(_s.imported, place);
    g_free(folder);
    g_free(aside);
  }
  g_mutex_unlock(&_s.mutex);
  return done;
}

gboolean dt_app_presets_bring_back(dt_app_preset_t *preset)
{
  gboolean done = FALSE;
  g_mutex_lock(&_s.mutex);
  if(preset->path && _s.folder && !g_ptr_array_find(_s.imported, preset, NULL))
  {
    char *aside = _aside_path(preset);
    char *name = _free_name(preset->name);
    char *path = _file_of(name, _extension(preset->path));
    done = !g_file_test(path, G_FILE_TEST_EXISTS) && !g_rename(aside, path);
    if(done)
    {
      dt_app_lr_error_t error;
      dt_app_lr_file_t *read = dt_app_lr_read(path, DT_APP_LR_PRESET_MAX, &error);
      done = read != NULL;
      if(read)
      {
        g_ptr_array_add(_s.imported, _preset_new(name, g_strdup(path),
                                                 dt_app_lr_translate(read, FALSE)));
        g_ptr_array_sort(_s.imported, _by_name);
      }
      dt_app_lr_file_free(read);
    }
    g_free(path);
    g_free(name);
    g_free(aside);
  }
  g_mutex_unlock(&_s.mutex);
  return done;
}

/* ---- the files of a pack ---- */

typedef struct _pack_t
{
  GPtrArray *files;
  gboolean full, deep; // something was left out: files, folders
} _pack_t;

static void _gather(const char *folder,
                    _pack_t *pack,
                    const int deep)
{
  if(deep > FOLDERS_DEEP)
  {
    pack->deep = TRUE;
    return;
  }
  GDir *dir = g_dir_open(folder, 0, NULL);
  const char *name;
  while(dir && !pack->full && (name = g_dir_read_name(dir)))
  {
    // "._x.xmp" is what a Mac leaves on other disks
    if(name[0] == '.' || !strcmp(name, "__MACOSX")) continue;
    char *path = g_build_filename(folder, name, NULL);
    // a link may lead back here
    if(g_file_test(path, G_FILE_TEST_IS_DIR))
    {
      if(!g_file_test(path, G_FILE_TEST_IS_SYMLINK)) _gather(path, pack, deep + 1);
    }
    else if(_extension(name))
    {
      if(pack->files->len >= FILES_MAX) pack->full = TRUE;
      else
      {
        g_ptr_array_add(pack->files, path);
        path = NULL;
      }
    }
    g_free(path);
  }
  if(dir) g_dir_close(dir);
}

static gint _by_path(gconstpointer a,
                     gconstpointer b)
{
  return strcmp(*(const char *const *)a, *(const char *const *)b);
}

GPtrArray *dt_app_presets_in_folder(const char *folder,
                                    gboolean *whole)
{
  _pack_t pack = { .files = g_ptr_array_new_with_free_func(g_free) };
  _gather(folder, &pack, 0);
  g_ptr_array_sort(pack.files, _by_path);
  *whole = !pack.full && !pack.deep;
  return pack.files;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
