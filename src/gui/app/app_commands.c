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
#include "gui/gtk.h"
#include "libs/lib.h"

#include <math.h>

typedef struct _handler_t
{
  dt_app_command_t press;
  void (*release)(void);
} _handler_t;

typedef struct _command_t
{
  const char *id;
  const char *key; // as gtk_accelerator_parse() reads it, <Primary> is Cmd on a Mac
  gboolean repeat; // goes on while the key is down
  // the rest is filled at run time
  GSList *handlers;
  void (*release)(void); // of the handler that took the key now down
  guint16 keycode;       // of the key now down, 0 if it is up
  guint keyval;
  gboolean primary, shift, alt;
} _command_t;

static _command_t _commands[] =
{
  { "grille", "g" },
  { "photo", "d" },
  { "reglages", "e" },
  { "retouche", "t" },
  { "masques", "m" },
  { "recadrer", "c" },
  { "precedente", "Left", TRUE },
  { "suivante", "Right", TRUE },
  { "detail", "z" },
  { "balayer", "space" },
  { "tache-suivante", "n" },
  { "corriger", "Return" },
  { "refuser", "BackSpace" },
  { "autre-source", "slash" },
  { "sans-correction", "v" },
  { "original", "o" },
  { "visualiser", "a" },
  { "reperes", "h" },
  { "avant-apres", "y" },
  { "note-0", "0" },
  { "note-1", "1" },
  { "note-2", "2" },
  { "note-3", "3" },
  { "note-4", "4" },
  { "note-5", "5" },
  { "retenir", "p" },
  { "rejeter", "x" },
  { "enlever", "u" },
  { "plein-ecran", "f" },
  { "annuler", "<Primary>z", TRUE },
  { "retablir", "<Primary><Shift>z", TRUE },
  { "copier-reglages", "<Primary><Shift>c" },
  { "coller-reglages", "<Primary><Shift>v" },
  { "masque-objet", "s" },
  { "masque-pinceau", "b" },
  { "masque-degrade", "l" },
  { "masque-degrade-rond", "r" },
};

// word for word the table of DESIGN.md
static const char *const _list[][2] =
{
  { "Grille / photo", "G D" },
  { "Réglages", "E" },
  { "Retouche", "T" },
  { "Masques", "M" },
  { "Recadrer", "C" },
  { "Photo précédente / suivante", "← →" },
  { "Zoom sur le détail", "Z" },
  { "Se déplacer dans la photo", "Espace_+_glisser" },
  { "Balayer la photo zoomée", "Espace" },
  { "Tache suivante", "N" },
  { "Corriger / refuser la tache", "Entrée Retour_arrière" },
  { "Autre source", "/" },
  { "Voir sans cette correction", "V_maintenu" },
  { "Voir l’original", "O_maintenu" },
  { "Visualiser les taches", "A" },
  { "Cacher les repères", "H" },
  { "Taille du pinceau", "Option_+_molette" },
  { "Avant / après", "Y" },
  { "Note", "0 à 5" },
  { "Retenir / rejeter / enlever", "P X U" },
  { "Photo seule à l’écran", "F" },
  { "Annuler / rétablir", "Cmd_Z Cmd_Maj_Z" },
  { "Copier / coller les réglages", "Cmd_Maj_C Cmd_Maj_V" },
  { "Masques : objet, pinceau, dégradés", "S B L R" },
  { NULL, NULL }
};

const char *const (*dt_app_command_list(void))[2]
{
  return _list;
}

/* ---- registry ---- */

static _command_t *_command(const char *id)
{
  for(int i = 0; i < G_N_ELEMENTS(_commands); i++)
    if(!g_strcmp0(_commands[i].id, id)) return &_commands[i];
  g_warning("[app] unknown command '%s'", id);
  return NULL;
}

void dt_app_command_connect(const char *id,
                            dt_app_command_t press,
                            void (*release)(void))
{
  _command_t *c = _command(id);
  if(!c) return;
  _handler_t *h = g_new0(_handler_t, 1);
  h->press = press;
  h->release = release;
  c->handlers = g_slist_prepend(c->handlers, h);
}

gboolean dt_app_command_exists(const char *id)
{
  const _command_t *c = _command(id);
  return c && c->handlers;
}

static gboolean _press(_command_t *c)
{
  c->release = NULL;
  for(const GSList *l = c->handlers; l; l = g_slist_next(l))
  {
    const _handler_t *h = l->data;
    if(h->press())
    {
      c->release = h->release;
      return TRUE;
    }
  }
  return FALSE;
}

gboolean dt_app_command_run(const char *id)
{
  _command_t *c = _command(id);
  return c && _press(c);
}

/* ---- keys ---- */

static void _read_key(_command_t *c)
{
  gchar *conf = g_strdup_printf("app/keys/%s", c->id);
  const char *key = dt_conf_key_exists(conf) ? dt_conf_get_string_const(conf) : c->key;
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
  c->keycode = 0;
  void (*release)(void) = c->release;
  c->release = NULL;
  if(release) release();
}

gboolean dt_app_command_key(const GdkEventKey *event)
{
  if(event->type == GDK_KEY_RELEASE)
  {
    gboolean found = FALSE;
    for(int i = 0; i < G_N_ELEMENTS(_commands); i++)
      if(_commands[i].keycode && _commands[i].keycode == event->hardware_keycode)
      {
        _released(&_commands[i]);
        found = TRUE;
      }
    return found;
  }

  const guint digit = _digit_of(event);
  for(int i = 0; i < G_N_ELEMENTS(_commands); i++)
  {
    _command_t *c = &_commands[i];
    if(!_matches(c, event, digit)) continue;
    // the keyboard repeats a key that stays down
    const gboolean down = c->keycode == event->hardware_keycode;
    if(down && !c->repeat) return TRUE;
    c->keycode = event->hardware_keycode;
    _press(c);
    return TRUE;
  }
  return FALSE;
}

void dt_app_command_release_all(void)
{
  for(int i = 0; i < G_N_ELEMENTS(_commands); i++)
    if(_commands[i].keycode) _released(&_commands[i]);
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

static gboolean _before_after(void)
{
  dt_lib_module_t *snapshots = darktable.lib->proxy.snapshots.module;
  if(!dt_app_in_darkroom() || !snapshots) return FALSE;
  darktable.lib->proxy.snapshots.set_sidebyside(snapshots, FALSE);
  // against the photo before any change; the same call again ends it
  darktable.lib->proxy.snapshots.compare_history(snapshots, 0);
  dt_app_refresh();
  return TRUE;
}

// the shapes of the module in use. A tool that draws its own marks connects
// its own handler, asked before this one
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
   command "balayer". */
static float _space_x, _space_y;

static gboolean _space_pressed(void)
{
  if(!dt_app_in_darkroom()) return FALSE;
  darktable.develop->darkroom_skip_mouse_events = TRUE;
  dt_gui_cursor_set(dt_ui_center(darktable.gui->ui), "grab", G_STRFUNC);
  _space_x = darktable.develop->full.zoom_x;
  _space_y = darktable.develop->full.zoom_y;
  return TRUE;
}

static void _space_released(void)
{
  if(!darktable.develop) return;
  darktable.develop->darkroom_skip_mouse_events = FALSE;
  dt_gui_cursor_set(dt_ui_center(darktable.gui->ui), "default", G_STRFUNC);
  if(!dt_app_in_darkroom() || darktable.develop->full.zoom_x != _space_x
     || darktable.develop->full.zoom_y != _space_y)
    return;
  // the oldest handler is the one above
  for(const GSList *l = _command("balayer")->handlers; l && l->next; l = g_slist_next(l))
    if(((_handler_t *)l->data)->press()) return;
}

void dt_app_commands_init(void)
{
  for(int i = 0; i < G_N_ELEMENTS(_commands); i++) _read_key(&_commands[i]);

  static const struct { const char *id; dt_app_command_t press; } own[] =
  {
    { "grille", _grid }, { "photo", _photo }, { "reglages", _reglages },
    { "retouche", _retouche }, { "masques", _masques }, { "recadrer", _recadrer },
    { "precedente", _previous }, { "suivante", _next }, { "detail", _detail },
    { "avant-apres", _before_after }, { "reperes", _marks },
    { "note-0", _rate_0 }, { "note-1", _rate_1 }, { "note-2", _rate_2 },
    { "note-3", _rate_3 }, { "note-4", _rate_4 }, { "note-5", _rate_5 },
    { "retenir", _keep }, { "rejeter", _reject }, { "enlever", _unflag },
    { "plein-ecran", _full }, { "annuler", _undo }, { "retablir", _redo },
  };
  for(int i = 0; i < G_N_ELEMENTS(own); i++) dt_app_command_connect(own[i].id, own[i].press, NULL);
  dt_app_command_connect("balayer", _space_pressed, _space_released);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
