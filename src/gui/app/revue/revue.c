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

#include "control/control.h"
#include "control/signal.h"
#include "develop/develop.h"
#include "develop/pixelpipe_hb.h"
#include "gui/app/app_commands.h"
#include "gui/app/app_probe.h"
#include "gui/app/app_shell.h"
#include "gui/app/reglages/negatif_modules.h"
#include "gui/app/retouche/retouche.h"
#include "gui/app/revue/revue_batch.h"
#include "gui/app/revue/revue_peau.h"
#include "gui/app/revue/revue_proposals.h"
#include "gui/app/revue/revue_series.h"
#include "gui/app/revue/revue_sheet.h"
#include "gui/app/revue/revue_work.h"

/* the search for defects, below the brush: what it proposes is only drawn on
   the photo until the person asks for the corrections. It has no icon, it is a
   section of the Retouche panel. */

#define SMALLEST_MAX 5
#define NEAR 9.0f
// a photo that changes all the time while sources are looked for
#define TRIES 5
// under it, a defect is to be verified first
#define SURE 0.6f

static struct
{
  GtkWidget *section, *body;
  GtkWidget *kinds, *search, *results, *scan, *lights, *shapes[DT_APP_SHAPES], *smallest, *sensitivity;
  GtkWidget *summary, *passes, *correct, *review, *planche;
  GtkWidget *series, *series_note;

  dt_imgid_t imgid;
  dt_app_search_kind_t kind;
  dt_app_proposals_t *proposals;
  GHashTable *others; // imgid -> proposals: of the photos seen since the start
  dt_app_picture_t *picture;
  dt_app_work_t *work;
  gboolean searching;
  // what the contact sheet shows, and what it would add
  dt_app_patches_t *patches;
  dt_app_correction_t *found;
  int found_count;
  dt_hash_t stamp;
  GArray *waiting; // int: accepted in the review while others are computed
  dt_hash_t corrections;
  guint soon;
  gboolean hidden;
  gboolean turned; // as in the proposals, when the search began

  // the review: where each one is, and what was done
  gboolean reviewing;
  int *walk, at, count;
  char *said; // of each, the last word: 0, _ACCEPTED or _REFUSED
  dt_dev_zoom_t zoom;
  int closeup;
  float zoom_x, zoom_y, zoom_scale;
} _v = { .imgid = NO_IMGID };

static void _sync(void);
enum { _ACCEPTED = 1, _REFUSED };

static void _review_end(const gboolean told);

/* ---- what is proposed ---- */

static dt_app_filter_t _filter(void)
{
  const int light = dt_app_choice_get(_v.lights);
  dt_app_filter_t f = { .sensitivity = dt_app_slider_get(_v.sensitivity) / 100.0,
                        .light = light != 1, .dark = light != 0,
                        .smallest = dt_app_slider_get(_v.smallest) };
  for(int i = 0; i < DT_APP_SHAPES; i++)
    f.shapes[i] = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(_v.shapes[i]));
  return f;
}

// look: at the corrections of the photo too, that may be others
static void _update(const gboolean look)
{
  if(_v.proposals)
  {
    const dt_app_filter_t f = _filter();
    if(look)
    {
      GList *corrections = dt_app_corrections_list();
      dt_app_proposals_cover(_v.proposals, corrections);
      dt_app_corrections_free(corrections);
    }
    dt_app_proposals_update(_v.proposals, &f, NULL);
  }
  _sync();
}

static dt_hash_t _corrections_hash(void)
{
  dt_hash_t hash = DT_INITHASH;
  GList *corrections = dt_app_corrections_list();
  for(const GList *l = corrections; l; l = g_list_next(l))
  {
    const dt_app_correction_t *c = l->data;
    const float values[] = { c->id, c->radius, c->soft };
    hash = dt_hash(hash, values, sizeof(values));
    hash = dt_hash(hash, c->points, sizeof(float) * 2 * c->count);
  }
  dt_app_corrections_free(corrections);
  return hash;
}

static void _forget(void)
{
  if(_v.reviewing) _review_end(FALSE);
  // it draws from the picture
  if(_v.patches && !g_strcmp0(dt_app_sheet_current(), "planche")) dt_app_sheet_close();
  dt_app_proposals_free(_v.proposals);
  _v.proposals = NULL;
  dt_app_picture_free(_v.picture);
  _v.picture = NULL;
  g_array_set_size(_v.waiting, 0);
}

// the photo goes, what was found and refused on it stays. Not its picture: that
// one is large, and is read again when a correction needs it
static void _put_aside(void)
{
  if(_v.reviewing) _review_end(FALSE);
  if(_v.proposals && dt_is_valid_imgid(_v.imgid))
    g_hash_table_insert(_v.others, GINT_TO_POINTER(_v.imgid), g_steal_pointer(&_v.proposals));
  _forget();
}

static void _take_back(void)
{
  _v.proposals = g_hash_table_lookup(_v.others, GINT_TO_POINTER(_v.imgid));
  if(!_v.proposals) return;
  g_hash_table_steal(_v.others, GINT_TO_POINTER(_v.imgid));
  _v.kind = _v.proposals->kind;
  _v.picture = dt_app_picture_empty(_v.kind);
}

/* ---- the search ---- */

static void _search(gpointer data);

static void _complain(const dt_app_search_end_t end,
                      dt_app_action_t again)
{
  if(end == DT_APP_SEARCH_STOPPED)
    dt_app_toast("Recherche arrêtée");
  else
    dt_app_error(end == DT_APP_SEARCH_UNREADABLE ? "L’original est introuvable ou illisible."
                                                 : "Pas assez de mémoire pour cette photo.",
                 NULL, again, NULL);
}

static void _searched(dt_app_work_t *w)
{
  _v.work = NULL;
  _v.searching = FALSE;
  if(w->end == DT_APP_SEARCH_DONE)
  {
    _forget();
    const dt_image_t *image = &darktable.develop->image_storage;
    _v.proposals = dt_app_proposals_new(w->found, w->order.kind, dt_app_picture_is_negative(w->picture),
                                        image->width, image->height);
    _v.proposals->turned = _v.turned;
    _v.picture = w->picture;
    w->found = NULL;
    w->picture = NULL;
    _v.hidden = FALSE;
  }
  else
    _complain(w->end, _search);
  _update(TRUE);
}

static void _search(gpointer data)
{
  if(_v.work || !dt_is_valid_imgid(_v.imgid) || dt_app_photo() != _v.imgid) return;
  _forget();
  _v.searching = TRUE;
  _v.turned = dt_app_negative_is_on(darktable.develop);
  _v.work = dt_app_work_search(_v.imgid, _v.kind, _searched);
  _update(FALSE);
}

/* ---- the corrections ---- */

static void _correct(const dt_app_correction_t *list,
                     const int count,
                     const int tries);

static void _say_added(const int count,
                       const int lost)
{
  int passes = 0;
  const int all = dt_app_corrections_count(&passes);
  GString *text = g_string_new(NULL);
  g_string_printf(text, count > 1 ? "%d taches corrigées" : "%d tache corrigée", count);
  if(passes > 1) g_string_append_printf(text, " : %d taches, %d passes", all, passes);
  if(lost)
    g_string_append_printf(text, lost > 1 ? ". %d n’ont rien de propre autour à copier : à faire à la main"
                                          : ". %d n’a rien de propre autour à copier : à faire à la main", lost);
  dt_app_toast(text->str);
  g_string_free(text, TRUE);
}

static void _next_waiting(void)
{
  if(_v.work || !_v.waiting->len || !_v.proposals) return;
  dt_app_correction_t *list = g_new(dt_app_correction_t, _v.waiting->len);
  int n = 0;
  for(guint i = 0; i < _v.waiting->len; i++)
  {
    const int index = g_array_index(_v.waiting, int, i);
    if(!_v.proposals->list[index].done) list[n++] = dt_app_proposal_correction(_v.proposals, index);
  }
  g_array_set_size(_v.waiting, 0);
  if(n) _correct(list, n, 0);
  g_free(list);
}

static void _sources_found(dt_app_work_t *w)
{
  _v.work = NULL;
  _v.picture = w->picture;
  w->picture = NULL;
  const int tries = GPOINTER_TO_INT(w->data);
  if(w->end != DT_APP_SEARCH_DONE)
  {
    g_array_set_size(_v.waiting, 0);
    if(w->end == DT_APP_SEARCH_STOPPED)
      dt_app_toast("Correction arrêtée : rien n’a changé");
    else
      _complain(w->end, NULL);
  }
  else if(w->stamp != dt_app_work_stamp())
  {
    // the photo moved or was corrected since: a source could now be on a defect
    if(tries < TRIES)
      _correct(w->corrections, w->count, tries + 1);
    else
      dt_app_error("La photo change sans cesse : rien n’a été corrigé.", NULL, NULL, NULL);
  }
  else
  {
    dt_app_correction_t *list = g_new(dt_app_correction_t, w->count);
    int n = 0;
    for(int i = 0; i < w->count; i++)
      if(w->corrections[i].found) list[n++] = w->corrections[i];
    const int added = n ? dt_app_corrections_add(list, n, NULL) : 0;
    g_free(list);
    _v.corrections = _corrections_hash();
    if(!_v.reviewing || added < w->count) _say_added(added, w->count - added);
    dt_app_refresh();
  }
  _update(TRUE);
  _next_waiting();
}

static void _correct(const dt_app_correction_t *list,
                     const int count,
                     const int tries)
{
  dt_app_picture_t *picture = _v.picture;
  _v.picture = NULL;
  _v.work = dt_app_work_sources(_v.imgid, picture, list, count, "Choix des sources…", _sources_found);
  _v.work->data = GINT_TO_POINTER(tries);
  _sync();
}

static void _correct_clicked(gpointer data)
{
  const dt_app_proposals_t *p = _v.proposals;
  if(_v.work || !p || p->shown <= p->refused) return;
  if(_v.reviewing) _review_end(FALSE);
  for(int i = 0; i < p->count; i++)
    if(p->list[i].shown && !p->list[i].refused) g_array_append_val(_v.waiting, i);
  _next_waiting();
}

static void _refuse(const int index,
                    const gboolean refused)
{
  _v.proposals->list[index].refused = refused;
  dt_app_toast(refused ? "Tache refusée" : "Tache reprise");
  _update(FALSE);
}

/* ---- the contact sheet ---- */

static void _planche_kept(const dt_app_pair_t *list,
                          const int count)
{
  dt_app_correction_t *kept = g_new(dt_app_correction_t, count);
  int n = 0;
  for(int i = 0; i < count; i++)
  {
    // its patch tells which: the pairs were sorted
    const int k = list[i].patch - _v.patches->list;
    _v.proposals->list[list[i].index].refused = list[i].refused;
    if(!list[i].refused) kept[n++] = _v.found[k];
  }
  if(_v.stamp == dt_app_work_stamp())
  {
    const int added = n ? dt_app_corrections_add(kept, n, NULL) : 0;
    _v.corrections = _corrections_hash();
    _say_added(added, n - added);
    dt_app_refresh();
  }
  else if(n && !_v.work)
    _correct(kept, n, 1);
  g_free(kept);
}

static void _planche_closed(void)
{
  dt_app_patches_free(_v.patches);
  _v.patches = NULL;
  for(int i = 0; i < _v.found_count; i++) g_free(_v.found[i].points);
  g_free(_v.found);
  _v.found = NULL;
  _v.found_count = 0;
  _update(TRUE);
}

static gchar *_planche_label(const dt_app_pair_t *list,
                             const int count)
{
  int kept = 0;
  for(int i = 0; i < count; i++) kept += !list[i].refused;
  return kept ? g_strdup_printf("Garder %d correction%s", kept, kept > 1 ? "s" : "") : NULL;
}

static void _planche_ready(dt_app_work_t *w)
{
  int *indexes = w->data;
  _v.work = NULL;
  _v.picture = w->picture;
  w->picture = NULL;
  if(w->end != DT_APP_SEARCH_DONE)
  {
    if(w->end != DT_APP_SEARCH_STOPPED) _complain(w->end, NULL);
    _sync();
    return;
  }
  dt_app_pairs_t pairs = { .title = "Planche de contrôle", .sure = "Sûre", .keep = _planche_label,
                           .kept = _planche_kept, .closed = _planche_closed };
  pairs.list = g_new0(dt_app_pair_t, MAX(1, w->count));
  for(int i = 0; i < w->count; i++)
  {
    if(!w->corrections[i].found) continue;
    const dt_app_proposal_t *one = _v.proposals->list + indexes[i];
    pairs.list[pairs.count++] = (dt_app_pair_t){
      .picture = _v.picture, .patch = w->patches->list + i, .index = indexes[i], .score = one->defect->score,
      .unsure = one->defect->score < SURE || w->corrections[i].doubt, .refused = one->refused };
  }
  _v.patches = w->patches;
  w->patches = NULL;
  _v.found = w->corrections;
  _v.found_count = w->count;
  w->corrections = NULL;
  w->count = 0;
  _v.stamp = w->stamp;
  dt_app_pairs_open(&pairs);
  _sync();
}

static void _planche_clicked(gpointer data)
{
  const dt_app_proposals_t *p = _v.proposals;
  if(_v.work || !p || !p->shown) return;
  if(_v.reviewing) _review_end(FALSE);
  dt_app_correction_t *list = g_new(dt_app_correction_t, p->shown);
  int *indexes = g_new(int, p->shown), n = 0;
  for(int i = 0; i < p->count; i++)
    if(p->list[i].shown)
    {
      list[n] = dt_app_proposal_correction(p, i);
      indexes[n++] = i;
    }
  dt_app_picture_t *picture = _v.picture;
  _v.picture = NULL;
  _v.work = dt_app_work_sources(_v.imgid, picture, list, n, "Préparation de la planche…", _planche_ready);
  _v.work->data = indexes;
  _v.work->free_data = g_free;
  g_free(list);
  _sync();
}

/* ---- the series ---- */

// as they are now: it may have been moved since. To free with their points
static dt_app_correction_t *_dust(int *count)
{
  *count = 0;
  const dt_app_proposals_t *p = _v.proposals;
  if(!p || p->kind != DT_APP_SEARCH_SENSOR) return NULL;
  GList *corrections = dt_app_corrections_list();
  GHashTable *taken = g_hash_table_new(NULL, NULL);
  dt_app_correction_t *dust = g_new(dt_app_correction_t, p->count + 1);
  for(int i = 0; i < p->count; i++)
  {
    const dt_app_correction_t *c =
      p->list[i].done ? dt_app_proposal_covered(p, i, corrections) : NULL;
    if(!c || c->disabled || c->tool == DT_APP_OTHER || !g_hash_table_add(taken, GINT_TO_POINTER(c->id)))
      continue;
    dust[*count] = *c;
    dust[*count].points = g_new(float, 2 * c->count);
    memcpy(dust[*count].points, c->points, sizeof(float) * 2 * c->count);
    dust[*count].auto_source = TRUE;
    dust[(*count)++].found = FALSE;
  }
  g_hash_table_destroy(taken);
  dt_app_corrections_free(corrections);
  return dust;
}

static void _series_clicked(gpointer data)
{
  if(dt_app_batch_running())
  {
    dt_app_toast("Une série est déjà en cours");
    return;
  }
  int count = 0;
  dt_app_correction_t *dust = _dust(&count);
  if(count)
    dt_app_series_open(_v.imgid, dust, count);
  else
    g_free(dust);
}

/* ---- the review ---- */

static void _go_to(const int index)
{
  dt_develop_t *dev = darktable.develop;
  dt_dev_viewport_t *port = &dev->full;
  const dt_app_defect_t *d = _v.proposals->list[index].defect;
  int w = 0, h = 0;
  if(!port->pipe || !dt_dev_get_processed_size(port, &w, &h) || w < 1 || h < 1) return;
  const int middle = d->count / 2;
  float at[2] = { d->points[2 * middle] * port->pipe->iwidth, d->points[2 * middle + 1] * port->pipe->iheight };
  dt_dev_distort_transform_plus(dev, port->pipe, 0, DT_DEV_TRANSFORM_DIR_ALL_GEOMETRY, at, 1);
  // a few pixels wide: twice larger
  const int closeup = d->cover * MIN(_v.proposals->width, _v.proposals->height) < 8.0f ? 1 : 0;
  if(port->zoom != DT_ZOOM_1 || port->closeup != closeup)
    dt_dev_zoom_move(port, DT_ZOOM_1, 0.0f, closeup, -1, -1, FALSE);
  dt_dev_zoom_move(port, DT_ZOOM_POSITION, 0.0f, 0, at[0] / w - 0.5f, at[1] / h - 0.5f, TRUE);
  dt_app_refresh();
}

// the correction made of the one that is reviewed: V, / and Suppr are for it
static dt_mask_id_t _made(const int index)
{
  if(!_v.proposals->list[index].done) return NO_MASKID;
  GList *corrections = dt_app_corrections_list();
  const dt_app_correction_t *c = dt_app_proposal_covered(_v.proposals, index, corrections);
  const dt_mask_id_t id = c ? c->id : NO_MASKID;
  dt_app_corrections_free(corrections);
  return id;
}

static void _review_show(void)
{
  const int index = _v.walk[_v.at];
  _go_to(index);
  dt_app_retouche_select(_made(index));
  gchar *text = g_strdup_printf("%d / %d · Entrée corrige, Retour arrière refuse, N passe", _v.at + 1, _v.count);
  dt_app_toast(text);
  g_free(text);
  _sync();
}

static void _review_end(const gboolean told)
{
  _v.reviewing = FALSE;
  int accepted = 0, refused = 0;
  for(int i = 0; i < _v.count; i++)
  {
    accepted += _v.said[i] == _ACCEPTED;
    refused += _v.said[i] == _REFUSED;
  }
  g_free(_v.walk);
  _v.walk = NULL;
  g_free(_v.said);
  _v.said = NULL;
  dt_dev_viewport_t *port = &darktable.develop->full;
  if(dt_app_view() == DT_APP_PHOTO && dt_app_photo() == _v.imgid)
  {
    dt_app_retouche_select(NO_MASKID);
    dt_dev_zoom_move(port, _v.zoom, _v.zoom_scale, _v.closeup, -1, -1, FALSE);
    if(_v.zoom != DT_ZOOM_FIT) dt_dev_zoom_move(port, DT_ZOOM_POSITION, 0.0f, 0, _v.zoom_x, _v.zoom_y, TRUE);
    dt_app_refresh();
  }
  if(!told) return;
  gchar *text = g_strdup_printf("Revue terminée : %d corrigée%s, %d refusée%s", accepted,
                                accepted > 1 ? "s" : "", refused, refused > 1 ? "s" : "");
  dt_app_toast(text);
  g_free(text);
}

static void _review_step(const int step)
{
  const int at = _v.at + step;
  if(at < 0) return;
  if(at >= _v.count)
  {
    _review_end(TRUE);
    _sync();
    return;
  }
  _v.at = at;
  _review_show();
}

static gboolean _review_next(void)
{
  if(_v.reviewing)
  {
    _review_step(1);
    return TRUE;
  }
  if(!_v.proposals || !_v.proposals->shown)
  {
    dt_app_toast("Rien à revoir : lance « Chercher les défauts » d’abord");
    return TRUE;
  }
  dt_app_release_focus();
  dt_dev_viewport_t *port = &darktable.develop->full;
  dt_dev_get_viewport_params(port, &_v.zoom, &_v.closeup, &_v.zoom_x, &_v.zoom_y);
  _v.zoom_scale = port->zoom_scale;
  _v.walk = dt_app_proposals_walk(_v.proposals, &_v.count);
  _v.said = g_new0(char, _v.count + 1);
  _v.at = 0;
  _v.reviewing = TRUE;
  _v.hidden = FALSE;
  dt_app_section_set_open(_v.section, TRUE);
  _review_show();
  return TRUE;
}

static gboolean _review_before(void)
{
  if(!_v.reviewing) return FALSE;
  _review_step(-1);
  return TRUE;
}

static gboolean _is_waiting(const int index)
{
  for(guint i = 0; i < _v.waiting->len; i++)
    if(g_array_index(_v.waiting, int, i) == index) return TRUE;
  return FALSE;
}

static gboolean _review_accept(void)
{
  if(!_v.reviewing) return FALSE;
  const int index = _v.walk[_v.at];
  if(!_v.proposals->list[index].done && !_is_waiting(index))
  {
    _v.proposals->list[index].refused = FALSE;
    g_array_append_val(_v.waiting, index);
    _v.said[_v.at] = _ACCEPTED;
    _next_waiting();
  }
  _review_step(1);
  return TRUE;
}

static gboolean _review_refuse(void)
{
  if(!_v.reviewing) return FALSE;
  const int index = _v.walk[_v.at];
  const dt_mask_id_t made = _made(index);
  if(dt_is_valid_maskid(made)) dt_app_corrections_remove(&made, 1);
  for(guint i = 0; i < _v.waiting->len; i++)
    if(g_array_index(_v.waiting, int, i) == index) g_array_remove_index(_v.waiting, i--);
  _v.said[_v.at] = _REFUSED;
  _v.proposals->list[index].refused = TRUE;
  _update(TRUE);
  _review_step(1);
  return TRUE;
}

static void _review_clicked(gpointer data)
{
  if(!_v.reviewing) _review_next();
}

/* ---- on the photo ---- */

// the places of those shown, in the view; to free. index tells which they are
static float *_on_view(int **index,
                       int *number)
{
  const dt_app_proposals_t *p = _v.proposals;
  size_t size = 0;
  int n = 0;
  for(int i = 0; i < p->count; i++)
    if(p->list[i].shown)
    {
      size += p->list[i].defect->count;
      n++;
    }
  float *at = g_new(float, 2 * size + 2), *to = at;
  *index = g_new(int, n + 1);
  *number = n;
  n = 0;
  for(int i = 0; i < p->count; i++)
    if(p->list[i].shown)
    {
      const dt_app_defect_t *d = p->list[i].defect;
      memcpy(to, d->points, sizeof(float) * 2 * d->count);
      to += 2 * d->count;
      (*index)[n++] = i;
    }
  if(size && dt_app_photo_to_view(at, size)) return at;
  g_free(at);
  g_free(*index);
  *index = NULL;
  return NULL;
}

static float _view_scale(void)
{
  return dt_app_length_to_view(0.5f, 0.5f, 1.0f);
}

static float _ring(const dt_app_defect_t *d,
                   const float scale)
{
  return MAX(5.0f, d->cover * scale + 3.0f);
}

// a click in the frame, as _draw() makes it, is for it. Where frames lie over
// each other, for the line that is nearest
static int _under(const dt_app_pointer_t *p)
{
  if(!p || !_v.proposals || _v.hidden || !_v.proposals->shown) return -1;
  int *index, n, best = -1;
  float *at = _on_view(&index, &n);
  if(!at) return -1;
  const float scale = _view_scale();
  float nearest = FLT_MAX;
  const float *q = at;
  for(int i = 0; i < n; i++)
  {
    const dt_app_defect_t *d = _v.proposals->list[index[i]].defect;
    const float reach = MAX(NEAR, _ring(d, scale));
    float x0 = q[0], y0 = q[1], x1 = x0, y1 = y0, far = FLT_MAX;
    for(int k = 0; k < d->count; k++, q += 2)
    {
      x0 = MIN(x0, q[0]);
      x1 = MAX(x1, q[0]);
      y0 = MIN(y0, q[1]);
      y1 = MAX(y1, q[1]);
      float x = q[0] - p->x, y = q[1] - p->y;
      if(k)
      {
        const float dx = q[-2] - q[0], dy = q[-1] - q[1];
        const float size = dx * dx + dy * dy;
        const float t = size > 0.0f ? CLAMP(-(x * dx + y * dy) / size, 0.0f, 1.0f) : 0.0f;
        x += t * dx;
        y += t * dy;
      }
      far = MIN(far, hypotf(x, y));
    }
    const float out = hypotf(p->x - CLAMP(p->x, x0, x1), p->y - CLAMP(p->y, y0, y1));
    if(out <= reach && far < nearest)
    {
      nearest = far;
      best = index[i];
    }
  }
  g_free(at);
  g_free(index);
  return best;
}

static gboolean _pressed(const dt_app_pointer_t *p)
{
  if(p->button != GDK_BUTTON_PRIMARY || p->shift || p->alt || p->command) return FALSE;
  const int index = _under(p);
  if(index < 0) return FALSE;
  _refuse(index, !_v.proposals->list[index].refused);
  return TRUE;
}

static const char *_cursor(const dt_app_pointer_t *p)
{
  return _under(p) >= 0 ? "pointer" : NULL;
}

static gboolean _key(const guint keyval,
                     const dt_app_key_state_t state,
                     const dt_app_pointer_t *p)
{
  if(state != DT_APP_KEY_PRESSED) return FALSE;
  // the marks of the panel are hidden with these
  if(keyval == GDK_KEY_h)
  {
    _v.hidden = !_v.hidden;
    dt_app_canvas_redraw();
    return FALSE;
  }
  if(!_v.reviewing) return FALSE;
  switch(keyval)
  {
    case GDK_KEY_Return:
    case GDK_KEY_KP_Enter: return _review_accept();
    case GDK_KEY_BackSpace:
    case GDK_KEY_Delete: return _review_refuse();
    case GDK_KEY_Escape:
      _review_end(TRUE);
      _sync();
      return TRUE;
    default: return FALSE;
  }
}

static void _white_on_black(cairo_t *cr,
                            const double width,
                            const double alpha)
{
  cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.55 * alpha);
  cairo_set_line_width(cr, width + 1.6);
  cairo_stroke_preserve(cr);
  cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, alpha);
  cairo_set_line_width(cr, width);
  cairo_stroke(cr);
}

static void _draw(cairo_t *cr,
                  const int width,
                  const int height,
                  const dt_app_pointer_t *p)
{
  if(!_v.proposals || _v.hidden || !_v.proposals->shown) return;
  int *index, n;
  float *at = _on_view(&index, &n);
  if(!at) return;
  const float scale = _view_scale();
  const int current = _v.reviewing ? _v.walk[_v.at] : -1;
  const double edge = _v.reviewing ? 2.4 : 1.2;
  // the refused ones pale, the current one thicker
  for(int part = 0; part < 3; part++)
  {
    cairo_new_path(cr);
    const float *q = at;
    for(int i = 0; i < n; i++)
    {
      const dt_app_proposal_t *one = _v.proposals->list + index[i];
      const dt_app_defect_t *d = one->defect;
      float x0 = q[0], y0 = q[1], x1 = x0, y1 = y0;
      for(int k = 0; k < d->count; k++, q += 2)
      {
        x0 = MIN(x0, q[0]);
        x1 = MAX(x1, q[0]);
        y0 = MIN(y0, q[1]);
        y1 = MAX(y1, q[1]);
      }
      if((index[i] == current ? 2 : one->refused ? 0 : 1) != part) continue;
      const float r = _ring(d, scale);
      if(x1 + r < 0.0f || y1 + r < 0.0f || x0 - r > width || y0 - r > height) continue;
      // around a line, its box: nothing is drawn over what is to be judged
      cairo_new_sub_path(cr);
      cairo_arc(cr, x1, y0, r, -G_PI_2, 0.0);
      cairo_arc(cr, x1, y1, r, 0.0, G_PI_2);
      cairo_arc(cr, x0, y1, r, G_PI_2, G_PI);
      cairo_arc(cr, x0, y0, r, G_PI, 1.5 * G_PI);
      cairo_close_path(cr);
      if(one->refused)
      {
        cairo_move_to(cr, x0 - 0.7f * r, y1 + 0.7f * r);
        cairo_line_to(cr, x1 + 0.7f * r, y0 - 0.7f * r);
      }
    }
    _white_on_black(cr, part == 2 ? edge : 1.2, part ? 1.0 : 0.45);
  }
  g_free(at);
  g_free(index);
}

/* ---- the section ---- */

static const dt_app_canvas_t _canvas =
{
  .pressed = _pressed,
  .key = _key,
  .draw = _draw,
  .cursor = _cursor,
};

static void _set_visible(GtkWidget *widget,
                         const gboolean visible)
{
  if(gtk_widget_get_visible(widget) != visible) gtk_widget_set_visible(widget, visible);
}

static void _set_text(GtkWidget *label,
                      gchar *text)
{
  gtk_label_set_text(GTK_LABEL(label), text);
  g_free(text);
}

static void _sync(void)
{
  if(!_v.section) return;
  const dt_app_proposals_t *p = _v.proposals;
  if(p && dt_app_tool_is_open("retouche") && dt_app_section_get_open(_v.section))
    dt_app_canvas_push(&_canvas);
  else
    dt_app_canvas_pop(&_canvas);

  gtk_button_set_label(GTK_BUTTON(_v.search), _v.searching ? "Recherche…"
                                              : p ? "Relancer" : "Chercher les poussières");
  gtk_widget_set_sensitive(_v.search, !_v.work);
  gtk_widget_set_sensitive(_v.kinds, !_v.work);
  _set_visible(_v.results, p != NULL);
  if(p)
  {
    static const char *const names[] = { "Points", "Poils", "Rayures" };
    for(int i = 0; i < DT_APP_SHAPES; i++)
    {
      gchar *label = g_strdup_printf("%s (%d)", names[i], p->shapes[i]);
      gtk_button_set_label(GTK_BUTTON(_v.shapes[i]), label);
      g_free(label);
    }
    _set_visible(_v.scan, p->kind == DT_APP_SEARCH_SCAN);
    const int kept = p->shown - p->refused;
    if(p->done && p->shown && !kept)
      _set_text(_v.summary, g_strdup_printf("%d %s, %d %s.", p->done, p->done > 1 ? "corrigées" : "corrigée",
                                            p->shown, p->shown > 1 ? "refusées" : "refusée"));
    else if(p->shown)
      _set_text(_v.summary, g_strdup_printf("%d %s, %d à corriger. Clique une tache pour la refuser.",
                                            p->shown, p->shown > 1 ? "trouvées" : "trouvée", kept));
    else if(p->done)
      _set_text(_v.summary, g_strdup_printf("%d %s, plus rien à cette sensibilité.", p->done,
                                            p->done > 1 ? "corrigées" : "corrigée"));
    else
      _set_text(_v.summary, g_strdup("Rien trouvé. Augmente la sensibilité ou peins à la main."));
    // what the module holds: one more pass of it is a photo slower to compute
    const int all = dt_app_corrections_count(NULL) + kept;
    _set_visible(_v.passes, kept > 0 && all > 300);
    _set_text(_v.passes, g_strdup_printf("%d taches, %d passes", all, (all + 299) / 300));
    gchar *label = g_strdup_printf(kept > 1 ? "Corriger les %d" : "Corriger la tache", kept);
    gtk_button_set_label(GTK_BUTTON(_v.correct), label);
    g_free(label);
    gtk_widget_set_sensitive(_v.correct, kept > 0 && !_v.work);
    gtk_widget_set_sensitive(_v.review, p->shown > 0 && !_v.reviewing);
    gtk_widget_set_sensitive(_v.planche, p->shown > 0 && !_v.work);
  }
  gboolean corrected = FALSE;
  for(int i = 0; p && i < p->count && !corrected; i++) corrected = p->list[i].done;
  const gboolean sensor = _v.kind == DT_APP_SEARCH_SENSOR;
  _set_visible(_v.series, sensor);
  gtk_widget_set_sensitive(_v.series, sensor && corrected && !_v.work);
  _set_visible(_v.series_note, !sensor || !corrected);
  gtk_label_set_text(GTK_LABEL(_v.series_note),
                     sensor ? "Pour une série : corrige d’abord les poussières de cette photo."
                            : "Sur un scan, la poussière change de place à chaque vue : pas de copie sur "
                              "la série.");
  dt_app_canvas_redraw();
}

static gboolean _look_again(gpointer data)
{
  _v.soon = 0;
  if(_v.section && _v.proposals)
  {
    const dt_hash_t now = _corrections_hash();
    const gboolean turned =
      dt_app_proposals_turn(_v.proposals, dt_app_negative_is_on(darktable.develop));
    if(turned && _v.picture && !_v.patches)
    {
      // it knows the colors of the other side: it is read again when needed
      dt_app_picture_free(_v.picture);
      _v.picture = dt_app_picture_empty(_v.kind);
    }
    if(now != _v.corrections || turned)
    {
      _v.corrections = now;
      _update(TRUE);
      return G_SOURCE_REMOVE;
    }
  }
  _sync();
  return G_SOURCE_REMOVE;
}

// once the panel, or the photo, is what it will be
static void _soon(void)
{
  if(!_v.soon) _v.soon = g_idle_add(_look_again, NULL);
}

static void _changed(gpointer instance,
                     gpointer data)
{
  _soon();
}

// told before the next photo takes the zoom of this one
static void _photo_leaves(gpointer instance,
                          gpointer data)
{
  const GSList *active = darktable.view_manager->active_images;
  if(!_v.reviewing || dt_app_view() != DT_APP_PHOTO || !active || GPOINTER_TO_INT(active->data) == _v.imgid)
    return;
  // those whose source is still looked for will not be made
  for(int i = 0; i < _v.count; i++)
    if(_v.said[i] == _ACCEPTED && !_v.proposals->list[_v.walk[i]].done) _v.said[i] = 0;
  _review_end(TRUE);
  dt_dev_snapshot_zoom_pos(&darktable.develop->full);
}

static void _photo_changed(gpointer instance,
                           gpointer data)
{
  const dt_imgid_t imgid = darktable.develop->image_storage.id;
  if(imgid != _v.imgid)
  {
    if(_v.work) dt_app_work_leave(_v.work);
    _v.work = NULL;
    _v.searching = FALSE;
    _put_aside();
    _v.imgid = imgid;
    _v.kind = dt_is_valid_imgid(imgid) ? dt_app_search_kind_for(imgid) : DT_APP_SEARCH_SCAN;
    _take_back();
    if(_v.section) dt_app_choice_set(_v.kinds, _v.kind);
  }
  _soon();
}

static void _kind_chosen(const int index,
                         gpointer data)
{
  _v.kind = index;
  _forget();
  _sync();
}

static void _filter_chosen(const int index,
                           gpointer data)
{
  _update(FALSE);
}

static void _filter_slid(GtkWidget *slider,
                         gpointer data)
{
  _update(FALSE);
}

static GtkWidget *_named(GtkWidget *widget,
                         const char *name)
{
  gtk_widget_set_name(widget, name);
  return widget;
}

static GtkWidget *_slider(const char *name,
                          const char *label,
                          const double min,
                          const double max,
                          const double value,
                          const char *unit)
{
  GtkWidget *slider = _named(dt_app_slider_new(label, min, max, 1, value, 0, FALSE, unit), name);
  dt_app_slider_set(slider, value);
  g_signal_connect(G_OBJECT(slider), "value-changed", G_CALLBACK(_filter_slid), NULL);
  return slider;
}

static GtkWidget *_build(void)
{
  _v.section = _named(dt_app_section_new("retouche/revue", "Chercher les défauts", FALSE), "app-revue");
  _v.body = dt_app_section_body(_v.section);
  dt_gui_add_class(_v.body, "app-revue");

  static const char *const kinds[] = { "Scan de film", "Capteur" };
  _v.kinds = _named(dt_app_segmented_new(kinds, 2, _v.kind, _kind_chosen, NULL), "app-revue-kinds");
  _v.search = _named(dt_app_button_new("Chercher les poussières", _search, NULL), "app-revue-search");

  static const char *const lights[] = { "Claires", "Sombres", "Les deux" };
  _v.lights = _named(dt_app_segmented_new(lights, 3, 2, _filter_chosen, NULL), "app-revue-lights");
  static const char *const shapes[] = { "app-revue-spots", "app-revue-hairs", "app-revue-scratches" };
  GtkWidget *checks = dt_gui_vbox();
  for(int i = 0; i < DT_APP_SHAPES; i++)
  {
    _v.shapes[i] = _named(dt_app_check_new("", TRUE, _filter_chosen, NULL), shapes[i]);
    dt_gui_box_add(checks, _v.shapes[i]);
  }
  _v.smallest = _slider("app-revue-smallest", "Taille minimale", 0, SMALLEST_MAX, 0, "px");
  _v.scan = dt_gui_vbox(_v.lights, checks, _v.smallest);
  dt_gui_add_class(_v.scan, "app-revue-rows");
  _v.sensitivity = _slider("app-revue-sensitivity", "Sensibilité", 10, 90, 50, NULL);

  _v.summary = _named(dt_app_text_new("", DT_APP_TEXT_NORMAL), "app-revue-summary");
  _v.passes = _named(dt_app_text_new("", DT_APP_TEXT_MUTED), "app-revue-passes");
  _v.correct = _named(dt_app_primary_button_new("Corriger", _correct_clicked, NULL), "app-revue-correct");
  _v.review = _named(dt_app_button_new("Revoir une à une", _review_clicked, NULL), "app-revue-review");
  _v.planche = _named(dt_app_button_new("Planche de contrôle", _planche_clicked, NULL), "app-revue-planche");
  _v.results = dt_gui_vbox(_v.scan, _v.sensitivity, _v.summary, _v.passes, _v.correct, _v.review,
                           _v.planche);
  dt_gui_add_class(_v.results, "app-revue-rows");

  GtkWidget *note = dt_app_text_new("Des propositions à vérifier : rien n’est corrigé sans ton accord.",
                                    DT_APP_TEXT_MUTED);
  _v.series = _named(dt_app_button_new("Appliquer à la série…", _series_clicked, NULL), "app-revue-series");
  _v.series_note = _named(dt_app_text_new("", DT_APP_TEXT_MUTED), "app-revue-series-note");
  dt_gui_box_add(_v.body, _v.kinds, _v.search, note, _v.results, _v.series, _v.series_note);
  gtk_widget_show_all(_v.section);
  gtk_widget_set_no_show_all(_v.results, TRUE);
  gtk_widget_set_no_show_all(_v.scan, TRUE);
  gtk_widget_set_no_show_all(_v.passes, TRUE);
  gtk_widget_set_no_show_all(_v.series, TRUE);
  gtk_widget_set_no_show_all(_v.series_note, TRUE);
  g_signal_connect(G_OBJECT(_v.body), "map", G_CALLBACK(_changed), NULL);
  g_signal_connect(G_OBJECT(_v.body), "unmap", G_CALLBACK(_changed), NULL);
  _sync();
  return _v.section;
}

/* ---- for the tests ---- */

static int _skin_found = -2;
static void _skin_spots(const dt_app_revue_spot_t *spots,
                        const int count,
                        const char *message)
{
  _skin_found = message ? -1 : count;
}

/* revue state: what the panel says, as JSON
   revue skin: searches the spots of the skin; revue skin?: how many, -1 none, -2
   not yet
   revue planche: what the contact sheet has
   revue series: the same of the series; revue open <id>: that photo, even with
   a sheet above
   revue stop: as "Arrêter"; revue forget: what was found
   revue list <n>: the first n that are shown: number, u, v, points, light, refused */
static void _probe(const char *argument,
                   GString *answer)
{
  const dt_app_proposals_t *p = _v.proposals;
  if(g_str_has_prefix(argument, "list"))
  {
    const int most = MAX(1, atoi(argument + 4));
    g_string_append_c(answer, '[');
    for(int i = 0, n = 0; p && i < p->count && n < most; i++)
    {
      const dt_app_proposal_t *one = p->list + i;
      if(!one->shown) continue;
      g_string_append_printf(answer, "%s[%d,", n++ ? "," : "", i);
      dt_app_probe_number(answer, one->defect->x);
      g_string_append_c(answer, ',');
      dt_app_probe_number(answer, one->defect->y);
      g_string_append_printf(answer, ",%d,%d,%d]", one->defect->count, one->light, one->refused);
    }
    g_string_append_c(answer, ']');
    return;
  }
  if(!strcmp(argument, "planche"))
  {
    dt_app_pairs_describe(answer);
    return;
  }
  if(g_str_has_prefix(argument, "open "))
  {
    dt_app_open_photo(atoi(argument + 5));
    return;
  }
  if(!strcmp(argument, "skin"))
  {
    _skin_found = -2;
    g_string_append_printf(answer, "%d", dt_app_revue_search_skin(_skin_spots));
    return;
  }
  if(!strcmp(argument, "skin?"))
  {
    g_string_append_printf(answer, "%d", _skin_found);
    return;
  }
  if(!strcmp(argument, "series"))
  {
    dt_app_series_describe(answer);
    return;
  }
  if(!strcmp(argument, "stop"))
  {
    dt_app_batch_stop();
    if(_v.work) dt_app_work_stop(_v.work);
    return;
  }
  if(!strcmp(argument, "forget"))
  {
    if(!_v.work) _forget();
    _sync();
    return;
  }
  g_string_append_printf(answer,
                         "{\"kind\":%d,\"busy\":%d,\"found\":%d,\"all\":%d,\"shown\":%d,\"refused\":%d,"
                         "\"done\":%d,\"shapes\":[%d,%d,%d],\"reviewing\":%d,\"at\":%d,\"count\":%d,"
                         "\"waiting\":%d}",
                         _v.kind, _v.work != NULL, p != NULL, p ? p->count : 0, p ? p->shown : 0,
                         p ? p->refused : 0, p ? p->done : 0, p ? p->shapes[0] : 0, p ? p->shapes[1] : 0,
                         p ? p->shapes[2] : 0, _v.reviewing, _v.at, _v.count, _v.waiting->len);
}

// messages have a place from here on
static void _started(gpointer instance,
                     gpointer old_view,
                     gpointer new_view,
                     gpointer data)
{
  static gboolean told = FALSE;
  if(!told) dt_app_batch_tell_interrupted();
  told = TRUE;
}

void dt_app_revue_register(void)
{
  static const dt_app_key_t keys[] =
  {
    { "retouche/revue-suivante", "n", "Revoir les défauts trouvés, le suivant", "Revue des défauts", _review_next },
    { "retouche/revue-avant", "<Shift>n", "Le défaut d’avant", "Revue des défauts", _review_before },
    { "retouche/revue-corriger", "Return", "Corriger ce défaut", "Revue des défauts", _review_accept },
    { "retouche/revue-refuser", "BackSpace", "Refuser ce défaut", "Revue des défauts", _review_refuse },
    { NULL }
  };
  dt_app_pairs_register();
  dt_app_series_register();
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_VIEWMANAGER_VIEW_CHANGED, _started, NULL);
  _v.waiting = g_array_new(FALSE, FALSE, sizeof(int));
  _v.others = g_hash_table_new_full(NULL, NULL, NULL, (GDestroyNotify)dt_app_proposals_free);
  dt_app_retouche_add_section(_build);
  dt_app_command_register(keys, "retouche");
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_ACTIVE_IMAGES_CHANGE, _photo_leaves, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_IMAGE_CHANGED, _photo_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_INITIALIZE, _photo_changed, NULL);
  DT_CONTROL_SIGNAL_CONNECT(DT_SIGNAL_DEVELOP_HISTORY_CHANGE, _changed, NULL);
  dt_app_probe_connect("revue", _probe);
}

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
