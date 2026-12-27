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

#include "gui/app/export/export_icc.h"
#include "common/colorspaces.h"
#include "common/file_location.h"

#include <glib/gstdio.h>
#include <lcms2.h>
#include <string.h>

static const dt_colorspaces_color_profile_t *_known(const char *name)
{
  for(const GList *l = darktable.color_profiles->profiles; l; l = g_list_next(l))
  {
    const dt_colorspaces_color_profile_t *p = l->data;
    if(p->type != DT_COLORSPACE_FILE || p->out_pos < 0) continue;
    char *base = g_path_get_basename(p->filename);
    const gboolean same = !strcmp(base, name);
    g_free(base);
    if(same) return p;
  }
  return NULL;
}

const char *dt_app_export_icc_text(const char *name)
{
  const dt_colorspaces_color_profile_t *p = name && name[0] ? _known(name) : NULL;
  return p ? p->name : NULL;
}

const char *dt_app_export_icc_path(const char *name)
{
  const dt_colorspaces_color_profile_t *p = name && name[0] ? _known(name) : NULL;
  return p ? p->filename : NULL;
}

// NULL, and why, if darktable cannot export with it
static cmsHPROFILE _open(const char *data,
                         const gsize size,
                         const char **why)
{
  cmsHPROFILE profile = cmsOpenProfileFromMem(data, size);
  *why = "Ce fichier n’est pas un profil ICC.";
  if(!profile) return NULL;
  if(cmsGetColorSpace(profile) != cmsSigRgbData)
    *why = "Ce profil n’est pas RVB : demande la version RVB à ton labo.";
  else if(!cmsIsIntentSupported(profile, INTENT_PERCEPTUAL, LCMS_USED_AS_OUTPUT)
          && !cmsIsMatrixShaper(profile))
    *why = "Ce profil ne sert pas à la sortie.";
  else
    return profile;
  cmsCloseProfile(profile);
  return NULL;
}

char *dt_app_export_icc_add(const char *path,
                            const char **why)
{
  char *data = NULL;
  gsize size = 0;
  *why = "Le profil n’a pas pu être lu.";
  if(!g_file_get_contents(path, &data, &size, NULL)) return NULL;
  cmsHPROFILE profile = _open(data, size, why);
  char config[PATH_MAX] = { 0 };
  dt_loc_get_user_config_dir(config, sizeof(config));
  char *folder = g_build_filename(config, "color", "out", NULL);
  char *base = g_path_get_basename(path);
  char *dot = strrchr(base, '.');
  if(dot) *dot = '\0';
  char *name = NULL;
  if(profile) g_mkdir_with_parents(folder, 0755);
  for(int number = 0; profile && !name; number++)
  {
    // another profile of the same name stays as it is: photos may use it
    char *tried = number ? g_strdup_printf("%s_%d.icc", base, number) : g_strdup_printf("%s.icc", base);
    char *copy = g_build_filename(folder, tried, NULL);
    char *there = NULL;
    gsize there_size = 0;
    const gboolean exists = g_file_get_contents(copy, &there, &there_size, NULL);
    const gboolean same = exists && there_size == size && !memcmp(there, data, size);
    g_free(there);
    if(same || (!exists && !g_file_test(copy, G_FILE_TEST_EXISTS)))
    {
      if(!same && !g_file_set_contents(copy, data, size, NULL))
      {
        *why = "Le profil n’a pas pu être copié.";
        g_free(copy);
        g_free(tried);
        break;
      }
      name = g_strdup(tried);
      if(!_known(name))
      {
        dt_colorspaces_color_profile_t *p = calloc(1, sizeof(dt_colorspaces_color_profile_t));
        dt_colorspaces_get_profile_name(profile, "fr", "FR", p->name, sizeof(p->name));
        g_strlcpy(p->filename, copy, sizeof(p->filename));
        p->type = DT_COLORSPACE_FILE;
        p->profile = profile;
        profile = NULL;
        p->in_pos = p->category_pos = p->work_pos = -1;
        p->display = p->display2 = TRUE;
        int last = -1;
        for(const GList *l = darktable.color_profiles->profiles; l; l = g_list_next(l))
          last = MAX(last, ((dt_colorspaces_color_profile_t *)l->data)->out_pos);
        p->out_pos = last + 1;
        // at the end: whoever reads the list meanwhile sees it with or without
        darktable.color_profiles->profiles = g_list_append(darktable.color_profiles->profiles, p);
      }
    }
    g_free(copy);
    g_free(tried);
  }
  if(profile) cmsCloseProfile(profile);
  g_free(base);
  g_free(folder);
  g_free(data);
  if(name) *why = NULL;
  return name;
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
