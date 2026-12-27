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

#include "gui/app/albums/albums_model.h"
#include "gui/app/albums/albums_names.h"
#include "gui/app/export/export_names.h"
#include "gui/app/app_shell.h"
#include "common/collection.h"
#include "common/database.h"
#include "common/debug.h"
#include "common/image.h"
#include "common/undo.h"
#include "control/conf.h"
#include "control/control.h"
#include "dtgtk/thumbtable.h"

#define RULE "plugins/lighttable/collect/"

static sqlite3_stmt *_prepare(const char *query)
{
  sqlite3_stmt *stmt;
  DT_DEBUG_SQLITE3_PREPARE_V2(dt_database_get(darktable.db), query, -1, &stmt, NULL);
  return stmt;
}

/* ---- reading ---- */

void dt_app_album_free(gpointer data)
{
  dt_app_album_t *album = data;
  if(!album) return;
  g_free(album->tag);
  g_free(album);
}

static int _by_name(gconstpointer a,
                    gconstpointer b)
{
  const dt_app_album_t *x = a, *y = b;
  char *folder_x = dt_app_album_folder(x->tag), *folder_y = dt_app_album_folder(y->tag);
  int order = !folder_x || !folder_y ? (folder_x != NULL) - (folder_y != NULL)
                                     : g_utf8_collate(folder_x, folder_y);
  if(!order) order = g_utf8_collate(dt_app_album_title(x->tag), dt_app_album_title(y->tag));
  g_free(folder_x);
  g_free(folder_y);
  return order ? order : g_strcmp0(x->tag, y->tag);
}

// id 0: all of them, in the order they were made
static GList *_read(const guint id)
{
  GList *albums = NULL;
  // clang-format off
  sqlite3_stmt *stmt = _prepare(
    "SELECT t.id, t.name, COUNT(mi.id),"
    "       (SELECT i.id FROM main.tagged_images AS c JOIN main.images AS i ON i.id = c.imgid"
    "        WHERE c.tagid = t.id AND (i.flags & ?2) = 0"
    "        ORDER BY c.position, i.filename, i.version, i.id LIMIT 1)"
    " FROM data.tags AS t"
    " LEFT JOIN main.tagged_images AS ti ON ti.tagid = t.id"
    " LEFT JOIN main.images AS mi ON mi.id = ti.imgid AND (mi.flags & ?2) = 0"
    " WHERE SUBSTR(t.name, 1, 7) = 'albums|' AND LENGTH(t.name) > 7 AND (?1 = 0 OR t.id = ?1)"
    " GROUP BY t.id ORDER BY t.id");
  // clang-format on
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, id);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, DT_IMAGE_REMOVE);
  while(sqlite3_step(stmt) == SQLITE_ROW)
  {
    dt_app_album_t *album = g_new0(dt_app_album_t, 1);
    album->id = sqlite3_column_int(stmt, 0);
    album->tag = g_strdup((const char *)sqlite3_column_text(stmt, 1));
    album->count = sqlite3_column_int(stmt, 2);
    album->cover = album->count ? sqlite3_column_int(stmt, 3) : NO_IMGID;
    albums = g_list_prepend(albums, album);
  }
  sqlite3_finalize(stmt);
  return g_list_reverse(albums);
}

GList *dt_app_albums(void)
{
  return g_list_sort(_read(0), _by_name);
}

dt_app_album_t *dt_app_album_get(const guint id)
{
  GList *found = id ? _read(id) : NULL;
  dt_app_album_t *album = found ? found->data : NULL;
  g_list_free(found);
  return album;
}

GList *dt_app_album_photos(const guint id)
{
  GList *photos = NULL;
  sqlite3_stmt *stmt = _prepare(
    "SELECT i.id FROM main.tagged_images AS ti JOIN main.images AS i ON i.id = ti.imgid"
    " WHERE ti.tagid = ?1 AND (i.flags & ?2) = 0"
    " ORDER BY ti.position, i.filename, i.version, i.id");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, id);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, DT_IMAGE_REMOVE);
  while(sqlite3_step(stmt) == SQLITE_ROW)
    photos = g_list_prepend(photos, GINT_TO_POINTER(sqlite3_column_int(stmt, 0)));
  sqlite3_finalize(stmt);
  return g_list_reverse(photos);
}

GList *dt_app_without_versions(GList *photos)
{
  sqlite3_stmt *stmt = _prepare("SELECT 1 FROM main.images WHERE id = ?1 AND (flags & ?2) != 0");
  for(GList *l = photos; l;)
  {
    GList *next = g_list_next(l);
    DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, GPOINTER_TO_INT(l->data));
    DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, DT_IMAGE_REMOVE);
    if(sqlite3_step(stmt) == SQLITE_ROW) photos = g_list_delete_link(photos, l);
    DT_DEBUG_SQLITE3_RESET(stmt);
    l = next;
  }
  sqlite3_finalize(stmt);
  return photos;
}

char *dt_app_album_export_folder(const guint id)
{
  GList *albums = _read(0);
  const int n = g_list_length(albums);
  const char **titles = g_new0(const char *, n + 1);
  int at = -1, i = 0;
  for(const GList *l = albums; l; l = g_list_next(l), i++)
  {
    const dt_app_album_t *album = l->data;
    titles[i] = dt_app_album_title(album->tag);
    if(album->id == id) at = i;
  }
  char **folders = dt_app_export_folder_names(titles, n);
  char *folder = at >= 0 ? g_strdup(folders[at]) : NULL;
  g_strfreev(folders);
  g_free(titles);
  g_list_free_full(albums, dt_app_album_free);
  return folder;
}

/* ---- the album on screen ---- */

static guint _tag_id(const char *tag)
{
  sqlite3_stmt *stmt = _prepare("SELECT id FROM data.tags WHERE name = ?1");
  DT_DEBUG_SQLITE3_BIND_TEXT(stmt, 1, tag, -1, SQLITE_TRANSIENT);
  const guint id = sqlite3_step(stmt) == SQLITE_ROW ? sqlite3_column_int(stmt, 0) : 0;
  sqlite3_finalize(stmt);
  return id;
}

guint dt_app_album_shown(void)
{
  if(dt_conf_get_int(RULE "num_rules") != 1
     || dt_conf_get_int(RULE "item0") != DT_COLLECTION_PROP_TAG)
    return 0;
  char *tag = dt_conf_get_string(RULE "string0");
  const guint id = g_str_has_prefix(tag, DT_APP_ALBUMS) ? _tag_id(tag) : 0;
  g_free(tag);
  return id;
}

static void _show_tag(const char *tag,
                      const guint id)
{
  dt_conf_set_int(RULE "num_rules", 1);
  dt_conf_set_int(RULE "item0", DT_COLLECTION_PROP_TAG);
  dt_conf_set_int(RULE "mode0", 0);
  dt_conf_set_string(RULE "string0", tag);
  dt_collection_set_tag_id((dt_collection_t *)darktable.collection, id);
  dt_collection_update_query(darktable.collection, DT_COLLECTION_CHANGE_NEW_QUERY,
                             DT_COLLECTION_PROP_UNDEF, NULL);
}

void dt_app_album_show(const guint id)
{
  dt_app_album_t *album = dt_app_album_get(id);
  if(!album) return;
  _show_tag(album->tag, id);
  dt_app_album_free(album);
  dt_app_show(DT_APP_GRID);
}

gboolean dt_app_album_follow(void)
{
  const guint shown = dt_app_album_shown();
  if(darktable.collection->tagid == shown) return FALSE;
  // of another tag, chosen in advanced mode: its order is its own
  if(!shown && dt_conf_get_int(RULE "num_rules") == 1
     && dt_conf_get_int(RULE "item0") == DT_COLLECTION_PROP_TAG)
    return FALSE;
  dt_collection_set_tag_id((dt_collection_t *)darktable.collection, shown);
  if(!darktable.collection->params.sorts[DT_COLLECTION_SORT_CUSTOM_ORDER]) return FALSE;
  // the grid keeps its first photo at the top, that may now be far from the start
  dt_thumbtable_t *table = dt_ui_thumbtable(darktable.gui->ui);
  const gboolean at_start = table->mode == DT_THUMBTABLE_MODE_FILEMANAGER && table->offset <= 1;
  dt_collection_update_query(darktable.collection, DT_COLLECTION_CHANGE_RELOAD,
                             DT_COLLECTION_PROP_UNDEF, NULL);
  if(at_start) dt_thumbtable_set_offset(table, 1, TRUE);
  return TRUE;
}

/* ---- steps ---- */

/* one album through all its steps. The number of a tag that is gone is given to
   the next tag, and its name may be taken: what the undo makes again may have
   another number or name, and the other steps have to know it. */
typedef struct _identity_t
{
  guint id;      // 0: the order of all the photos
  char *name;    // of its tag now, NULL when it is gone
  GList *states; // it lives as long as they do
} _identity_t;

static GList *_identities = NULL;

// an album at one moment
typedef struct _state_t
{
  _identity_t *album;
  char *tag;         // NULL: there is no such album
  char *synonyms;
  int flags;
  GHashTable *rows;  // photo -> its position
} _state_t;

typedef struct _step_t
{
  _state_t *before, *after;
} _step_t;

static _state_t *_state_new(_identity_t *album)
{
  _state_t *state = g_new0(_state_t, 1);
  state->album = album;
  album->states = g_list_prepend(album->states, state);
  state->rows = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
  return state;
}

static void _state_free(_state_t *state)
{
  if(!state) return;
  _identity_t *album = state->album;
  album->states = g_list_remove(album->states, state);
  if(!album->states)
  {
    _identities = g_list_remove(_identities, album);
    g_free(album->name);
    g_free(album);
  }
  g_free(state->tag);
  g_free(state->synonyms);
  g_hash_table_destroy(state->rows);
  g_free(state);
}

static void _step_free(gpointer data)
{
  _step_t *step = data;
  _state_free(step->before);
  _state_free(step->after);
  g_free(step);
}

static _identity_t *_identity_new(const guint id,
                                  const char *name)
{
  _identity_t *album = g_new0(_identity_t, 1);
  album->id = id;
  album->name = g_strdup(name);
  _identities = g_list_prepend(_identities, album);
  return album;
}

static char *_tag_name(const guint id)
{
  sqlite3_stmt *stmt = _prepare("SELECT name FROM data.tags WHERE id = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, id);
  char *name = sqlite3_step(stmt) == SQLITE_ROW
                 ? g_strdup((const char *)sqlite3_column_text(stmt, 0)) : NULL;
  sqlite3_finalize(stmt);
  return name;
}

// the one that the steps know, if the tag still has the name they gave it
static _identity_t *_identity_get(const guint id)
{
  char *name = id ? _tag_name(id) : NULL;
  _identity_t *found = NULL;
  for(const GList *l = _identities; l && !found; l = g_list_next(l))
  {
    _identity_t *album = l->data;
    if(album->id == id && !g_strcmp0(album->name, name)) found = album;
  }
  if(!found) found = _identity_new(id, name);
  g_free(name);
  return found;
}

static _state_t *_state_read(const guint id)
{
  _state_t *state = _state_new(_identity_get(id));
  sqlite3_stmt *stmt = _prepare("SELECT name, synonyms, flags FROM data.tags WHERE id = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, id);
  if(id && sqlite3_step(stmt) == SQLITE_ROW)
  {
    state->tag = g_strdup((const char *)sqlite3_column_text(stmt, 0));
    state->synonyms = g_strdup((const char *)sqlite3_column_text(stmt, 1));
    state->flags = sqlite3_column_int(stmt, 2);
  }
  sqlite3_finalize(stmt);
  // hidden versions too: left behind, they would keep the tag of a deleted album
  stmt = _prepare(id ? "SELECT imgid, position FROM main.tagged_images WHERE tagid = ?1"
                     : "SELECT id, position FROM main.images WHERE ?1 = 0");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, id);
  while(sqlite3_step(stmt) == SQLITE_ROW)
  {
    gint64 *position = g_new(gint64, 1);
    *position = sqlite3_column_int64(stmt, 1);
    g_hash_table_insert(state->rows, GINT_TO_POINTER(sqlite3_column_int(stmt, 0)), position);
  }
  sqlite3_finalize(stmt);
  return state;
}

static void _run_row(sqlite3_stmt *stmt,
                     const guint id,
                     const gpointer photo,
                     const gint64 position)
{
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, GPOINTER_TO_INT(photo));
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, id);
  DT_DEBUG_SQLITE3_BIND_INT64(stmt, 3, position);
  sqlite3_step(stmt);
  DT_DEBUG_SQLITE3_RESET(stmt);
}

// LIKE both ways: darktable's rules do not see the case, and for them "_" is
// any character, so two such albums would show each other's photos
static gboolean _taken(const char *tag,
                       const guint but)
{
  sqlite3_stmt *stmt = _prepare("SELECT 1 FROM data.tags"
                                " WHERE id != ?2 AND (name LIKE ?1 OR ?1 LIKE name)");
  DT_DEBUG_SQLITE3_BIND_TEXT(stmt, 1, tag, -1, SQLITE_TRANSIENT);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 2, but);
  const gboolean taken = sqlite3_step(stmt) == SQLITE_ROW;
  sqlite3_finalize(stmt);
  return taken;
}

// a number that neither a tag nor a photo has
static guint _free_id(void)
{
  sqlite3_stmt *stmt = _prepare("SELECT IFNULL(MAX(id), 0) + 1 FROM"
                                " (SELECT id FROM data.tags UNION ALL"
                                "  SELECT tagid FROM main.tagged_images)");
  sqlite3_step(stmt);
  const guint id = sqlite3_column_int(stmt, 0);
  sqlite3_finalize(stmt);
  return id;
}

static gboolean _id_is_free(const guint id)
{
  sqlite3_stmt *stmt = _prepare("SELECT 1 FROM data.tags WHERE id = ?1"
                                " UNION ALL SELECT 1 FROM main.tagged_images WHERE tagid = ?1");
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, id);
  const gboolean is_free = sqlite3_step(stmt) != SQLITE_ROW;
  sqlite3_finalize(stmt);
  return is_free;
}

// "Mer" was taken since: "Mer (2)", in all the steps of this album
static void _use_free_name(_identity_t *album,
                           const char *wanted)
{
  if(!_taken(wanted, album->id)) return;
  char *old = g_strdup(wanted), *name = NULL;
  for(int i = 2; !name || _taken(name, album->id); i++)
  {
    g_free(name);
    name = g_strdup_printf("%s (%d)", old, i);
  }
  for(const GList *l = album->states; l; l = g_list_next(l))
  {
    _state_t *state = l->data;
    if(g_strcmp0(state->tag, old)) continue;
    g_free(state->tag);
    state->tag = g_strdup(name);
  }
  g_free(old);
  g_free(name);
}

static gboolean _write_tag(const char *query,
                           const _state_t *to)
{
  sqlite3_stmt *stmt = _prepare(query);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, to->album->id);
  DT_DEBUG_SQLITE3_BIND_TEXT(stmt, 2, to->tag, -1, SQLITE_TRANSIENT);
  DT_DEBUG_SQLITE3_BIND_TEXT(stmt, 3, to->synonyms, -1, SQLITE_TRANSIENT);
  DT_DEBUG_SQLITE3_BIND_INT(stmt, 4, to->flags);
  const gboolean ok = sqlite3_step(stmt) == SQLITE_DONE;
  sqlite3_finalize(stmt);
  return ok;
}

// the tag of the album as it has to be: nothing else is done with a number
// before its name is known to be ours. FALSE: there is no such album
static gboolean _settle_tag(const _state_t *from,
                            const _state_t *to)
{
  _identity_t *album = to->album;
  if(!album->id) return TRUE;
  if(album->name)
  {
    char *name = _tag_name(album->id);
    const gboolean ours = !g_strcmp0(name, album->name);
    g_free(name);
    // taken away and made again by another part of darktable
    if(!ours) album->id = _tag_id(album->name);
    if(!album->id)
    {
      album->id = _free_id();
      g_clear_pointer(&album->name, g_free);
    }
  }
  if(!to->tag) return album->name != NULL;
  if(album->name && !g_strcmp0(album->name, to->tag)) return TRUE;
  // photos cannot be put in an album that somebody else has deleted
  if(!album->name && from->tag) return FALSE;

  if(!album->name && !_id_is_free(album->id)) album->id = _free_id();
  _use_free_name(album, to->tag);
  const gboolean ok = _write_tag(album->name
    ? "UPDATE data.tags SET name = ?2, synonyms = ?3, flags = ?4 WHERE id = ?1"
    : "INSERT INTO data.tags (id, name, synonyms, flags) VALUES (?1, ?2, ?3, ?4)", to);
  if(!ok) return FALSE;
  g_free(album->name);
  album->name = g_strdup(to->tag);
  return TRUE;
}

// what is different between the two, and only that: an import may have added
// photos in between. Gives the photos whose .xmp is not true any more
static GList *_apply(const _state_t *from,
                     const _state_t *to)
{
  GList *touched = NULL;
  dt_database_start_transaction(darktable.db);
  if(!_settle_tag(from, to))
  {
    dt_database_release_transaction(darktable.db);
    return NULL;
  }
  const guint id = to->album->id;
  if(to->tag && g_strcmp0(from->tag, to->tag))
  {
    GHashTableIter all;
    gpointer photo;
    g_hash_table_iter_init(&all, to->rows);
    while(g_hash_table_iter_next(&all, &photo, NULL)) touched = g_list_prepend(touched, photo);
  }

  GHashTableIter iter;
  gpointer photo, value;
  sqlite3_stmt *stmt = _prepare("DELETE FROM main.tagged_images WHERE imgid = ?1 AND tagid = ?2"
                                " AND ?3 IS NOT NULL");
  g_hash_table_iter_init(&iter, from->rows);
  while(g_hash_table_iter_next(&iter, &photo, &value))
    if(!g_hash_table_contains(to->rows, photo) && id)
    {
      _run_row(stmt, id, photo, 0);
      touched = g_list_prepend(touched, photo);
    }
  sqlite3_finalize(stmt);

  // a photo may have left the library since, and the tag may not be there
  sqlite3_stmt *insert = _prepare(
    "INSERT OR REPLACE INTO main.tagged_images (imgid, tagid, position)"
    " SELECT i.id, t.id, ?3 FROM main.images AS i, data.tags AS t WHERE i.id = ?1 AND t.id = ?2");
  sqlite3_stmt *move = _prepare(id
    ? "UPDATE main.tagged_images SET position = ?3 WHERE imgid = ?1 AND tagid = ?2"
    : "UPDATE main.images SET position = ?3 WHERE id = ?1 AND ?2 = 0");
  g_hash_table_iter_init(&iter, to->rows);
  while(g_hash_table_iter_next(&iter, &photo, &value))
  {
    const gint64 *old = g_hash_table_lookup(from->rows, photo), *position = value;
    if(old && *old != *position) _run_row(move, id, photo, *position);
    if(!old && id)
    {
      _run_row(insert, id, photo, *position);
      touched = g_list_prepend(touched, photo);
    }
  }
  sqlite3_finalize(insert);
  sqlite3_finalize(move);

  if(from->tag && !to->tag)
  {
    stmt = _prepare("DELETE FROM data.tags WHERE id = ?1"
                    " AND NOT EXISTS (SELECT 1 FROM main.tagged_images WHERE tagid = ?1)");
    DT_DEBUG_SQLITE3_BIND_INT(stmt, 1, id);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    // still there when an import has put photos in it since
    g_free(to->album->name);
    to->album->name = _tag_name(id);
  }
  dt_database_release_transaction(darktable.db);
  return touched;
}

static gboolean _raise_changed(gpointer data)
{
  DT_CONTROL_SIGNAL_RAISE(DT_SIGNAL_TAG_CHANGED);
  return G_SOURCE_REMOVE;
}

static gboolean _show_again(gpointer tag)
{
  // undone and done again in a hurry: only the last state counts
  const guint id = tag ? _tag_id(tag) : 0;
  if(id) _show_tag(tag, id);
  else if(!dt_app_album_shown()) dt_app_show_all_photos();
  return G_SOURCE_REMOVE;
}

// the screen and the .xmp files, after a step
static void _show_step(const _state_t *from,
                       const _state_t *to,
                       GList *touched)
{
  char *rule = dt_conf_get_string(RULE "string0");
  const gboolean named = from->tag && dt_conf_get_int(RULE "num_rules") == 1
                         && dt_conf_get_int(RULE "item0") == DT_COLLECTION_PROP_TAG
                         && !g_strcmp0(rule, from->tag);
  g_free(rule);
  if(named && g_strcmp0(from->tag, to->tag))
    // later: this may be the undo of darktable, that is not to be entered again
    g_idle_add_full(G_PRIORITY_DEFAULT, _show_again, g_strdup(to->tag), g_free);
  else if(darktable.collection->tagid == to->album->id)
    dt_collection_update_query(darktable.collection, DT_COLLECTION_CHANGE_RELOAD,
                               DT_COLLECTION_PROP_UNDEF, NULL);
  // the .xmp of a hidden version would bring it back at the next import
  touched = dt_app_without_versions(touched);
  if(touched) dt_image_synch_xmps(touched);
  g_list_free(touched);
  g_idle_add(_raise_changed, NULL);
}

static void _undo(gpointer user_data,
                  const dt_undo_type_t type,
                  const dt_undo_data_t data,
                  const dt_undo_action_t action,
                  GList **imgs)
{
  const _step_t *step = data;
  const _state_t *from = action == DT_ACTION_UNDO ? step->after : step->before;
  const _state_t *to = action == DT_ACTION_UNDO ? step->before : step->after;
  _show_step(from, to, _apply(from, to));
}

static void _record(_state_t *before,
                    _state_t *after)
{
  _step_t *step = g_new0(_step_t, 1);
  step->before = before;
  step->after = after;
  dt_undo_record(darktable.undo, NULL, DT_UNDO_TAGS, step, _undo, _step_free);
  dt_app_refresh();
}

static void _do(_state_t *before,
                _state_t *after)
{
  _show_step(before, after, _apply(before, after));
  _record(before, after);
}

static _state_t *_copy(const _state_t *state)
{
  _state_t *copy = _state_new(state->album);
  copy->tag = g_strdup(state->tag);
  copy->synonyms = g_strdup(state->synonyms);
  copy->flags = state->flags;
  GHashTableIter iter;
  gpointer photo, value;
  g_hash_table_iter_init(&iter, state->rows);
  while(g_hash_table_iter_next(&iter, &photo, &value))
  {
    gint64 *position = g_new(gint64, 1);
    *position = *(gint64 *)value;
    g_hash_table_insert(copy->rows, photo, position);
  }
  return copy;
}

// after the others, in the order given
static int _add_rows(_state_t *state,
                     const GList *photos)
{
  // as darktable numbers them: the high half counts, the low one is the room
  // for the photos moved in between
  gint64 last = 0;
  GHashTableIter iter;
  gpointer value;
  g_hash_table_iter_init(&iter, state->rows);
  while(g_hash_table_iter_next(&iter, NULL, &value)) last = MAX(last, *(gint64 *)value);
  last >>= 32;
  int added = 0;
  for(const GList *l = photos; l; l = g_list_next(l))
    if(!g_hash_table_contains(state->rows, l->data))
    {
      gint64 *position = g_new(gint64, 1);
      *position = (last + ++added) << 32;
      g_hash_table_insert(state->rows, l->data, position);
    }
  return added;
}

#define TAKEN "Un album porte déjà ce nom."

guint dt_app_album_create(const char *text,
                          const GList *photos,
                          const char **why)
{
  char *tag = dt_app_album_tag(text, NULL, why);
  if(!tag) return 0;
  if(_taken(tag, 0))
  {
    g_free(tag);
    *why = TAKEN;
    return 0;
  }
  _identity_t *album = _identity_new(_free_id(), NULL);
  _state_t *before = _state_new(album), *after = _state_new(album);
  after->tag = tag;
  _add_rows(after, photos);
  _do(before, after);
  if(!album->name) *why = "L’album n’a pas pu être créé.";
  return album->name ? album->id : 0;
}

gboolean dt_app_album_rename(const guint id,
                             const char *text,
                             const char **why)
{
  _state_t *before = _state_read(id);
  *why = "Cet album n’existe plus.";
  if(!before->tag)
  {
    _state_free(before);
    return FALSE;
  }
  char *tag = g_strcmp0(text, dt_app_album_title(before->tag))
                ? dt_app_album_tag(text, before->tag, why) : g_strdup(before->tag);
  if(tag && _taken(tag, id))
  {
    *why = TAKEN;
    g_clear_pointer(&tag, g_free);
  }
  if(!tag || !g_strcmp0(tag, before->tag))
  {
    const gboolean same = tag != NULL;
    g_free(tag);
    _state_free(before);
    return same;
  }
  _state_t *after = _copy(before);
  g_free(after->tag);
  after->tag = tag;
  _do(before, after);
  return TRUE;
}

void dt_app_album_delete(const guint id)
{
  _state_t *before = _state_read(id);
  if(before->tag) _do(before, _state_new(before->album));
  else _state_free(before);
}

int dt_app_album_add(const guint id,
                     const GList *photos)
{
  _state_t *before = _state_read(id);
  _state_t *after = _copy(before);
  const int n = before->tag ? _add_rows(after, photos) : 0;
  if(n)
  {
    _do(before, after);
    return n;
  }
  _state_free(before);
  _state_free(after);
  return 0;
}

int dt_app_album_remove(const guint id,
                        const GList *photos)
{
  _state_t *before = _state_read(id);
  _state_t *after = _copy(before);
  int n = 0;
  for(const GList *l = photos; l; l = g_list_next(l)) n += g_hash_table_remove(after->rows, l->data);
  if(n)
  {
    _do(before, after);
    return n;
  }
  _state_free(before);
  _state_free(after);
  return 0;
}

/* ---- the order by hand ---- */

static _state_t *_dragged = NULL;

void dt_app_album_order_begin(void)
{
  _state_free(_dragged);
  _dragged = _state_read(darktable.collection->tagid);
}

gboolean dt_app_album_order_end(void)
{
  if(!_dragged) return FALSE;
  _state_t *before = _dragged;
  _dragged = NULL;
  _state_t *after = _state_read(before->album->id);
  gboolean moved = g_hash_table_size(before->rows) == g_hash_table_size(after->rows), other = FALSE;
  GHashTableIter iter;
  gpointer photo, value;
  g_hash_table_iter_init(&iter, before->rows);
  while(moved && g_hash_table_iter_next(&iter, &photo, &value))
  {
    const gint64 *now = g_hash_table_lookup(after->rows, photo);
    if(!now) moved = FALSE; // another photo: not the work of the drag
    else other |= *now != *(gint64 *)value;
  }
  if(moved && other)
  {
    _record(before, after);
    return TRUE;
  }
  _state_free(before);
  _state_free(after);
  return FALSE;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
