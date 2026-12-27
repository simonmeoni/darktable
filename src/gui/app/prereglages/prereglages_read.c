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

#include "gui/app/prereglages/prereglages_read.h"

#include <glib/gstdio.h>
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <math.h>
#include <string.h>
#include <sys/stat.h>

#define CRS "http://ns.adobe.com/camera-raw-settings/1.0/"
#define RDF "http://www.w3.org/1999/02/22-rdf-syntax-ns#"
#define PHOTOSHOP "http://ns.adobe.com/photoshop/1.0/"
#define DARKTABLE "http://darktable.sf.net/"

static const char *const _curve_names[2][DT_APP_LR_CURVES] =
{
  { "ToneCurvePV2012", "ToneCurvePV2012Red", "ToneCurvePV2012Green", "ToneCurvePV2012Blue" },
  { "ToneCurve", "ToneCurveRed", "ToneCurveGreen", "ToneCurveBlue" },
};

/* ---- the file read ---- */

static void _entry_free(gpointer data)
{
  dt_app_lr_entry_t *entry = data;
  g_free(entry->name);
  g_free(entry->value);
  g_free(entry);
}

static dt_app_lr_file_t *_file_new(void)
{
  dt_app_lr_file_t *file = g_new0(dt_app_lr_file_t, 1);
  file->entries = g_ptr_array_new_with_free_func(_entry_free);
  return file;
}

void dt_app_lr_file_free(dt_app_lr_file_t *file)
{
  if(!file) return;
  g_free(file->title);
  g_free(file->extension);
  g_ptr_array_free(file->entries, TRUE);
  for(int i = 0; i < DT_APP_LR_CURVES; i++)
    if(file->curve[i]) g_array_free(file->curve[i], TRUE);
  g_free(file);
}

const dt_app_lr_entry_t *dt_app_lr_entry(const dt_app_lr_file_t *file,
                                         const char *name)
{
  for(guint i = 0; i < file->entries->len; i++)
  {
    const dt_app_lr_entry_t *entry = g_ptr_array_index(file->entries, i);
    if(!strcmp(entry->name, name)) return entry;
  }
  return NULL;
}

// takes value
static void _add(dt_app_lr_file_t *file,
                 GHashTable *seen,
                 const char *name,
                 char *value,
                 const gboolean structure)
{
  if(g_hash_table_contains(seen, name))
  {
    g_free(value);
    return;
  }
  dt_app_lr_entry_t *entry = g_new0(dt_app_lr_entry_t, 1);
  entry->name = g_strdup(name);
  entry->value = g_strstrip(value);
  entry->structure = structure;
  g_ptr_array_add(file->entries, entry);
  g_hash_table_add(seen, entry->name);
}

// the curves of the process of 2012 count, the older ones only without them
static GArray **_curve_place(dt_app_lr_file_t *file,
                             const char *name,
                             int old[DT_APP_LR_CURVES])
{
  for(int k = 0; k < 2; k++)
    for(int i = 0; i < DT_APP_LR_CURVES; i++)
    {
      if(strcmp(name, _curve_names[k][i])) continue;
      if(!file->curve[i]) old[i] = k;
      else if(old[i] <= k) return NULL;
      else
      {
        g_array_free(file->curve[i], TRUE);
        file->curve[i] = NULL;
        old[i] = k;
      }
      return &file->curve[i];
    }
  return NULL;
}

static gboolean _is_curve(const char *name)
{
  for(int k = 0; k < 2; k++)
    for(int i = 0; i < DT_APP_LR_CURVES; i++)
      if(!strcmp(name, _curve_names[k][i])) return TRUE;
  return FALSE;
}

static gboolean _number(const char *text,
                        float *value)
{
  char *end = NULL;
  const double v = g_ascii_strtod(text, &end);
  if(end == text) return FALSE;
  while(g_ascii_isspace(*end)) end++;
  if(*end || !isfinite(v)) return FALSE;
  *value = v;
  return TRUE;
}

static char *_how_many(const int count)
{
  return count ? g_strdup_printf("%d élément%s", count, count > 1 ? "s" : "") : g_strdup("");
}

/* ---- text ---- */

// UTF-8 without its mark, from what Windows and Mac write; NULL if it is neither
static char *_to_utf8(const char *data,
                      const gsize size,
                      gsize *length)
{
  const guchar *d = (const guchar *)data;
  char *text = NULL;
  if(size >= 2 && ((d[0] == 0xff && d[1] == 0xfe) || (d[0] == 0xfe && d[1] == 0xff)))
    text = g_convert(data + 2, size - 2, "UTF-8", d[0] == 0xff ? "UTF-16LE" : "UTF-16BE",
                     NULL, length, NULL);
  else
  {
    const gsize mark = size >= 3 && !memcmp(d, "\xef\xbb\xbf", 3) ? 3 : 0;
    text = g_strndup(data + mark, size - mark);
    *length = size - mark;
  }
  // it refuses a zero in the middle too
  if(text && g_utf8_validate(text, *length, NULL)) return text;
  g_free(text);
  return NULL;
}

/* ---- .xmp ---- */

static gboolean _is(const xmlNode *node,
                    const char *space,
                    const char *name)
{
  return node->type == XML_ELEMENT_NODE && node->ns && node->ns->href
         && !strcmp((const char *)node->ns->href, space)
         && (!name || !strcmp((const char *)node->name, name));
}

static const xmlNode *_child(const xmlNode *node,
                             const char *name)
{
  for(const xmlNode *n = node->children; n; n = n->next)
    if(_is(n, RDF, name)) return n;
  return NULL;
}

static char *_content(const xmlNode *node)
{
  xmlChar *text = xmlNodeGetContent(node);
  char *copy = g_strdup(text ? (const char *)text : "");
  xmlFree(text);
  return copy;
}

static gboolean _has_elements(const xmlNode *node)
{
  for(const xmlNode *n = node->children; n; n = n->next)
    if(n->type == XML_ELEMENT_NODE) return TRUE;
  for(const xmlAttr *a = node->properties; a; a = a->next)
    if(a->ns && !strcmp((const char *)a->ns->href, CRS)) return TRUE;
  return FALSE;
}

// the text for everybody of an rdf:Alt
static char *_alternative(const xmlNode *alt)
{
  const xmlNode *best = NULL;
  for(const xmlNode *li = alt->children; li; li = li->next)
  {
    if(!_is(li, RDF, "li")) continue;
    xmlChar *lang = xmlNodeGetLang(li);
    const gboolean usual = lang && !strcmp((const char *)lang, "x-default");
    xmlFree(lang);
    if(!best || usual) best = li;
    if(usual) break;
  }
  return best ? _content(best) : g_strdup("");
}

// the name a structure gives itself, or ""
static char *_structure_name(const xmlNode *node)
{
  const xmlNode *inside = _child(node, "Description");
  for(const xmlNode *at = node; at; at = at == node ? inside : NULL)
  {
    for(const xmlAttr *a = at->properties; a; a = a->next)
      if(a->ns && !strcmp((const char *)a->ns->href, CRS) && !strcmp((const char *)a->name, "Name"))
        return _content((const xmlNode *)a);
    for(const xmlNode *n = at->children; n; n = n->next)
      if(_is(n, CRS, "Name"))
      {
        const xmlNode *alt = _child(n, "Alt");
        return alt ? _alternative(alt) : _content(n);
      }
  }
  return g_strdup("");
}

static gboolean _read_points(const xmlNode *seq,
                             GArray **curve)
{
  GArray *points = g_array_new(FALSE, FALSE, sizeof(float));
  gboolean good = TRUE;
  for(const xmlNode *li = seq->children; li && good; li = li->next)
  {
    if(!_is(li, RDF, "li")) continue;
    char *text = _content(li);
    char **pair = g_strsplit(text, ",", 3);
    float xy[2];
    good = g_strv_length(pair) == 2 && _number(pair[0], &xy[0]) && _number(pair[1], &xy[1]);
    if(good) g_array_append_vals(points, xy, 2);
    g_strfreev(pair);
    g_free(text);
  }
  if(good) *curve = points;
  else g_array_free(points, TRUE);
  return good;
}

static gboolean _read_element(dt_app_lr_file_t *file,
                              GHashTable *seen,
                              const xmlNode *node,
                              int old[DT_APP_LR_CURVES])
{
  const char *name = (const char *)node->name;
  const xmlNode *alt = _child(node, "Alt");
  const xmlNode *list = _child(node, "Seq");
  if(!list) list = _child(node, "Bag");
  if(alt)
  {
    char *text = _alternative(alt);
    if(!strcmp(name, "Name") && !file->title) file->title = g_strdup(text);
    _add(file, seen, name, text, FALSE);
  }
  else if(list && _is_curve(name))
  {
    GArray **place = _curve_place(file, name, old);
    return !place || _read_points(list, place);
  }
  else if(list)
  {
    int count = 0;
    for(const xmlNode *li = list->children; li; li = li->next) count += _is(li, RDF, "li");
    _add(file, seen, name, _how_many(count), TRUE);
  }
  else if(_has_elements(node))
  {
    char *inside = _structure_name(node);
    if(!inside[0])
    {
      g_free(inside);
      inside = g_strdup("présent");
    }
    _add(file, seen, name, inside, TRUE);
  }
  else
  {
    char *text = _content(node);
    if(!strcmp(name, "Name") && !file->title && *text) file->title = g_strdup(text);
    _add(file, seen, name, text, FALSE);
  }
  return TRUE;
}

static void _quiet(void *data,
                   const char *message,
                   ...)
{
}

static dt_app_lr_file_t *_parse_xmp(const char *text,
                                    const gsize size,
                                    dt_app_lr_error_t *error)
{
  // an .xmp has no use for these, and they are the way to a file that grows
  // without end or that opens another one
  if(g_strstr_len(text, size, "<!DOCTYPE") || g_strstr_len(text, size, "<!ENTITY"))
  {
    *error = DT_APP_LR_FORBIDDEN;
    return NULL;
  }
  *error = DT_APP_LR_DAMAGED;
  xmlParserCtxtPtr parser = xmlNewParserCtxt();
  if(!parser) return NULL;
  if(parser->sax)
  {
    parser->sax->error = _quiet;
    parser->sax->warning = _quiet;
    parser->sax->serror = NULL;
  }
  xmlDocPtr doc = xmlCtxtReadMemory(parser, text, size, NULL, "UTF-8",
                                    XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
  xmlFreeParserCtxt(parser);
  const xmlNode *top = doc ? xmlDocGetRootElement(doc) : NULL;
  const xmlNode *rdf = top && !_is(top, RDF, "RDF") ? _child(top, "RDF") : top;

  dt_app_lr_file_t *file = _file_new();
  GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
  int old[DT_APP_LR_CURVES] = { 0 };
  gboolean good = rdf != NULL;
  file->by_darktable = g_strstr_len(text, size, DARKTABLE) != NULL;
  // only the first level: a profile or a mask has settings of its own inside,
  // with the same names
  for(const xmlNode *d = rdf ? rdf->children : NULL; d && good; d = d->next)
  {
    if(!_is(d, RDF, "Description")) continue;
    for(const xmlAttr *a = d->properties; a; a = a->next)
    {
      if(!a->ns || !a->ns->href) continue;
      const char *space = (const char *)a->ns->href;
      if(!strcmp(space, CRS))
      {
        char *value = _content((const xmlNode *)a);
        if(!strcmp((const char *)a->name, "Name") && !file->title && *value)
          file->title = g_strdup(value);
        _add(file, seen, (const char *)a->name, value, FALSE);
      }
      else if(!strcmp(space, PHOTOSHOP) && !strcmp((const char *)a->name, "SidecarForExtension")
              && !file->extension)
        file->extension = _content((const xmlNode *)a);
    }
    for(const xmlNode *n = d->children; n && good; n = n->next)
    {
      if(_is(n, CRS, NULL)) good = _read_element(file, seen, n, old);
      else if(_is(n, PHOTOSHOP, "SidecarForExtension") && !file->extension)
        file->extension = _content(n);
    }
  }
  g_hash_table_destroy(seen);
  if(doc) xmlFreeDoc(doc);
  if(good) *error = DT_APP_LR_OK;
  else
  {
    dt_app_lr_file_free(file);
    file = NULL;
  }
  return file;
}

/* ---- .lrtemplate ----

   "s = { ... }", a table of the Lua language. Only what Lightroom writes is
   known here: tables, strings, numbers, true, false. A call, a function, an
   operation is refused with the whole file. */

#define DEPTH_MAX 32

typedef enum _lua_kind_t
{
  _LUA_TEXT,
  _LUA_NUMBER,
  _LUA_BOOLEAN,
  _LUA_NIL,
  _LUA_TABLE
} _lua_kind_t;

typedef struct _lua_t
{
  char *key;        // NULL: by its place
  _lua_kind_t kind;
  char *text;       // of all but a table
  GPtrArray *items; // of a table
} _lua_t;

typedef struct _scanner_t
{
  const char *at, *end;
} _scanner_t;

static void _lua_free(gpointer data)
{
  _lua_t *value = data;
  if(!value) return;
  g_free(value->key);
  g_free(value->text);
  if(value->items) g_ptr_array_free(value->items, TRUE);
  g_free(value);
}

static void _skip_space(_scanner_t *s)
{
  while(s->at < s->end && g_ascii_isspace(*s->at)) s->at++;
}

static gboolean _take(_scanner_t *s,
                      const char c)
{
  _skip_space(s);
  if(s->at >= s->end || *s->at != c) return FALSE;
  s->at++;
  return TRUE;
}

static char *_word(_scanner_t *s)
{
  _skip_space(s);
  const char *from = s->at;
  if(s->at < s->end && (g_ascii_isalpha(*s->at) || *s->at == '_'))
    while(s->at < s->end && (g_ascii_isalnum(*s->at) || *s->at == '_')) s->at++;
  return s->at > from ? g_strndup(from, s->at - from) : NULL;
}

static char *_quoted(_scanner_t *s)
{
  _skip_space(s);
  if(s->at >= s->end || (*s->at != '"' && *s->at != '\'')) return NULL;
  const char quote = *s->at++;
  GString *text = g_string_new(NULL);
  gboolean good = TRUE;
  while(good && s->at < s->end && *s->at != quote)
  {
    char c = *s->at++;
    if(c == '\n') good = FALSE;
    if(c == '\\')
    {
      c = s->at < s->end ? *s->at++ : 0;
      if(g_ascii_isdigit(c))
      {
        int code = c - '0';
        for(int i = 0; i < 2 && s->at < s->end && g_ascii_isdigit(*s->at); i++)
          code = 10 * code + *s->at++ - '0';
        good = code > 0 && code < 256;
        c = code;
      }
      else if(c == 'n') c = '\n';
      else if(c == 't') c = '\t';
      else if(c == 'r') c = '\r';
      else good = c && strchr("\"'\\\n", c);
    }
    g_string_append_c(text, c);
  }
  good = good && s->at < s->end && g_utf8_validate(text->str, text->len, NULL);
  if(good) s->at++;
  return g_string_free(text, !good);
}

static _lua_t *_lua_value(_scanner_t *s,
                          const int depth);

static _lua_t *_lua_table(_scanner_t *s,
                          const int depth)
{
  if(depth > DEPTH_MAX) return NULL;
  _lua_t *table = g_new0(_lua_t, 1);
  table->kind = _LUA_TABLE;
  table->items = g_ptr_array_new_with_free_func(_lua_free);
  while(!_take(s, '}'))
  {
    char *key = NULL;
    const char *back = s->at;
    gboolean good = TRUE;
    if(_take(s, '['))
    {
      key = _quoted(s);
      good = key && _take(s, ']') && _take(s, '=');
    }
    else if((key = _word(s)) && !_take(s, '='))
    {
      // true, false or nil by their place
      g_free(key);
      key = NULL;
      s->at = back;
    }
    _lua_t *value = good ? _lua_value(s, depth + 1) : NULL;
    if(!value)
    {
      g_free(key);
      _lua_free(table);
      return NULL;
    }
    value->key = key;
    g_ptr_array_add(table->items, value);
    if(_take(s, ',') || _take(s, ';')) continue;
    if(_take(s, '}')) break;
    _lua_free(table);
    return NULL;
  }
  return table;
}

static _lua_t *_lua_value(_scanner_t *s,
                          const int depth)
{
  _skip_space(s);
  if(s->at >= s->end) return NULL;
  if(_take(s, '{')) return _lua_table(s, depth);

  _lua_kind_t kind = _LUA_TEXT;
  char *text = NULL;
  if(*s->at == '"' || *s->at == '\'')
    text = _quoted(s);
  else if(g_ascii_isdigit(*s->at) || *s->at == '-' || *s->at == '.')
  {
    const char *from = s->at;
    if(*s->at == '-') s->at++;
    while(s->at < s->end && (g_ascii_isdigit(*s->at) || strchr(".eE", *s->at)
                             || (strchr("+-", *s->at) && strchr("eE", s->at[-1]))))
      s->at++;
    text = g_strndup(from, s->at - from);
    char *end = NULL;
    g_ascii_strtod(text, &end);
    kind = _LUA_NUMBER;
    if(end == text || *end)
    {
      g_free(text);
      text = NULL;
    }
  }
  else if((text = _word(s)))
  {
    kind = !strcmp(text, "nil") ? _LUA_NIL : _LUA_BOOLEAN;
    if(kind == _LUA_BOOLEAN && strcmp(text, "true") && strcmp(text, "false"))
    {
      g_free(text);
      text = NULL;
    }
  }
  if(!text) return NULL;
  _lua_t *value = g_new0(_lua_t, 1);
  value->kind = kind;
  value->text = text;
  return value;
}

static const _lua_t *_lua_get(const _lua_t *table,
                              const char *key)
{
  if(!table || table->kind != _LUA_TABLE) return NULL;
  for(guint i = 0; i < table->items->len; i++)
  {
    const _lua_t *item = g_ptr_array_index(table->items, i);
    if(!g_strcmp0(item->key, key)) return item;
  }
  return NULL;
}

static gboolean _lua_points(const _lua_t *table,
                            GArray **curve)
{
  if(table->items->len % 2) return FALSE;
  GArray *points = g_array_new(FALSE, FALSE, sizeof(float));
  for(guint i = 0; i < table->items->len; i++)
  {
    const _lua_t *item = g_ptr_array_index(table->items, i);
    float v;
    if(item->key || item->kind != _LUA_NUMBER || !_number(item->text, &v))
    {
      g_array_free(points, TRUE);
      return FALSE;
    }
    g_array_append_val(points, v);
  }
  *curve = points;
  return TRUE;
}

static gboolean _lua_settings(dt_app_lr_file_t *file,
                              const _lua_t *settings)
{
  GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
  int old[DT_APP_LR_CURVES] = { 0 };
  gboolean good = TRUE;
  for(guint i = 0; i < settings->items->len && good; i++)
  {
    const _lua_t *item = g_ptr_array_index(settings->items, i);
    if(!item->key || item->kind == _LUA_NIL) continue;
    if(item->kind == _LUA_TABLE && _is_curve(item->key))
    {
      GArray **place = _curve_place(file, item->key, old);
      good = !place || _lua_points(item, place);
    }
    else if(item->kind == _LUA_TABLE)
      _add(file, seen, item->key, _how_many(item->items->len), TRUE);
    else if(item->kind == _LUA_BOOLEAN)
      _add(file, seen, item->key, g_strdup(item->text[0] == 't' ? "True" : "False"), FALSE);
    else
      _add(file, seen, item->key, g_strdup(item->text), FALSE);
  }
  g_hash_table_destroy(seen);
  return good;
}

static dt_app_lr_file_t *_parse_lrtemplate(const char *text,
                                           const gsize size,
                                           dt_app_lr_error_t *error)
{
  _scanner_t s = { text, text + size };
  char *name = _word(&s);
  const gboolean begun = name && _take(&s, '=');
  g_free(name);
  // what comes before is not such a file at all, what comes after is refused
  if(!begun)
  {
    *error = DT_APP_LR_DAMAGED;
    return NULL;
  }
  _lua_t *top = _take(&s, '{') ? _lua_table(&s, 1) : NULL;
  _skip_space(&s);
  if(!top || s.at < s.end)
  {
    // cut in the middle, or something is there that is not a value
    *error = s.at >= s.end ? DT_APP_LR_DAMAGED : DT_APP_LR_FORBIDDEN;
    _lua_free(top);
    return NULL;
  }

  const _lua_t *type = _lua_get(top, "type");
  const _lua_t *settings = _lua_get(_lua_get(top, "value"), "settings");
  dt_app_lr_file_t *file = NULL;
  if((type && g_strcmp0(type->text, "Develop")) || !settings || settings->kind != _LUA_TABLE)
    *error = DT_APP_LR_NO_SETTINGS;
  else
  {
    file = _file_new();
    const _lua_t *title = _lua_get(top, "title");
    if(!title || title->kind != _LUA_TEXT) title = _lua_get(top, "internalName");
    if(title && title->kind == _LUA_TEXT)
    {
      // "$$$/AgDevelop/Presets/Name=Name": the key of a translation, and the text
      const char *equal = g_str_has_prefix(title->text, "$$$/") ? strchr(title->text, '=') : NULL;
      file->title = g_strdup(equal ? equal + 1 : title->text);
    }
    *error = DT_APP_LR_OK;
    if(!_lua_settings(file, settings))
    {
      dt_app_lr_file_free(file);
      file = NULL;
      *error = DT_APP_LR_DAMAGED;
    }
  }
  _lua_free(top);
  return file;
}

/* ---- files ---- */

static dt_app_lr_file_t *_not_empty(dt_app_lr_file_t *file,
                                    dt_app_lr_error_t *error)
{
  if(!file) return NULL;
  gboolean any = file->entries->len > 0;
  for(int i = 0; i < DT_APP_LR_CURVES; i++) any |= file->curve[i] != NULL;
  if(any) return file;
  dt_app_lr_file_free(file);
  *error = DT_APP_LR_NO_SETTINGS;
  return NULL;
}

dt_app_lr_file_t *dt_app_lr_parse(const char *data,
                                  const gsize size,
                                  const char *name,
                                  dt_app_lr_error_t *error)
{
  if(!size)
  {
    *error = DT_APP_LR_EMPTY;
    return NULL;
  }
  gsize length = 0;
  char *text = _to_utf8(data, size, &length);
  if(!text)
  {
    *error = DT_APP_LR_ENCODING;
    return NULL;
  }
  char *lower = g_ascii_strdown(name, -1);
  dt_app_lr_file_t *file = g_str_has_suffix(lower, ".lrtemplate")
    ? _parse_lrtemplate(text, length, error) : _parse_xmp(text, length, error);
  g_free(lower);
  g_free(text);
  return _not_empty(file, error);
}

char *dt_app_lr_load(const char *path,
                     const gsize max,
                     gsize *size,
                     dt_app_lr_error_t *error)
{
  *error = DT_APP_LR_UNREADABLE;
  // opening a pipe would wait for ever
  GStatBuf info;
  if(g_stat(path, &info) || !S_ISREG(info.st_mode)) return NULL;
  FILE *f = g_fopen(path, "rb");
  if(!f) return NULL;
  // it may have grown since
  GString *data = g_string_sized_new(MIN((gsize)info.st_size, max) + 1);
  char block[65536];
  size_t n;
  while(data->len <= max && (n = fread(block, 1, sizeof(block), f)) > 0)
    g_string_append_len(data, block, n);
  const gboolean failed = ferror(f);
  fclose(f);
  if(!failed) *error = data->len > max ? DT_APP_LR_TOO_BIG : DT_APP_LR_OK;
  if(*error != DT_APP_LR_OK)
  {
    g_string_free(data, TRUE);
    return NULL;
  }
  *size = data->len;
  return g_string_free(data, FALSE);
}

dt_app_lr_file_t *dt_app_lr_read(const char *path,
                                 const gsize max,
                                 dt_app_lr_error_t *error)
{
  gsize size = 0;
  char *data = dt_app_lr_load(path, max, &size, error);
  if(!data) return NULL;
  dt_app_lr_file_t *file = dt_app_lr_parse(data, size, path, error);
  g_free(data);
  return file;
}

/* ---- inside a photo ---- */

static gboolean _read_at(FILE *f,
                         const guint32 place,
                         void *data,
                         const gsize size)
{
  return !fseek(f, (long)place, SEEK_SET) && fread(data, 1, size, f) == size;
}

static guint32 _n16(const guchar *d,
                    const gboolean little)
{
  return little ? d[0] | d[1] << 8 : d[0] << 8 | d[1];
}

static guint32 _n32(const guchar *d,
                    const gboolean little)
{
  return little ? _n16(d, TRUE) | _n16(d + 2, TRUE) << 16
                : _n16(d, FALSE) << 16 | _n16(d + 2, FALSE);
}

static char *_jpeg_packet(FILE *f,
                          gsize *size)
{
  static const char head[] = "http://ns.adobe.com/xap/1.0/";
  guint32 at = 2;
  // the packet comes before the image, among a few segments
  for(int i = 0; i < 64; i++)
  {
    guchar d[4];
    if(!_read_at(f, at, d, 4) || d[0] != 0xff || d[1] == 0xda || d[1] == 0xd9) return NULL;
    const guint32 length = _n16(d + 2, FALSE);
    if(length < 2) return NULL;
    if(d[1] == 0xe1 && length > 2 + sizeof(head))
    {
      char *data = g_malloc(length - 2);
      if(_read_at(f, at + 4, data, length - 2) && !memcmp(data, head, sizeof(head)))
      {
        *size = length - 2 - sizeof(head);
        memmove(data, data + sizeof(head), *size);
        return data;
      }
      g_free(data);
    }
    at += 2 + length;
  }
  return NULL;
}

static char *_tiff_packet(FILE *f,
                          const guint32 length,
                          gsize *size)
{
  guchar d[12];
  if(!_read_at(f, 0, d, 8)) return NULL;
  const gboolean little = d[0] == 'I';
  const guint32 directory = _n32(d + 4, little);
  if(directory > length || !_read_at(f, directory, d, 2)) return NULL;
  const guint32 count = _n16(d, little);
  for(guint32 i = 0; i < count; i++)
  {
    if(!_read_at(f, directory + 2 + 12 * i, d, 12)) return NULL;
    if(_n16(d, little) != 700) continue;
    const guint32 bytes = _n32(d + 4, little), place = _n32(d + 8, little);
    if(bytes < 5 || bytes > DT_APP_LR_PHOTO_MAX || place > length || bytes > length - place)
      return NULL;
    char *data = g_malloc(bytes);
    if(_read_at(f, place, data, bytes))
    {
      *size = bytes;
      return data;
    }
    g_free(data);
    return NULL;
  }
  return NULL;
}

dt_app_lr_file_t *dt_app_lr_read_inside(const char *path,
                                        dt_app_lr_error_t *error)
{
  *error = DT_APP_LR_UNREADABLE;
  GStatBuf info;
  if(g_stat(path, &info) || !S_ISREG(info.st_mode)) return NULL;
  FILE *f = g_fopen(path, "rb");
  if(!f) return NULL;
  guchar d[4] = { 0 };
  gsize size = 0;
  char *data = NULL;
  *error = DT_APP_LR_NO_SETTINGS;
  if(_read_at(f, 0, d, 4))
  {
    if(d[0] == 0xff && d[1] == 0xd8)
      data = _jpeg_packet(f, &size);
    else if(!memcmp(d, "II", 2) || !memcmp(d, "MM", 2))
      data = _tiff_packet(f, (guint32)MIN(info.st_size, G_MAXINT32), &size);
    else
      *error = DT_APP_LR_NOT_LOOKED;
  }
  fclose(f);
  if(!data) return NULL;
  // a packet may be filled up with zeros
  while(size && !data[size - 1]) size--;
  dt_app_lr_file_t *file = dt_app_lr_parse(data, size, ".xmp", error);
  g_free(data);
  if(!file && *error == DT_APP_LR_EMPTY) *error = DT_APP_LR_NO_SETTINGS;
  return file;
}

const char *dt_app_lr_error_text(const dt_app_lr_error_t error)
{
  switch(error)
  {
    case DT_APP_LR_OK:          return "";
    case DT_APP_LR_EMPTY:       return "fichier vide";
    case DT_APP_LR_TOO_BIG:     return "fichier trop gros";
    case DT_APP_LR_ENCODING:    return "texte illisible";
    case DT_APP_LR_FORBIDDEN:   return "contenu interdit dans un preset";
    case DT_APP_LR_NO_SETTINGS: return "aucun réglage dedans";
    case DT_APP_LR_NOT_WRITTEN: return "copie impossible, le disque est peut-être plein";
    case DT_APP_LR_NOT_LOOKED:  return "réglages dans la photo non lus pour ce format";
    default:                    return "fichier illisible";
  }
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
