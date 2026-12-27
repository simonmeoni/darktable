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

#include "gui/app/app_internal.h"
#include "control/conf.h"

#include <pango/pangocairo.h>

/* The spec asks for the font of the system. Pango gives it no name that is
   sure to work on a Mac, and when a family or a weight is missing it takes
   another one without a word. So each candidate is loaded and looked at. */

#define SAMPLE "Retouche Exporter"

static PangoFontDescription *_loaded(PangoContext *context,
                                     const char *family,
                                     const int weight)
{
  PangoFontDescription *wanted = pango_font_description_new();
  pango_font_description_set_family(wanted, family);
  pango_font_description_set_weight(wanted, weight);
  pango_font_description_set_size(wanted, 40 * PANGO_SCALE);
  PangoFont *font = pango_context_load_font(context, wanted);
  pango_font_description_free(wanted);
  if(!font) return NULL;
  PangoFontDescription *got = pango_font_describe(font);
  g_object_unref(font);
  return got;
}

static gboolean _is_there(PangoContext *context,
                          const char *family)
{
  PangoFontDescription *got = _loaded(context, family, PANGO_WEIGHT_NORMAL);
  const char *name = got ? pango_font_description_get_family(got) : NULL;
  // the hidden fonts of a Mac, such as San Francisco, have a name with a dot,
  // and not always the one they were asked by
  const gboolean there = name && (!g_ascii_strcasecmp(name, family)
                                  || (family[0] == '.' && name[0] == '.'));
  if(got) pango_font_description_free(got);
  return there;
}

static int _width(PangoContext *context,
                  const char *family,
                  const int weight)
{
  PangoFontDescription *wanted = pango_font_description_new();
  pango_font_description_set_family(wanted, family);
  pango_font_description_set_weight(wanted, weight);
  pango_font_description_set_size(wanted, 40 * PANGO_SCALE);
  PangoLayout *layout = pango_layout_new(context);
  pango_layout_set_font_description(layout, wanted);
  pango_layout_set_text(layout, SAMPLE, -1);
  int width = 0;
  pango_layout_get_size(layout, &width, NULL);
  g_object_unref(layout);
  pango_font_description_free(wanted);
  return width;
}

// the weight to ask for to have bold letters, 0 if there is none
static int _bold(PangoContext *context,
                 const char *family)
{
  static const int weights[] = { PANGO_WEIGHT_SEMIBOLD, PANGO_WEIGHT_BOLD };
  for(int i = 0; i < G_N_ELEMENTS(weights); i++)
  {
    PangoFontDescription *got = _loaded(context, family, weights[i]);
    const gboolean bold = got
      && pango_font_description_get_weight(got) >= PANGO_WEIGHT_SEMIBOLD
      // bold letters are wider: a name alone proves nothing
      && _width(context, family, weights[i]) > _width(context, family, PANGO_WEIGHT_NORMAL);
    if(got) pango_font_description_free(got);
    if(bold) return weights[i];
  }
  return 0;
}

gchar *dt_app_font_css(void)
{
#ifdef __APPLE__
  const char *list = ".AppleSystemUIFont,.SF NS,SF Pro Text,Helvetica Neue,Helvetica,Arial";
#else
  // the desktop has its own
  const char *list = "";
#endif
  // for the tests
  if(dt_conf_key_exists("app/fonts")) list = dt_conf_get_string_const("app/fonts");

  PangoContext *context = pango_font_map_create_context(pango_cairo_font_map_get_default());
  gchar **families = g_strsplit(list, ",", -1);
  gchar *css = NULL;
  for(int i = 0; families[i] && !css; i++)
  {
    const int bold = _is_there(context, families[i]) ? _bold(context, families[i]) : 0;
    dt_print(DT_DEBUG_CONTROL, "[app] font '%s': %s", families[i],
             bold ? "taken" : "not here, or not in bold");
    if(bold)
      css = g_strdup_printf
        // as precise as the rules of darktable.css it comes after
        ("window, window *, popover, popover *, tooltip, tooltip *, menu, menu *, #app *"
         " { font-family: \"%s\"; }"
         "#app .dt_monospace { font-family: monospace; }"
         "#app .app-title, #app .app-section-title, #app .app-primary *, #app .app-sheet-title"
         " { font-weight: %d; }", families[i], bold);
  }
  g_strfreev(families);
  g_object_unref(context);
  return css ? css : g_strdup("");
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
