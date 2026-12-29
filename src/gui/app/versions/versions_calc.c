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

#include "gui/app/versions/versions_calc.h"

#include <math.h>
#include <string.h>

const char *dt_app_copy_group_title(const dt_app_group_t group)
{
  static const char *const titles[DT_APP_GROUPS] =
  {
    [DT_APP_GROUP_PROFILE] = "Profil et N&B",
    [DT_APP_GROUP_LIGHT] = "Lumière",
    [DT_APP_GROUP_CURVE] = "Courbe",
    [DT_APP_GROUP_COLOR] = "Couleur",
    [DT_APP_GROUP_MIXER] = "Mélangeur de couleurs",
    [DT_APP_GROUP_GRADING] = "Étalonnage",
    [DT_APP_GROUP_EFFECTS] = "Effets",
    [DT_APP_GROUP_DETAIL] = "Détail",
    [DT_APP_GROUP_OPTICS] = "Optique",
  };
  return titles[group];
}

/* ---- from one photo to another ---- */

gboolean dt_app_copy_changed(const dt_app_group_t group,
                             const dt_app_settings_t *s,
                             const dt_app_camera_t *camera)
{
  // the neutral optics of dt_app_group_is_neutral() are "no", a raw starts at
  // "yes"
  if(group != DT_APP_GROUP_OPTICS) return !dt_app_group_is_neutral(group, s, camera);
  return s->v[DT_APP_SET_LENS] != dt_app_setting_default(DT_APP_SET_LENS, camera)
         || s->v[DT_APP_SET_FRINGES] != dt_app_setting_default(DT_APP_SET_FRINGES, camera);
}

static double _temperature(const double kelvin,
                           const dt_app_camera_t *from,
                           const dt_app_camera_t *to)
{
  if(from->raw == to->raw) return kelvin;
  // a file that is not raw has its light corrected already, its number says
  // nothing of it: what was changed is copied, in the measure where equal
  // steps look equal
  const double mired = 1e6 / to->shown + 1e6 / kelvin - 1e6 / from->shown;
  const dt_app_setting_info_t *info = dt_app_setting_info(DT_APP_SET_TEMPERATURE);
  if(mired <= 1e6 / info->max) return info->max;
  return CLAMP(round(1e6 / mired / info->step) * info->step, info->min, info->max);
}

void dt_app_copy_onto(const dt_app_settings_t *from,
                      const dt_app_camera_t *from_camera,
                      const guint32 parts,
                      const dt_app_camera_t *to_camera,
                      dt_app_settings_t *to)
{
  for(int i = 0; i < DT_APP_SETTINGS; i++)
  {
    if(!(parts & 1u << dt_app_setting_part(i))) continue;
    if(from->v[i] == dt_app_setting_default(i, from_camera))
      to->v[i] = dt_app_setting_default(i, to_camera);
    else
      to->v[i] = i == DT_APP_SET_TEMPERATURE ? _temperature(from->v[i], from_camera, to_camera)
        : from->v[i];
  }
  for(int c = 0; c < DT_APP_CURVES; c++)
    if(parts & 1u << dt_app_curve_part(c)) to->curve[c] = from->curve[c];
}

/* ---- the names of the steps ---- */

const char *dt_app_moment_label(const dt_app_moment_t *before,
                                const dt_app_moment_t *after)
{
  // it changes what temperature and tint are, and some modules of darktable
  if(before->negative != after->negative) return "Négatif";
  int count = 0, last = 0;
  guint groups = 0;
  gboolean zero = TRUE;
  for(int i = 0; i < DT_APP_SETTINGS; i++)
  {
    if(before->s.v[i] == after->s.v[i]) continue;
    count++;
    last = i;
    groups |= 1u << dt_app_setting_info(i)->group;
    zero &= after->s.v[i] == dt_app_setting_default(i, &after->camera);
  }
  if(memcmp(before->s.curve, after->s.curve, sizeof(before->s.curve)))
  {
    count++;
    last = DT_APP_SETTINGS;
    groups |= 1u << DT_APP_GROUP_CURVE;
    zero = FALSE;
  }

  if(!count)
  {
    if(memcmp(before->off, after->off, sizeof(before->off))) return "Section coupée ou remise";
    if(before->frame != after->frame) return "Cadre";
    if(before->spots != after->spots)
      return before->spots < after->spots ? "Tache corrigée" : "Correction supprimée";
    if(before->retouch != after->retouch) return "Correction modifiée";
    if(before->mask_count != after->mask_count)
      return before->mask_count < after->mask_count ? "Masque ajouté" : "Masque supprimé";
    if(before->masks != after->masks) return "Masque modifié";
    if(before->skin != after->skin) return "Peau";
    return "Réglé dans darktable";
  }
  if(groups & (groups - 1)) return "Plusieurs réglages";
  const dt_app_group_t group = g_bit_nth_lsf(groups, -1);
  if(group == DT_APP_GROUP_CURVE) return "Courbe";
  if(zero) return "Réglage remis à zéro";
  if(group == DT_APP_GROUP_PROFILE)
    return before->s.v[DT_APP_SET_BW] != after->s.v[DT_APP_SET_BW] ? "Noir et blanc" : "Profil";
  gboolean light = TRUE;
  for(int i = 0; i < DT_APP_SETTINGS; i++)
    if(before->s.v[i] != after->s.v[i])
      light &= dt_app_setting_part(i) == DT_APP_PART_WHITE_BALANCE;
  if(light) return "Balance des blancs";
  // eight sliders of the mixer have the same name
  if(count > 1 || group == DT_APP_GROUP_MIXER || group == DT_APP_GROUP_GRADING)
    return dt_app_copy_group_title(group);
  return dt_app_setting_info(last)->label;
}

/* ---- the names of the files ---- */

// the disk of a Mac does not tell a capital from a small letter
static char *_fold(const char *name)
{
  char *folded = g_utf8_casefold(name, -1);
  char *same = g_utf8_normalize(folded, -1, G_NORMALIZE_DEFAULT);
  if(!same) return folded;
  g_free(folded);
  return same;
}

int dt_app_version_number(const char *filename,
                          const char *other,
                          gboolean *picture)
{
  static const char *const beside[] = { ".xmp", ".dtdata" };
  char *name = _fold(filename), *seen = _fold(other);
  *picture = TRUE;
  for(int i = 0; i < G_N_ELEMENTS(beside); i++)
    if(g_str_has_suffix(seen, beside[i]))
    {
      seen[strlen(seen) - strlen(beside[i])] = 0;
      *picture = FALSE;
      break;
    }
  char *end = strrchr(name, '.');
  char *extension = g_strdup(end ? end : "");
  if(end) *end = 0;
  int number = -1;
  const size_t stem = strlen(name);
  if(g_str_has_prefix(seen, name) && seen[stem] == '_' && g_ascii_isdigit(seen[stem + 1]))
  {
    char *after = NULL;
    const guint64 n = g_ascii_strtoull(seen + stem + 1, &after, 10);
    if(!strcmp(after, extension) && n < G_MAXINT) number = n;
  }
  g_free(extension);
  g_free(name);
  g_free(seen);
  return number;
}

typedef struct _xmp_t
{
  char *photo, *mark;
  char **reading; // the text of an element
} _xmp_t;

static char **_field(_xmp_t *xmp,
                     const char *name)
{
  if(!strcmp(name, "xmpMM:DerivedFrom")) return &xmp->photo;
  if(!strcmp(name, "darktable:app_version_of")) return &xmp->mark;
  return NULL;
}

static void _xmp_start(GMarkupParseContext *context,
                       const char *element,
                       const char **names,
                       const char **values,
                       gpointer data,
                       GError **error)
{
  _xmp_t *xmp = data;
  for(int i = 0; names[i]; i++)
  {
    char **field = _field(xmp, names[i]);
    if(field && !*field) *field = g_strdup(values[i]);
  }
  xmp->reading = _field(xmp, element);
}

static void _xmp_text(GMarkupParseContext *context,
                      const char *text,
                      gsize size,
                      gpointer data,
                      GError **error)
{
  _xmp_t *xmp = data;
  if(xmp->reading && !*xmp->reading) *xmp->reading = g_strndup(text, size);
  xmp->reading = NULL;
}

char *dt_app_version_xmp_of(const char *xmp,
                            const gssize size)
{
  const GMarkupParser parser = { .start_element = _xmp_start, .text = _xmp_text };
  _xmp_t found = { 0 };
  GMarkupParseContext *context = g_markup_parse_context_new(&parser, 0, &found, NULL);
  const gboolean read = g_markup_parse_context_parse(context, xmp, size, NULL)
                        && g_markup_parse_context_end_parse(context, NULL);
  g_markup_parse_context_free(context);
  const gboolean ours = read && found.mark && found.mark[0];
  g_free(found.mark);
  if(ours) return found.photo;
  g_free(found.photo);
  return NULL;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
