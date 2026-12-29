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

#include "gui/app/app_commands.h"
#include "gui/app/app_internal.h"
#include "control/conf.h"
#include "control/control.h"
#include "develop/develop.h"
#include "develop/masks.h"
#include "gui/app/versions/versions_compare.h"
#include "dtgtk/thumbtable.h"
#include "gui/gtk.h"
#include "libs/lib.h"

#include <math.h>

typedef struct _command_t
{
  const dt_app_key_t *def;
  const char *tool;      // NULL for the frame
  gboolean down;         // this one took the key now down
  guint16 keycode;       // of that key
  guint keyval;
  gboolean primary, shift, alt;
} _command_t;

static GList *_commands = NULL; // those of the frame first

/* ---- registry ---- */

static void _read_key(_command_t *c);
static void _update_tooltips(void);

void dt_app_command_register(const dt_app_key_t *keys,
                             const char *tool)
{
  for(const dt_app_key_t *k = keys; k && (k->id || k->label); k++)
  {
    _command_t *c = g_new0(_command_t, 1);
    c->def = k;
    c->tool = tool;
    if(k->key) _read_key(c);
    _commands = g_list_append(_commands, c);
  }
  _update_tooltips();
}

// a key of a tool is for the time it is open
static gboolean _listens(const _command_t *c)
{
  return c->def->press && (!c->tool || c->def->everywhere || dt_app_tool_is_open(c->tool));
}

gboolean dt_app_command_run(const char *id)
{
  for(const GList *l = _commands; l; l = g_list_next(l))
  {
    const _command_t *c = l->data;
    if(!g_strcmp0(c->def->id, id)) return _listens(c) && c->def->press();
  }
  g_warning("[app] unknown command '%s'", id);
  return FALSE;
}

/* ---- the list of shortcuts ---- */

// as written on the keys of a French Mac
static gchar *_key_text(const _command_t *c)
{
  if(c->def->shown) return g_strdup(c->def->shown);
  static const struct { guint keyval; const char *text; } names[] =
    { { GDK_KEY_Left, "←" }, { GDK_KEY_Right, "→" }, { GDK_KEY_Up, "↑" }, { GDK_KEY_Down, "↓" },
      { GDK_KEY_Return, "Entrée" }, { GDK_KEY_BackSpace, "Retour arrière" },
      { GDK_KEY_Delete, "Suppr" }, { GDK_KEY_space, "Espace" }, { GDK_KEY_Escape, "Échap" },
      { GDK_KEY_Page_Up, "Page ↑" }, { GDK_KEY_Page_Down, "Page ↓" },
      { GDK_KEY_Home, "Début" }, { GDK_KEY_End, "Fin" }, { GDK_KEY_Tab, "Tabulation" }, { GDK_KEY_ISO_Left_Tab, "Maj Tabulation" } };
  gchar *key = NULL;
  for(int i = 0; i < G_N_ELEMENTS(names) && !key; i++)
    if(names[i].keyval == c->keyval) key = g_strdup(names[i].text);
  if(!key)
  {
    char text[8] = { 0 };
    const gunichar letter = gdk_keyval_to_unicode(c->keyval);
    if(letter) g_unichar_to_utf8(g_unichar_toupper(letter), text);
    key = g_strdup(letter ? text : gdk_keyval_name(c->keyval));
  }
  gchar *all = g_strconcat(c->primary ? "Cmd " : "", c->alt ? "Option " : "",
                           c->shift ? "Maj " : "", key, c->def->release ? " maintenu" : "", NULL);
  g_free(key);
  return all;
}

void dt_app_command_rows_free(GList *rows)
{
  for(const GList *l = rows; l; l = g_list_next(l))
  {
    dt_app_key_row_t *row = l->data;
    g_list_free_full(row->keys, g_free);
    g_list_free(row->ids);
    g_free(row);
  }
  g_list_free(rows);
}

// the digits are the notes themselves, and what has a text of its own is done
// with the mouse
static gboolean _can_change(const _command_t *c)
{
  return c->def->press && c->def->key && !c->def->shown;
}

static gint _find_row(gconstpointer row,
                      gconstpointer key)
{
  const dt_app_key_row_t *r = row;
  const dt_app_key_t *k = key;
  return g_strcmp0(r->label, k->label) || g_strcmp0(r->group, k->group);
}

GList *dt_app_command_rows(void)
{
  GList *rows = NULL;
  for(const GList *l = _commands; l; l = g_list_next(l))
  {
    const _command_t *c = l->data;
    if(!c->def->label) continue;
    GList *found = g_list_find_custom(rows, c->def, _find_row);
    dt_app_key_row_t *row = found ? found->data : g_new0(dt_app_key_row_t, 1);
    row->keys = g_list_append(row->keys, _key_text(c));
    row->ids = g_list_append(row->ids, (gpointer)(_can_change(c) ? c->def->id : NULL));
    if(found) continue;
    row->label = c->def->label;
    row->group = c->def->group;
    // after the last one of the same group
    GList *after = NULL;
    for(GList *r = rows; r; r = g_list_next(r))
      if(!g_strcmp0(((dt_app_key_row_t *)r->data)->group, row->group)) after = r;
    rows = g_list_insert_before(rows, after ? after->next : NULL, row);
  }
  return rows;
}

/* ---- keys ---- */

// a tool may have its own way to do what a key of the frame does: it is not in
// the list, "retouche/reperes" follows "reperes"
static gchar *_conf_name(const _command_t *c)
{
  const char *slash = c->def->label ? NULL : strchr(c->def->id, '/');
  return g_strconcat("app/keys/", slash ? slash + 1 : c->def->id, NULL);
}

static void _read_key(_command_t *c)
{
  gchar *conf = _conf_name(c);
  const char *key = dt_conf_key_exists(conf) ? dt_conf_get_string_const(conf) : c->def->key;
  g_free(conf);

  // GTK turns <Primary> into a mask that is not the one of the events on a Mac
  c->primary = strstr(key, "<Primary>") != NULL;
  gchar **parts = g_strsplit(key, "<Primary>", -1);
  gchar *rest = g_strjoinv("", parts);
  GdkModifierType mods = 0;
  gtk_accelerator_parse(rest, &c->keyval, &mods);
  g_free(rest);
  g_strfreev(parts);
  c->shift = (mods & GDK_SHIFT_MASK) != 0;
  c->alt = (mods & GDK_MOD1_MASK) != 0;
}

// the digit on that key, whether the keyboard gives it alone or with Shift:
// a French one writes & é " ' ( on the keys of 1 to 5
static guint _digit_of(const GdkEventKey *event)
{
  if(event->keyval >= GDK_KEY_KP_0 && event->keyval <= GDK_KEY_KP_9)
    return event->keyval - GDK_KEY_KP_0 + GDK_KEY_0;
  GdkKeymap *keymap = gdk_keymap_get_for_display(gdk_window_get_display(event->window));
  for(int level = 0; level < 2; level++)
  {
    guint keyval = 0;
    if(gdk_keymap_translate_keyboard_state(keymap, event->hardware_keycode,
                                           level ? GDK_SHIFT_MASK : 0, event->group,
                                           &keyval, NULL, NULL, NULL)
       && keyval >= GDK_KEY_0 && keyval <= GDK_KEY_9)
      return keyval;
  }
  return 0;
}

static gboolean _matches(const _command_t *c,
                         const GdkEventKey *event,
                         const guint digit)
{
  GdkKeymap *keymap = gdk_keymap_get_for_display(gdk_window_get_display(event->window));
  const GdkModifierType primary =
    gdk_keymap_get_modifier_mask(keymap, GDK_MODIFIER_INTENT_PRIMARY_ACCELERATOR);
  if(((event->state & primary) != 0) != c->primary) return FALSE;
  if(((event->state & GDK_MOD1_MASK) != 0) != c->alt) return FALSE;
  // Control alone belongs to nobody on a Mac, where it is not the primary key
  if((event->state & GDK_CONTROL_MASK) && primary != GDK_CONTROL_MASK) return FALSE;

  if(c->keyval >= GDK_KEY_0 && c->keyval <= GDK_KEY_9) return digit == c->keyval;

  guint keyval = gdk_keyval_to_lower(event->keyval);
  if(keyval == GDK_KEY_KP_Enter) keyval = GDK_KEY_Return;
  if(keyval != gdk_keyval_to_lower(c->keyval)) return FALSE;
  // for a sign such as "/", Shift is only how the keyboard writes it
  const gboolean letter = g_unichar_isalpha(gdk_keyval_to_unicode(keyval));
  return !letter || ((event->state & GDK_SHIFT_MASK) != 0) == c->shift;
}

static void _released(_command_t *c)
{
  c->down = FALSE;
  if(c->def->release) c->def->release();
}

static gboolean _released_by(const guint16 keycode)
{
  gboolean found = FALSE;
  for(const GList *l = _commands; l; l = g_list_next(l))
  {
    _command_t *c = l->data;
    if(!c->down || c->keycode != keycode) continue;
    _released(c);
    found = TRUE;
  }
  return found;
}

// Space held moves the photo: the frame has it, and gives it to the tools
// when it was only pressed and released
static gboolean _is_space(const _command_t *c)
{
  return c->tool && c->keyval == GDK_KEY_space && !c->primary && !c->alt;
}

static int _running = 0;
static GList *_later = NULL;   // keys that came in the meantime, last one first

// a command may let GTK handle what waits (dt_gui_cursor_set_busy() does): a
// second key must not begin inside the first one, nor its release come too soon
static gboolean _press(const _command_t *c)
{
  _running++;
  const gboolean done = c->def->press();
  if(--_running == 0)
  {
    GList *keys = g_list_reverse(_later);
    _later = NULL;
    for(const GList *l = keys; l; l = g_list_next(l)) gdk_event_put(l->data);
    g_list_free_full(keys, (GDestroyNotify)gdk_event_free);
  }
  return done;
}

/* ---- changing a key ---- */

static struct
{
  const _command_t *command;
  void (*told)(const char *problem);
  GList *tooltips; // GtkWidget *
} _change;

static const _command_t *_by_id(const char *id)
{
  for(const GList *l = _commands; l; l = g_list_next(l))
    if(!g_strcmp0(((_command_t *)l->data)->def->id, id)) return l->data;
  return NULL;
}

static void _update_tooltips(void)
{
  for(const GList *l = _change.tooltips; l; l = g_list_next(l))
  {
    GtkWidget *widget = l->data;
    const _command_t *c = _by_id(g_object_get_data(G_OBJECT(widget), "app-command"));
    if(!c) continue;
    gchar *text = gtk_widget_get_tooltip_text(widget);
    char *end = text ? strrchr(text, '(') : NULL;
    if(end)
    {
      *end = '\0';
      gchar *key = _key_text(c), *now = g_strdup_printf("%s(%s)", text, key);
      gtk_widget_set_tooltip_text(widget, now);
      g_free(now);
      g_free(key);
    }
    g_free(text);
  }
}

static void _tooltip_gone(gpointer data,
                          GObject *widget)
{
  _change.tooltips = g_list_remove(_change.tooltips, widget);
}

void dt_app_command_tooltip(GtkWidget *widget,
                            const char *id)
{
  g_object_set_data(G_OBJECT(widget), "app-command", (gpointer)id);
  g_object_weak_ref(G_OBJECT(widget), _tooltip_gone, NULL);
  _change.tooltips = g_list_prepend(_change.tooltips, widget);
  _update_tooltips();
}

static void _read_all(void)
{
  for(const GList *l = _commands; l; l = g_list_next(l))
    if(((_command_t *)l->data)->def->key) _read_key(l->data);
  _update_tooltips();
}

// a key of the frame is for all the time: a tool with the same one would hide it
static const _command_t *_with_key(const _command_t *wanted,
                                   const _command_t *but)
{
  gchar *name = _conf_name(but);
  const _command_t *found = NULL;
  for(const GList *l = _commands; l && !found; l = g_list_next(l))
  {
    const _command_t *c = l->data;
    if(c == but || !c->def->press || !c->keyval) continue;
    if(gdk_keyval_to_lower(c->keyval) != wanted->keyval || c->primary != wanted->primary
       || c->alt != wanted->alt || c->shift != wanted->shift) continue;
    const gboolean both_listen = !c->tool || !but->tool || c->def->everywhere
                                 || but->def->everywhere || !strcmp(c->tool, but->tool);
    gchar *other = _conf_name(c);
    if(both_listen && strcmp(name, other)) found = c;
    g_free(other);
  }
  g_free(name);
  return found;
}

static void _tell_change(const char *problem)
{
  void (*told)(const char *problem) = _change.told;
  if(!problem) dt_app_command_change_end();
  if(told) told(problem);
}

static void _take_key(const GdkEventKey *event)
{
  if(event->is_modifier) return;
  if(event->keyval == GDK_KEY_Escape)
  {
    _tell_change(NULL);
    return;
  }
  GdkKeymap *keymap = gdk_keymap_get_for_display(gdk_window_get_display(event->window));
  const GdkModifierType primary =
    gdk_keymap_get_modifier_mask(keymap, GDK_MODIFIER_INTENT_PRIMARY_ACCELERATOR);
  _command_t c = { .primary = (event->state & primary) != 0,
                   .alt = (event->state & GDK_MOD1_MASK) != 0 };
  // as _matches() reads it
  const guint digit = _digit_of(event);
  c.keyval = digit ? digit : gdk_keyval_to_lower(event->keyval);
  if(c.keyval == GDK_KEY_KP_Enter) c.keyval = GDK_KEY_Return;
  c.shift = g_unichar_isalpha(gdk_keyval_to_unicode(c.keyval)) && (event->state & GDK_SHIFT_MASK);
  if((event->state & GDK_CONTROL_MASK) && primary != GDK_CONTROL_MASK)
  {
    _tell_change("La touche Control est gardée par le Mac. Choisis une autre touche.");
    return;
  }
  // of the window and of the brushes, that are in no table
  const gboolean kept = c.keyval == GDK_KEY_Tab || c.keyval == GDK_KEY_ISO_Left_Tab
    || c.keyval == GDK_KEY_bracketleft || c.keyval == GDK_KEY_bracketright
    || (c.primary && c.keyval == GDK_KEY_q);
  const _command_t *used = _with_key(&c, _change.command);
  if(kept || used)
  {
    const dt_app_key_t none = { 0 };
    c.def = &none;
    gchar *key = _key_text(&c);
    const char *label = used ? used->def->label ? used->def->label : digit ? "Note" : NULL : NULL;
    gchar *text = label ? g_strdup_printf("« %s » sert déjà à « %s ». Choisis une autre touche.", key, label)
                        : g_strdup_printf("« %s » sert déjà. Choisis une autre touche.", key);
    _tell_change(text);
    g_free(text);
    g_free(key);
    return;
  }
  gchar *name = gtk_accelerator_name(c.keyval, (c.shift ? GDK_SHIFT_MASK : 0)
                                               | (c.alt ? GDK_MOD1_MASK : 0));
  gchar *written = g_strconcat(c.primary ? "<Primary>" : "", name, NULL);
  gchar *conf = _conf_name(_change.command);
  dt_conf_set_string(conf, written);
  g_free(conf);
  g_free(written);
  g_free(name);
  _read_all();
  _tell_change(NULL);
}

void dt_app_command_change(const char *id,
                           void (*told)(const char *problem))
{
  _change.command = _by_id(id);
  _change.told = told;
}

const char *dt_app_command_changing(void)
{
  return _change.command ? _change.command->def->id : NULL;
}

void dt_app_command_change_end(void)
{
  _change.command = NULL;
  _change.told = NULL;
}

gboolean dt_app_command_any_changed(void)
{
  gboolean any = FALSE;
  for(const GList *l = _commands; l && !any; l = g_list_next(l))
  {
    if(!_can_change(l->data)) continue;
    gchar *conf = _conf_name(l->data);
    any = dt_conf_key_exists(conf);
    g_free(conf);
  }
  return any;
}

void dt_app_command_reset(void)
{
  for(const GList *l = _commands; l; l = g_list_next(l))
  {
    if(!_can_change(l->data)) continue;
    gchar *conf = _conf_name(l->data);
    dt_conf_remove_key(conf);
    g_free(conf);
  }
  _read_all();
}

gboolean dt_app_command_wait(const GdkEvent *event)
{
  if(_change.command)
  {
    if(event->type == GDK_KEY_PRESS) _take_key(&event->key);
    return TRUE;
  }
  if(!_running) return FALSE;
  _later = g_list_prepend(_later, gdk_event_copy(event));
  return TRUE;
}

gboolean dt_app_command_key(const GdkEventKey *event)
{
  if(event->type == GDK_KEY_RELEASE) return _released_by(event->hardware_keycode);

  const guint digit = _digit_of(event);
  // the keyboard repeats a key that stays down
  for(const GList *l = _commands; l; l = g_list_next(l))
  {
    const _command_t *c = l->data;
    if(!c->down || c->keycode != event->hardware_keycode || !_matches(c, event, digit)) continue;
    if(c->def->repeat && _listens(c)) _press(c);
    return TRUE;
  }

  gboolean known = FALSE;
  // the open tool, the keys marked everywhere, the frame
  for(int pass = 0; pass < 3; pass++)
    for(const GList *l = _commands; l; l = g_list_next(l))
    {
      _command_t *c = l->data;
      if(pass != (!c->tool ? 2 : c->def->everywhere ? 1 : 0)) continue;
      if(!c->def->key || !_listens(c) || _is_space(c) || !_matches(c, event, digit)) continue;
      known = TRUE;
      if(!_press(c)) continue;
      c->down = TRUE;
      c->keycode = event->hardware_keycode;
      return TRUE;
    }
  return known;
}

void dt_app_command_release_all(void)
{
  g_list_free_full(_later, (GDestroyNotify)gdk_event_free);
  _later = NULL;
  for(const GList *l = _commands; l; l = g_list_next(l))
    if(((_command_t *)l->data)->down) _released(l->data);
}

/* ---- the commands of the frame ---- */

static gboolean _grid(void)
{
  dt_app_show(DT_APP_GRID);
  return TRUE;
}

static gboolean _photo(void)
{
  dt_app_show(DT_APP_PHOTO);
  return TRUE;
}

#define OPEN_TOOL(function, id)                                                 \
  static gboolean function(void)                                                \
  {                                                                             \
    dt_app_tool_open(id);                                                       \
    return TRUE;                                                                \
  }
OPEN_TOOL(_reglages, "reglages")
OPEN_TOOL(_retouche, "retouche")
OPEN_TOOL(_masques, "masques")
OPEN_TOOL(_recadrer, "recadrer")
#undef OPEN_TOOL

static gboolean _previous(void)
{
  dt_app_step_photo(-1);
  return TRUE;
}

static gboolean _next(void)
{
  dt_app_step_photo(1);
  return TRUE;
}

#define GRID_MOVE(name, move)                                                    \
  static gboolean _##name(void)                                                  \
  {                                                                              \
    return dt_app_grid_move(DT_THUMBTABLE_MOVE_##move);                          \
  }
GRID_MOVE(up, UP)
GRID_MOVE(down, DOWN)
GRID_MOVE(page_up, PAGEUP)
GRID_MOVE(page_down, PAGEDOWN)
GRID_MOVE(first, START)
GRID_MOVE(last, END)
#undef GRID_MOVE

static gboolean _open_chosen(void)
{
  if(dt_app_view() != DT_APP_GRID || !dt_is_valid_imgid(dt_app_photo())) return FALSE;
  dt_app_show(DT_APP_PHOTO);
  return TRUE;
}

static gboolean _detail(void)
{
  if(dt_app_view() != DT_APP_PHOTO) return FALSE;
  dt_app_set_detail(!dt_app_get_detail());
  return TRUE;
}

#define RATE(n)                                                                 \
  static gboolean _rate_##n(void)                                               \
  {                                                                             \
    dt_app_rate(n);                                                             \
    return TRUE;                                                                \
  }
RATE(0) RATE(1) RATE(2) RATE(3) RATE(4) RATE(5)
#undef RATE

static gboolean _keep(void)
{
  dt_app_flag(DT_APP_FLAG_KEPT);
  return TRUE;
}

static gboolean _reject(void)
{
  dt_app_flag(DT_APP_FLAG_REJECTED);
  return TRUE;
}

static gboolean _unflag(void)
{
  dt_app_flag(DT_APP_FLAG_NONE);
  return TRUE;
}

static gboolean _full(void)
{
  if(dt_app_view() != DT_APP_PHOTO) return FALSE;
  dt_app_shell_set_full(!dt_app_shell_get_full());
  return TRUE;
}

static gboolean _undo(void)
{
  dt_app_undo();
  return TRUE;
}

static gboolean _redo(void)
{
  dt_app_redo();
  return TRUE;
}

static gboolean _original(void)
{
  dt_lib_module_t *snapshots = darktable.lib->proxy.snapshots.module;
  if(!dt_app_in_darkroom() || !snapshots) return FALSE;
  darktable.lib->proxy.snapshots.set_sidebyside(snapshots, FALSE);
  // against the photo before any change; the same call again ends it
  darktable.lib->proxy.snapshots.compare_history(snapshots, 0);
  dt_app_refresh();
  return TRUE;
}

static gboolean _before_after(void)
{
  if(!dt_app_in_darkroom()) return FALSE;
  const gboolean plain = dt_app_compares_without_retouch();
  if(!plain && (dt_app_comparing() || !dt_app_bars_compare_plain())) return _original();
  dt_app_compare_without_retouch();
  return TRUE;
}

// the shapes of the module in use. A tool that draws its own marks has its own
// "h" in its table, asked before this one
static gboolean _marks(void)
{
  dt_iop_module_t *module = dt_app_in_darkroom() ? darktable.develop->gui_module : NULL;
  if(!module) return FALSE;
  dt_masks_set_edit_mode(module, dt_masks_get_edit_mode() == DT_MASKS_EDIT_OFF
                         ? DT_MASKS_EDIT_FULL : DT_MASKS_EDIT_OFF);
  dt_control_queue_redraw_center();
  return TRUE;
}

/* Space held down: the left button moves the photo instead of working with
   the open tool. Pressed and released without moving it, Space is the
   key "space" of the open tool. */
static float _space_x, _space_y;
static int _space_presses; // of a button, until then

static gboolean _space_pressed(void)
{
  if(!dt_app_in_darkroom()) return FALSE;
  // the keyboard repeats it: where it began is not where it is now
  if(darktable.develop->darkroom_skip_mouse_events) return TRUE;
  darktable.develop->darkroom_skip_mouse_events = TRUE;
  dt_gui_cursor_set(dt_ui_center(darktable.gui->ui), "grab", G_STRFUNC);
  _space_x = darktable.develop->full.zoom_x;
  _space_y = darktable.develop->full.zoom_y;
  _space_presses = dt_app_canvas_presses();
  return TRUE;
}

static void _space_released(void)
{
  if(!darktable.develop) return;
  darktable.develop->darkroom_skip_mouse_events = FALSE;
  dt_gui_cursor_set(dt_ui_center(darktable.gui->ui), "default", G_STRFUNC);
  if(!dt_app_in_darkroom() || darktable.develop->full.zoom_x != _space_x
     || darktable.develop->full.zoom_y != _space_y
     // at the edge of the photo a drag moves nothing
     || darktable.control->button_down || dt_app_canvas_presses() != _space_presses)
    return;
  for(const GList *l = _commands; l; l = g_list_next(l))
  {
    const _command_t *c = l->data;
    if(c->def->key && _is_space(c) && _listens(c) && _press(c)) return;
  }
}

// labels and order of DESIGN.md
static const dt_app_key_t _keys[] =
{
  { "grille", "g", "Grille / photo", "Partout", _grid },
  { "photo", "d", "Grille / photo", "Partout", _photo },
  { "reglages", "e", "Réglages", "Partout", _reglages },
  { "retouche", "t", "Retouche", "Partout", _retouche },
  { "masques", "m", "Masques", "Partout", _masques },
  { "recadrer", "c", "Recadrer", "Partout", _recadrer },
  { "precedente", "Left", "Photo précédente / suivante", "Partout", _previous, .repeat = TRUE },
  { "suivante", "Right", "Photo précédente / suivante", "Partout", _next, .repeat = TRUE },
  { "detail", "z", "Zoom sur le détail", "Partout", _detail },
  { "deplacer", "space", "Se déplacer dans la photo", "Partout", _space_pressed, _space_released,
    .shown = "Espace + glisser" },
  { "reperes", "h", "Cacher les repères", "Partout", _marks },
  { "avant-apres", "y", "Avant / après", "Partout", _before_after },
  { "note-0", "0", "Note", "Partout", _rate_0, .shown = "0 à 5" },
  { "note-1", "1", NULL, "Partout", _rate_1 },
  { "note-2", "2", NULL, "Partout", _rate_2 },
  { "note-3", "3", NULL, "Partout", _rate_3 },
  { "note-4", "4", NULL, "Partout", _rate_4 },
  { "note-5", "5", NULL, "Partout", _rate_5 },
  { "retenir", "p", "Retenir / rejeter / enlever", "Partout", _keep },
  { "rejeter", "x", "Retenir / rejeter / enlever", "Partout", _reject },
  { "enlever", "u", "Retenir / rejeter / enlever", "Partout", _unflag },
  { "plein-ecran", "f", "Photo seule à l’écran", "Partout", _full },
  { "annuler", "<Primary>z", "Annuler / rétablir", "Partout", _undo, .repeat = TRUE },
  { "retablir", "<Primary><Shift>z", "Annuler / rétablir", "Partout", _redo, .repeat = TRUE },
  { "grille/ouvrir", "Return", "Ouvrir la photo", "Grille", _open_chosen },
  { "grille/dessus", "Up", "Photo du dessus / du dessous", "Grille", _up, .repeat = TRUE },
  { "grille/dessous", "Down", "Photo du dessus / du dessous", "Grille", _down, .repeat = TRUE },
  { "grille/page-avant", "Page_Up", "Page d’avant / d’après", "Grille", _page_up, .repeat = TRUE },
  { "grille/page-apres", "Page_Down", "Page d’avant / d’après", "Grille", _page_down, .repeat = TRUE },
  { "grille/premiere", "Home", "Première / dernière photo", "Grille", _first },
  { "grille/derniere", "End", "Première / dernière photo", "Grille", _last },
  { NULL }
};

void dt_app_commands_init(void)
{
  dt_app_command_register(_keys, NULL);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
