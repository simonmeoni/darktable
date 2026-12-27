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

/* what the search learned: app/essai-poussieres/reglages.json, written by
   regler.py there. Not to be changed by hand. */

typedef struct dt_app_weight_t
{
  double mean, spread, weight;
} dt_app_weight_t;

#define DT_APP_SENSOR_MEASURES 17
#define DT_APP_SENSOR_BIAS (-10.8943)
#define DT_APP_SENSOR_LIMIT 0.15

static const dt_app_weight_t dt_app_sensor_weights[DT_APP_SENSOR_MEASURES] = {
  { 1.88299, 0.30554, 0.8965 }, // contraste_bruit
  { -0.72713, 1.51533, -2.4372 }, // contraste
  { 1.25415, 0.66988, -0.9345 }, // contraste_anneau
  { -1.0864, 0.5552, 0.2585 }, // texture
  { 0.00725, 0.55777, -0.7845 }, // voisin
  { 3.78769, 3.4563, -2.2482 }, // allongement
  { 0.84871, 0.122, 0.9781 }, // remplissage
  { -1.19669, 0.5008, -0.7993 }, // irregularite
  { 0.59496, 6.88802, -0.102 }, // pente
  { 0.69971, 0.73145, 3.059 }, // taille
  { 1.19835, 1.42377, -3.2662 }, // bruit_anneau
  { -3.88341, 1.45664, -0.915 }, // profondeur
  { 0.3494, 0.5547, -1.5527 }, // platitude
  { 0.1036, 0.30474, -1.0139 }, // bord
  { 2.82495, 6.71062, -2.8265 }, // contraste_carre
  { 1.0246, 1.46044, -1.1334 }, // taille_carre
  { 26.29261, 74.04436, -0.6335 }, // allongement_carre
};

#define DT_APP_SCAN_MEASURES 32
#define DT_APP_SCAN_BIAS (-3.6415)
#define DT_APP_SCAN_LIMIT 0.45

static const dt_app_weight_t dt_app_scan_weights[DT_APP_SCAN_MEASURES] = {
  { 2.0527, 0.48882, -0.7266 }, // contraste_grain
  { 3.16477, 0.92444, 1.6486 }, // contraste
  { 3.22061, 1.1224, -0.2655 }, // aire
  { 0.70142, 0.71064, 0.1737 }, // allongement
  { 2.26139, 0.81848, -0.361 }, // diagonale
  { 0.95921, 0.37806, -0.5629 }, // epaisseur
  { 0.93456, 0.10121, 0.0973 }, // remplissage
  { 3.20122, 1.50365, 0.0013 }, // activite_41
  { 5.76071, 1.12184, -0.2144 }, // activite_121
  { 1.32353, 0.31986, 0.8445 }, // finesse
  { 0.34762, 0.05519, 0.5335 }, // nettete
  { 0.17226, 0.20942, -0.9065 }, // pente_fond
  { 0.8547, 0.58189, 0.1184 }, // relief_fond
  { 0.27499, 0.17987, -0.0064 }, // ecart_couleur
  { 0.5201, 0.35103, 2.0652 }, // fond
  { 0.58045, 0.29156, -0.6361 }, // valeur
  { 4.24428, 3.81391, -0.4524 }, // grain
  { 1.68802, 2.12985, -1.2796 }, // grain_relatif
  { 1.24306, 0.31985, -0.0871 }, // oppose
  { 0.30383, 0.16125, 0.0044 }, // oppose_relatif
  { 0.42469, 0.14748, -1.68 }, // voisin_relatif
  { 0.78039, 0.24052, 0.0015 }, // part_haute
  { 0.11977, 0.06603, 0.242 }, // anneau
  { 0.78562, 0.70116, -0.1123 }, // nettete_voisine
  { 0.53838, 0.29785, -0.7636 }, // valeur_min
  { 0.64484, 0.2873, 0.252 }, // valeur_max
  { 1.56735, 0.14723, 0.5001 }, // voisin
  { 1.84899, 0.59214, 0.9061 }, // trait
  { 1.88723, 0.75973, -0.1776 }, // trait_relatif
  { -0.25602, 0.57288, 2.7041 }, // fond_signe
  { -0.11671, 0.63899, -1.8054 }, // valeur_signee
  { 0.83764, 0.19539, 0.0376 }, // depassement
};

// clang-format off
// modelines: These editor modelines have been set for all relevant files by tools/update_modelines.py
// vim: shiftwidth=2 expandtab tabstop=2 cindent
// kate: tab-indents: off; indent-width 2; replace-tabs on; indent-mode cstyle; remove-trailing-spaces modified;
// clang-format on
