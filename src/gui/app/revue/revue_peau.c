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

#include "gui/app/revue/revue_peau.h"
#include "gui/app/app_shell.h"
#include "gui/app/revue/revue_work.h"

static dt_app_revue_spots_t _done = NULL;

static void _found(dt_app_work_t *w)
{
  dt_app_revue_spots_t done = _done;
  _done = NULL;
  if(w->end != DT_APP_SEARCH_DONE)
  {
    done(NULL, 0, w->end == DT_APP_SEARCH_STOPPED      ? "Recherche arrêtée."
                  : w->end == DT_APP_SEARCH_UNREADABLE ? "L’original est introuvable ou illisible."
                                                       : "Pas assez de mémoire pour cette photo.");
    return;
  }
  const float least = dt_app_search_threshold(DT_APP_SEARCH_SKIN, 0.5f);
  dt_app_revue_spot_t *spots = g_new(dt_app_revue_spot_t, w->found->count + 1);
  int count = 0;
  for(int i = 0; i < w->found->count; i++)
  {
    const dt_app_defect_t *d = w->found->list + i;
    if(d->score >= least) spots[count++] = (dt_app_revue_spot_t){ d->x, d->y, d->cover, d->sure };
  }
  done(spots, count, NULL);
  g_free(spots);
}

gboolean dt_app_revue_search_skin(dt_app_revue_spots_t done)
{
  const dt_imgid_t imgid = dt_app_photo();
  if(_done || dt_app_view() != DT_APP_PHOTO || !dt_is_valid_imgid(imgid)) return FALSE;
  _done = done;
  dt_app_work_search(imgid, DT_APP_SEARCH_SKIN, _found);
  return TRUE;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
