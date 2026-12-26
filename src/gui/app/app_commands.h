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

#include <gtk/gtk.h>

G_BEGIN_DECLS

/* the keys of the app. They are all in the table of app_commands.c, the same
   list as in DESIGN.md, so two tools cannot take the same one by accident. A
   tool only says what a command does:

     dt_app_command_connect("tache-suivante", _next_spot, NULL);

   the ids: grille photo reglages retouche masques recadrer precedente suivante
   detail balayer tache-suivante corriger refuser autre-source sans-correction
   original visualiser reperes avant-apres note-0..note-5 retenir rejeter
   enlever plein-ecran annuler retablir copier-reglages coller-reglages
   masque-objet masque-pinceau masque-degrade masque-degrade-rond.

   a key can be changed with the conf app/keys/<id>, written as GTK does
   ("<Primary>z", "space"). Letters typed in a field never get here. */

/** TRUE: done. FALSE: not for me now (another tool is open...), the next
 *  handler of the same command is tried, the last one connected first. */
typedef gboolean (*dt_app_command_t)(void);

/** release is for the held keys: called when the key goes up, or when the
 *  window loses the keyboard. NULL otherwise. */
void dt_app_command_connect(const char *id,
                            dt_app_command_t press,
                            void (*release)(void));

/** does what its key does; FALSE if nobody took it */
gboolean dt_app_command_run(const char *id);

/** has a handler: a button for a command nobody does yet is shown disabled */
gboolean dt_app_command_exists(const char *id);

/** the shortcut list, as (label, keys) rows; keys has a space between two
 *  keys and "_" for a space inside one. NULL ends the list. */
const char *const (*dt_app_command_list(void))[2];

/* ---- for app_shell.c ---- */

/** answers TRUE when the event belongs to a command */
gboolean dt_app_command_key(const GdkEventKey *event);

/** forgets the held keys */
void dt_app_command_release_all(void);

G_END_DECLS

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
