# Suivi

États : à faire, en cours, à vérifier, validé, bloqué.

| Lot | État | Attend | Branche | Preuves |
| --- | --- | --- | --- | --- |
| 0. Socle | validé | rien | `app/socle` | [passage 51964415478](https://github.com/simonmeoni/darktable/actions/runs/51964415478), détail ci-dessous |
| 1. Essai poussières | objectifs non atteints, version gardée à la demande de l'utilisateur ; portage en C validé sous Linux | rien | `app/lot-4-revue` | [résultats](essai-poussieres/RESULTATS.md), portage : voir lot 4 |
| 2. Cadre de l'app | validé | rien | `app/lot-2-cadre` | [passage 52010702779](https://github.com/simonmeoni/darktable/actions/runs/52010702779), détail ci-dessous |
| 3. Retouche | validé sous Linux, naturel des corrections à juger | rien | `app/lot-3-retouche` | détail ci-dessous |
| 4. Revue des défauts | validé sous Linux, sensibilité à juger | rien | `app/lot-4-revue` | détail ci-dessous |
| 5. Réglages simples | validé sous Linux, vitesse à mesurer sur Mac | rien | `app/lot-5-reglages` | détail ci-dessous |
| 6. Masques et peau | validé sous Linux, vrai modèle et naturel de la peau à juger | rien | `app/lot-6-masques` | détail ci-dessous |
| 7. Presets Lightroom | validé sous Linux, ressemblance avec Lightroom à juger | rien | `app/lot-7-presets` | détail ci-dessous |
| 8. Albums et export | validé sous Linux, papier et imprimante à juger | rien | `app/lot-8-albums` | détail ci-dessous |
| 9. Import et tri | validé | rien | `app/lot-9-import` | [passage 52083176342](https://github.com/simonmeoni/darktable/actions/runs/52083176342), détail ci-dessous |
| 10. Copier et versions | validé sous Linux | rien | `app/lot-10-versions` | détail ci-dessous |
| 11. Finition | validé sous Linux ; une semaine d'usage réel et le Mac restent à juger | rien | `app/lot-11-finition` | détail ci-dessous |
| 12. Négatif | validé sous Linux, couleurs à juger sur ses propres films | rien | `app/lot-12-negatif` | détail ci-dessous |

## Lot 0, exigences

| Exigence | État | Preuve |
| --- | --- | --- |
| Le DMG se fabrique sur GitHub | validé | [passage 51950215372](https://github.com/simonmeoni/darktable/actions/runs/51950215372) : DMG de 109 Mo. Son étape d'essai a échoué à cause du script, corrigé depuis |
| L'app du DMG démarre sans les bibliothèques de la machine de compilation | validé | [passage 51954731430](https://github.com/simonmeoni/darktable/actions/runs/51954731430), Homebrew retiré : fenêtre affichée après 7,8 s, export réussi, capture regardée. macOS demande l'accès au réseau local à la première ouverture |
| L'app utilise son propre dossier de réglages et son propre cache | validé | test `test_user_dirs` ; un agent neuf a ouvert et exporté une photo à côté d'un faux darktable installé, sans qu'aucun de ses fichiers change. Oubli trouvé par lecture côté Mac, corrigé dans `840c975`. Sur Mac, [passage 51964415478](https://github.com/simonmeoni/darktable/actions/runs/51964415478) : seuls les dossiers `darktable-retouche` sont créés |
| Les tests d'origine passent sur Mac | validé | [passage 51964415478](https://github.com/simonmeoni/darktable/actions/runs/51964415478) : 57 tests unitaires, 0 échec, 1 sauté (`test_colorin_rgb_opencl`, sans carte graphique). Sous Linux aussi, 0 échec |
| Une photo RAW s'affiche et s'exporte | validé | [passage 51964415478](https://github.com/simonmeoni/darktable/actions/runs/51964415478) : un CR2 ouvert et exporté par l'app du DMG, capture regardée, empreinte de l'original identique avant et après |
| Moteur d'image inchangé | validé sous Linux | 9 rendus identiques au pixel près à darktable 5.8.0. Tests d'image d'origine : 189 sur 193 ; les 4 autres échouent pareil avec darktable 5.8.0 sur cette machine (0043, 0120, 0179, 0180) |
| L'app s'ouvre sur le Mac de l'utilisateur | validé | l'utilisateur l'a essayée le 26 décembre 2026 : « ça a l'air de fonctionner » |

## Lot 2, exigences

Tests d'interface : `src/tests/gui/run.py`, 287 contrôles passés sous Linux, 0 échec. Un agent neuf a vérifié le lot et l'a jugé bon à fusionner. Les trois défauts qu'il signalait en priorité sont corrigés dans `a88c40b`.

| Exigence | État | Preuve |
| --- | --- | --- |
| On passe de la grille à la photo comme dans le prototype | validé | `test_lot2_cadre.py`, `test_lot2_defauts.py` : G, D, double-clic, Échap, retour à la même place |
| Cinq zones aux bonnes tailles, panneaux qui s'ouvrent et se replient | validé | `test_lot2_cadre.py` ; tailles relues aussi sur Mac, [passage 52010702779](https://github.com/simonmeoni/darktable/actions/runs/52010702779) |
| Couleurs, tailles et contraste du carnet | validé | test `contrast` : 4,5 au moins pour chaque texte sur chaque fond |
| Police du système, avec le gras, sur Mac | validé | [passage 52010702779](https://github.com/simonmeoni/darktable/actions/runs/52010702779), `polices.txt` et captures regardées |
| Curseur : valeur tapée, double-clic, signe, pas | validé | `test_app_format`, `test_lot2_outils.py` |
| Annuler et rétablir, notes comprises | validé | `test_lot2_defauts.py`. Si l'étape touche une autre photo, le message la nomme |
| Retouche présente et facile à trouver | validé | icône et touche T, panneau ouvert dans la capture Mac. C'est encore le module d'origine, le lot 3 le remplace |
| Mode avancé : l'interface d'origine revient intacte | validé | `test_lot2_cadre.py`, `test_lot2_vide.py` |
| Interface de code pour les outils des lots suivants | validé | `src/gui/app/app_shell.h`, outil de démonstration `essai`, `test_lot2_outils.py` |
| Tests unitaires sur Mac | validé | [passage 52010702779](https://github.com/simonmeoni/darktable/actions/runs/52010702779) : 58 tests, 0 échec, 1 sauté (`test_colorin_rgb_opencl`) |
| Aspect et confort du cadre | à juger par l'utilisateur | premier retour favorable le 26 décembre 2026, sur la version `ab990d4` |

Reste connu :

- Position d'un point : 0,8 px au plus à 100 %, jusqu'à 1,5 px en vue ajustée. À reprendre dans le lot 3.
- Corrigé dans le lot 9 : importer un dossier ignorait ses sous-dossiers, et Cmd A ne faisait rien dans la grille.
- Rétablir peut être perdu si Cmd Z est tapé avant la fin du chargement de la photo.
- Corrigé depuis, sur `app/socle` : plantage au démarrage, dans darktable aussi. Un script Lua dessinait l'interface depuis un autre fil. Après correction, 0 plantage sur 51 premiers lancements et sur 50 démarrages en mode avancé (7 sur 50 juste avant). La touche X ignorée une fois sur deux et deux Cmd Z rapides qui annulaient trois étapes sont corrigés aussi.
- Vu une seule fois sous Linux : plantage pendant le dessin des repères du module Retouche d'origine (`_brush_events_post_expose`, `src/develop/masks/brush.c`), photo ouverte. Le lot 3 dessine ses propres repères ; à garder en tête pour le lot 6 et le mode avancé.
- macOS demande l'accès au réseau local à la première ouverture. Cause non cherchée.

## Lot 3, exigences

Réuni au socle, sous Linux : 75 tests unitaires sans échec, 50 fichiers de tests d'interface, plus de 3900 contrôles, 4 tests d'images sur 4. `lot5_recadrer` a échoué deux fois dans la série, à cause du test : position lue trop tôt et mesure d'angle peu sûre. Les deux points sont corrigés, 51 contrôles sur 51 ; mesuré autrement, l'app tourne de 9,01° pour 9° demandés. Un agent neuf a vérifié la dernière version et la juge fusionnable.

| Exigence | État | Preuve |
| --- | --- | --- |
| Outil présent, facile à trouver, sans rien du module d'origine | validé | `test_lot3_retouche.py`, icône et touche T |
| Une photo retouchée du début à la fin | validé sur photos fabriquées | agent neuf : 40 gestes en deux séances sur 6400 x 4300, ni plantage, ni blocage, ni clic perdu ; tout annuler, tout rétablir et redémarrer redonnent la même photo |
| Clic ou trait, source trouvée seule, correction et source à glisser | validé | `test_lot3_retouche.py`, `test_lot3_gestes.py` |
| Taille, contour, opacité, réglables après coup | validé | `test_lot3_retouche.py`, `test_lot3_suite.py` |
| Une poussière est enlevée en entier ou laissée en entier, sans tache grise | validé, sauf cas rares ci-dessous | `test_lot3_proches.py`, `test_lot3_bords.py`, `test_lot3_voisines.py` ; agent neuf : 432 paires proches, 10 niveaux sur 255 au plus après les clics, 8 premiers clics qui entament la voisine, aucun second clic perdu |
| Bord, cheveu ou poussière pâle à côté | validé, sauf cas rares ci-dessous | `test_lot3_bords.py` |
| Correction à l'endroit du clic, même recadrée, tournée et corrigée de l'objectif | validé | `test_lot3_positions.py`, `test_lot3_places.py` |
| Scans TIFF 8, 16 et 32 bits, gris ou avec couche alpha | validé sur TIFF fabriqués | `test_lot3_scan.py` |
| `V` sans cette correction, `O` l'original, seuil, balayage à l'espace | validé | `test_lot3_retouche.py` |
| Plus de 300 corrections : une deuxième passe, sans rien couper | validé | `test_lot3_retouche.py`, 312 taches en 2 passes |
| L'export est ce que montre l'écran | validé | `test_lot3_suite.py` ; agent neuf : 0,5 niveau d'écart au plus à 100 %, et sans retouche, mêmes pixels que darktable 5.8.0 |
| Une correction supprimée ne revient pas | validé | vu une fois, cause trouvée : `.xmp` écrit trop tôt à la fermeture. Déjà corrigé dans le socle (`3f8dcb7`) : 7 retours sur 8 sans, 0 sur 8 avec, fermeture allongée |
| Dessin de l'outil proche de Lightroom, corrections invisibles | à juger par l'utilisateur | |
| Vrais scans, Mac, OpenCL | non vérifié | ni scan réel, ni Mac, ni carte graphique ici |

Limites connues :

- Une poussière blanche qui touche une noire : dans les cas difficiles, 7 seconds clics perdus sur 108 en vue ajustée, 6 à 100 %. Un autre clic l'enlève en général.
- Avec un petit pinceau, le premier clic laisse parfois une lueur à côté de la voisine, environ 8 fois sur 108. Le second clic l'enlève.
- Un cheveu collé à deux poussières peut garder un petit point noir, 1 cas sur 8 en vue ajustée, aucun à 100 %.
- Damier régulier : un reste de poussière dans 2 paires sur 8 à 100 %.
- Feuillage fabriqué très contrasté : points noirs ou flou sur 7 poussières sur 32 environ. À regarder sur de vrais scans.
- Une poussière bien plus grande que le pinceau laisse une trace.
- Les points pâles pris sous le cercle partent avec le clic.

## Lot 4, exigences

Réuni au socle, sous Linux : 86 tests unitaires sans échec (3 sautés), 70 fichiers d'interface sur 72 dans la série, 4810 contrôles, 4 tests d'images sur 4. Les deux autres ont été repris à part : `lot5_recadrer` lisait la place de la photo trop tôt sur une machine chargée, corrigé dans le test, 51 contrôles sur 51 deux fois ; `lot4_raws` attend un RAW poussiéreux qui n'était pas fourni, 6 contrôles sur 6 avec. Un agent neuf a vérifié le lot et le juge fusionnable. Les corrections faites après son passage ont été relues par le pilote et passées dans la série.

| Exigence | État | Preuve |
| --- | --- | --- |
| Détecteur de `essai-poussieres/` porté en C, sans changer sa version | validé | agent neuf : sur 20 RAW, les mêmes défauts et un de plus ; sur 20 scans, 0 à 3 manquants et 0 à 39 de plus par scan. Mesure de l'auteur : 1298 défauts trouvés sur 1985, 517 fausses alertes |
| Rien n'est corrigé sans avoir été montré ; le nombre annoncé est le nombre corrigé | validé | `test_lot4_chercher.py` ; agent neuf : 196 après 5 refus, 841 en 3 passes |
| Revue au clavier, compteur, zoom et position rendus à la fin | validé | `test_lot4_revue.py` |
| Planche de contrôle : ordre, refus, plage avec `Maj` | validé | `test_lot4_revue.py`, agent neuf |
| Poussières de capteur sur une série, une seule annulation | validé | `test_lot4_serie.py`, `test_lot4_raws.py` ; agent neuf : 174 corrections sur 8 photos, annulées puis rétablies |
| Scans : points, poils, rayures, grain protégé, pas de série | validé | `test_lot4_chercher.py` |
| Une photo poussiéreuse nettoyée sans placer un cercle à la main | validé | `test_lot4_chercher.py`, agent neuf |
| Un arrêt brutal laisse chaque photo entière | validé | `test_lot4_coupe.py`, `test_lot4_fins.py` ; agent neuf : 583 gestes, 21 arrêts |
| L'export est ce que montre l'écran | validé sur un scan | agent neuf : aucun écart à 100 % ; `test_lot4_raws.py` : même export que darktable 5.8.0 |
| `Ctrl+Z` après les flèches ne touche plus aux réglages des photos | validé | défaut déjà présent dans le socle, trouvé par l'agent neuf 11 fois sur 12. Corrigé dans `49fdffe` et `5d3f9d9` : 0 perte sur 180, `test_lot4_fleches.py` |
| Une note donnée vite n'est plus perdue | validé | 10 perdues sur 40 avant `7440a13`, 0 après ; agent neuf : 120 rafales, aucune perte |

Limites connues :

- Une tache acceptée juste avant une flèche, sa source encore en calcul, n'est ni corrigée ni comptée.
- Dans une série, la zone d'une correction ne s'étend pas à une deuxième poussière à côté.
- Annuler une série d'environ 200 photos bloque la fenêtre 2 à 5 s.
- Un retour en arrière de la base annule aussi ce que d'autres tâches ont écrit depuis (`history_snapshot.c`, `exif.cc`), et son journal est en mémoire : une coupure pendant l'écriture même peut la laisser à moitié écrite. `lot10_partout` a lu une fois sur 8752 une version sans sa marque, sans doute une copie prise pendant l'écriture ; pas revu en 3 passages.
- L'import d'un groupe de photos n'est pas une seule transaction.
- Un clic sur « Importer » resté sans effet, vu une fois.

## Lot 6, exigences

Réuni au socle, sous Linux : 78 tests unitaires sans échec, 59 fichiers d'interface sur 60, 4286 contrôles, 4 tests d'images sur 4. Le fichier en échec, `lot7_photo`, échoue de la même façon sur le socle d'avant les lots 3 et 6 (`52c6a52`, 4 fois sur 5) : voir le lot 7. Un agent neuf a vérifié le lot et le juge fusionnable ; le blocage de l'app qu'il restait est corrigé dans `fc974a1`.

| Exigence | État | Preuve |
| --- | --- | --- |
| Masques à la main : pinceau, dégradés, plage de lumière, plage de couleur | validé | `test_lot6_masques.py` |
| Ajouter, soustraire, croiser, inverser ; plusieurs masques, chacun son œil et son nom | validé | `test_lot6_masques.py`, `test_masques_zone` |
| Huit réglages par masque, mêmes pixels que darktable 5.8.0 | validé | `test_lot6_modules.py`, sur des exports |
| Ciel en un clic | validé sur photos fabriquées | `test_lot6_trouver.py`, `test_masques_cut` |
| Sujet, fond et objet en un clic | validé avec un faux modèle seulement | `test_lot6_trouver.py`. Le vrai modèle n'a pas pu être téléchargé ici : à essayer sur le Mac |
| Peau lissée, texture gardée, boutons corrigés, marques protégées | validé sur visages dessinés | `test_lot6_peau.py`, `test_peau_calc` |
| Un masque calculé est refait sur une autre photo | validé | `test_lot6_copier.py` |
| Retouche, recadrage et réglages ne touchent pas aux masques | validé | `test_lot6_voisins.py`, `test_lot6_reglages.py` |
| Fichier abîmé, photo changée ou masque supprimé pendant une recherche | validé | `test_lot6_recherches.py`, `test_lot6_defauts.py` |
| Naturel de la peau, justesse sur de vraies photos | à juger par l'utilisateur | aucun vrai portrait ici |

Limites connues :

- Un sujet uni coupé par le bord gauche du cadre peut ne pas être trouvé.
- Le bord d'un scan n'est reconnu que s'il est coupé au recadrage, droit et d'une seule couleur.
- La version avec les modèles n'a pas été recompilée après `fc974a1`.

## Lot 9, exigences

Sous Linux : 62 tests unitaires sans échec, 329 contrôles d'interface du lot sans échec (`src/tests/gui/run.py lot9`). Sur Mac, [passage 52083176342](https://github.com/simonmeoni/darktable/actions/runs/52083176342) : 63 tests unitaires, 0 échec, 1 sauté (`test_colorin_rgb_opencl`), grille regardée. Un agent neuf a vérifié le lot cinq fois et accepté la fusion ; la dernière correction, `8a4ff68`, a été revérifiée par la session pilote.

| Exigence | État | Preuve |
| --- | --- | --- |
| Une carte importée puis triée au clavier | validé sous Linux, avec une carte simulée | `test_lot9_import.py`, `test_lot9_tri.py` : 12 photos importées, carte inchangée, puis notes, retenue et rejet au clavier seul |
| Feuille d'import : vignettes à cocher, copier ou laisser sur place, dossier, album, préréglage, deuxième copie | validé | `test_lot9_import.py`, `test_lot9_surete.py` ; déjà importées grisées |
| « Tu peux éjecter la carte » seulement après vérification de chaque copie | validé | `test_lot9_surete.py`. Contrôle à part : l'empreinte de chaque photo de la carte se retrouve dans la bibliothèque, aussi après « Réessayer » et une reprise avec une copie abîmée ou effacée entre-temps |
| L'avertissement « N'efface pas la carte » reste tant qu'une photo manque | validé | `a_warning_stays`, `warnings_go_when_safe`, deux cartes de même nom comprises |
| Disque plein, arrêt, carte retirée : rien n'est perdu, reprise | validé | `test_full_disk`, `test_stop_and_lost_card`, `test_importer_copy` |
| Rien n'est écrit sur la carte, aucun fichier existant n'est remplacé | validé | empreintes de la carte avant et après, `test_importer_names` |
| Filtres et tri comparés à la base | validé | `test_filters`, `test_filtres_rules` |
| Fusion HDR, originaux gardés | validé | `test_hdr`, `test_lot9_hdr.py` |
| Original introuvable, bouton Retrouver, réglages gardés | validé | `test_lost_original`, `test_lost_in_the_film_strip` |
| Capture connectée | à juger par l'utilisateur | branchée sur le code de darktable, jamais essayée avec un vrai boîtier |
| Vraie carte, vrai SSD externe, sur Mac | à juger par l'utilisateur | les disques des tests sont simulés |

Reste connu :

- Les avertissements d'une carte ne survivent pas à la fermeture de l'app. À l'ouverture suivante de la carte, les photos manquantes sont de nouveau cochées et l'app ne dit pas d'éjecter.
- Une photo ouverte directement sur une carte depuis le Finder puis notée écrit son fichier `.xmp` sur la carte, comme darktable. Corrigé dans le lot 11 : l'app propose d'importer et n'écrit rien sur la carte.
- Rétablir deux corrections très vite rate parfois avec le module Retouche d'origine : le lot 3 le remplace.

## Lot 5, exigences

Après la fusion, sous Linux : 64 tests unitaires sans échec, 919 contrôles d'interface sans échec (`run.py lot2 lot5 lot9`), dont 300 pour ce lot, et 4 tests d'images sur 4 (`0001`, `0004`, `0021`, `0026`). Un agent neuf a vérifié le lot. Pas encore essayé sur Mac : le DMG attend le tag de version.

| Exigence | État | Preuve |
| --- | --- | --- |
| Chaque curseur du prototype agit sur l'image, dans le bon sens | validé | `test_lot5_curseurs.py`, sur des images exportées |
| Limites, pas et départ du tableau de `DESIGN.md` | validé | `test_reglages_calc` (`_test_contract`, `_test_neutral`, `_test_module_limits`) |
| Réglages à zéro : image inchangée | validé | `_test_neutral` ; 90 exports sur 90 identiques à ceux de darktable 5.8.0 |
| Courbe à 16 points et par couleur, mélangeur, étalonnage, profils, « Auto », « N&B », œil de chaque section | validé | `test_lot5_sections.py` |
| Pipette, valeur tapée, double-clic, un glissement = une annulation | validé | `test_lot5_reglages.py` |
| Voile : la photo arrive toujours, et c'est la bonne | validé | `test_lot5_voile.py` ; blocage de darktable corrigé dans `hazeremoval.c` |
| Recadrer : format, redresser, perspective, retourner, cadre sur la photo | validé | `test_lot5_recadrer.py`, `test_lot5_ashift.py`, `test_recadrer_calc` |
| « Réglé dans darktable » à côté du curseur | validé | `test_lot5_ailleurs.py`, `test_lot5_contraste.py` |
| Réponse d'un curseur en moins de 100 ms | à mesurer sur Mac | sur la machine de test, chargée et sans carte graphique : écriture en 1 à 15 ms, mais photo à jour en 210 à 660 ms au pire. La fenêtre n'est jamais bloquée plus de 60 ms |

Reste connu : le défaut corrigé dans `hazeremoval.c` a la même forme dans `colorreconstruction.c`, `globaltonemap.c` et `levels.c`, que l'app n'utilise pas. Non touchés.

## Lot 7, exigences

Après la fusion, sous Linux : aucun test unitaire en échec, 873 contrôles d'interface sans échec (`run.py lot7 lot9 lot2 lot5_reglages lot5_sections`), 4 tests d'images sur 4. Un agent neuf a vérifié le lot trois fois ; tous ses défauts graves sont corrigés. Presets et dossiers Lightroom fabriqués pour les tests : aucun vrai fichier de l'utilisateur.

| Exigence | État | Preuve |
| --- | --- | --- |
| 20 presets importés, chacun avec son bilan : repris, approché, ignoré | validé | `test_lot7_fichiers.py`, `test_prereglages_read`, `test_prereglages_translate` ; 24 fichiers piégés lus ou refusés par leur nom |
| Même image dans darktable 5.8.0 | validé | 40 exports identiques |
| Aperçu au survol, intensité de 0 à 200 %, annulation | validé | `test_lot7_photo.py` |
| Cadre, retouche et masques jamais touchés | validé | contrôle de l'agent neuf, 5 photos |
| « Préréglage… » sur les photos choisies, une seule annulation | validé | `test_lot7_grille.py`, 50 photos ; arrêt en route et coupure brutale essayés par l'agent neuf |
| Préréglage à l'import | validé | `test_lot7_import.py` |
| Reprendre un dossier de Lightroom : albums, réglages, bilan par photo | validé | `test_lot7_reprise.py`, `test_prereglages_resume` ; originaux et `.xmp` de Lightroom inchangés |
| Une photo déjà réglée dans darktable, ou déjà rendue par Lightroom, n'est pas réglée une deuxième fois | validé | `test_lot7_reprise.py`, relu par l'agent neuf |
| Ressemblance avec Lightroom | à juger par l'utilisateur | échelles non calibrées, aucune comparaison possible ici |

Limites connues :

- Après un redémarrage, l'app ne dit plus quel préréglage est sur la photo ni à quelle intensité. Les réglages restent.
- Coupure brutale pendant la reprise d'un dossier : un `.xmp` peut rester incomplet. La bibliothèque, elle, est complète.
- Un préréglage qui contient un réglage à 0 ne remet pas à 0 celui de la photo, comme dans la maquette.
- À l'import, un RAW abîmé arrive sans son préréglage, sans message.
- `test_lot7_photo.py` échoue souvent, le 28 décembre 2026 : le calcul du voile n'attend pas assez l'aperçu (« inconsistent output », `src/iop/hazeremoval.c`), et parfois la photo affichée n'est pas tout à fait celle d'avant une fois l'intensité remise à 0 ou le préréglage enlevé. Présent avant les lots 3 et 6. Corrigé dans le lot 11 ; réussi dans la série complète finale.

## Lot 8, exigences

Lots 7, 8 et 10 réunis, sous Linux : 73 tests unitaires sans échec, 1683 contrôles d'interface en 40 fichiers, 4 tests d'images sur 4. Un agent neuf a vérifié le lot trois fois ; plus aucun défaut grave ni moyen.

| Exigence | État | Preuve |
| --- | --- | --- |
| Un album exporté en un clic | validé | `test_lot8_export.py`, relu sur le disque |
| Albums : créer, remplir, ordonner, renommer, supprimer, tout annulable | validé | `test_lot8_albums.py`, `test_lot8_annuler.py`, `test_albums_names` |
| Aucun fichier perdu, remplacé ni annoncé avant d'être entier | validé | `test_lot8_surete.py` : disque plein, photo absente ou illisible, arrêt |
| Mêmes pixels que darktable 5.8.0 | validé | `test_lot8_pixels.py` |
| Taille juste après un recadrage | validé | `test_lot8_taille.py` ; agent neuf : 15 tailles sur 17 égales à celles de 5.8.0, les 2 autres par le calcul seulement |
| Imprimer une photo | validé jusqu'au PDF | `test_lot8_impression.py` ; agent neuf : 7 PDF sur 7 à 0,1 mm près. Aucune imprimante ici |
| Quitter pendant un export ou une impression demande d'abord | validé | `test_lot8_reprises.py`, agent neuf |
| Les versions d'une photo ne sont ni comptées ni exportées | validé | `test_lot8_versions.py` |
| Rendu sur papier, épreuve à l'écran | à juger par l'utilisateur | ni papier ni écran calibré ici |

« Quitter quand même » n'envoie plus rien à l'imprimante : corrigé dans le lot 11, `test_lot11_impression.py`, avec un vrai serveur d'impression.

## Lot 10, exigences

| Exigence | État | Preuve |
| --- | --- | --- |
| Un réglage copié sur 50 photos, puis annulé | validé | `test_lot10_coller.py` : historiques et `.xmp` comparés avant et après ; agent neuf : 65 annulations justes |
| Cadre, retouche et masques jamais copiés | validé | `test_lot10_exclus.py` |
| D'un appareil à l'autre, d'un RAW à un TIFF | validé | `test_lot10_appareils.py` |
| Arrêt, fermeture ou photo illisible au milieu : dit, rien à moitié | validé | `test_lot10_raws.py`, `test_lot10_coller.py` ; coupures brutales essayées par l'agent neuf |
| Versions : enregistrer, nommer, comparer, revenir, supprimer | validé | `test_lot10_versions.py`, `test_versions_calc` |
| Une photo qui a des versions reste une seule photo | validé | `test_lot10_partout.py`, `test_lot10_voisines.py` |
| Historique de la séance en français, retour annulable | validé | `test_lot10_versions.py` |

Trouvé après la fusion et corrigé dans `7d568e0` : un clic donné pendant l'ouverture d'une fenêtre partait vers la grille, et Entrée ne répondait plus dans la fenêtre.

Trouvé par AddressSanitizer après environ 5000 gestes au hasard et corrigé dans `9ad908f` : Recadrer lisait des données déjà libérées. Pas repassé sous AddressSanitizer depuis. Un agent neuf a relu ces corrections et n'y a trouvé que des défauts mineurs ; celui des étoiles mélangées est corrigé, sans nouveau contrôle.

Trois contrôles ont échoué sur la machine très chargée, puis réussi aux répétitions :

- `lot5_reglages`, la photo suit la main : 3 sur 3 ensuite, et même vitesse que sans le lot 8 à charge égale.
- `lot8_reprises`, clic pendant un import : 4 sur 4 ensuite.
- `lot7_grille`, un `.xmp` sur 50 différent après « Annuler » : 6 sur 6 ensuite. Cause non trouvée ; pas revu dans la série complète finale.

Limites connues :

- Les versions sont des doubles cachés dans la bibliothèque de darktable. Une version supprimée est effacée au démarrage suivant.
- Si `b_01.png` a disparu mais pas son `.xmp`, ce fichier peut être pris pour une version de `b.png`, et supprimé avec elle. Darktable fait pareil.
- Un vrai double à côté d'une version : au premier redémarrage, la version peut apparaître une vingtaine de secondes.
- Un nom avec des crochets, `s[1].png` : ses versions ne sont pas relues dans une nouvelle bibliothèque.
- Annuler un collage sur une photo jamais ouverte réécrit son `.xmp` : même contenu, autre ordre.

## Lot 11, exigences

Lots 11 et 12 réunis, sous Linux, sur `a37fc10` : 88 tests unitaires sans échec, 104 fichiers de tests d'interface, 5430 contrôles, 4 tests d'images sur 4. `lot11_voile` a échoué au premier essai et réussi au deuxième, voir les limites. Après cette série, une seule correction (`6da4378`), avec les tests de sa partie. Les contrôles que la série saute sans leurs outils ont été passés à part sur le socle réuni, sans échec : serveur d'impression, comparaison avec darktable 5.8.0, RAW poussiéreux. Des agents neufs ont vérifié les deux lots ; le dernier contrôle juge l'app livrable.

| Exigence | État | Preuve |
| --- | --- | --- |
| Vitesse | validé sous Linux, à mesurer sur Mac | démarrage 1,1 à 1,3 s ; de la grille à la photo, fenêtre bloquée 0,21 s au lieu de 0,91 ; note sur 1000 photos 0,07 s au lieu de 4 ; curseurs 81 à 170 ms, température 705 ms |
| Toutes les touches modifiables, feuille des raccourcis | validé | `test_lot11_touches.py`, `test_lot13_touches.py`. Restent fixes : chiffres des notes, `[` `]`, Espace maintenu, Échap, Tab, Cmd Q |
| Impression | validé jusqu'à la file d'impression | `test_lot8_impression.py`, `test_lot11_impression.py`. Aucune imprimante ici |
| Voile : même photo après un recadrage, et le même export que darktable | validé | `test_lot11_voile_cadre.py` |
| Avant / après contre l'original, ou seulement sans la retouche | validé | `test_lot11_comparer.py` |
| Infos : albums, titre, mots-clés | validé | `test_lot11_infos.py` |
| Rien n'est écrit sur une carte ouverte depuis le Finder | validé sous Linux | `test_lot11_carte.py` |
| La bibliothèque est copiée avant chaque nouvelle version, dix copies gardées | validé | `test_lot11_sauvegarde.py` |
| Ni travail perdu ni blocage | validé sous Linux | agents neufs : 83 arrêts brutaux sans perte, 0 plantage sur 40 fermetures (4 sur 24 avant), 25 séances au hasard sans une valeur fausse |
| Installation sur Mac | validé sur le Mac de GitHub ; à essayer sur celui de l'utilisateur | [passage 52591767322](https://github.com/simonmeoni/darktable/actions/runs/52591767322), tag `app-v1.1` : app copiée du DMG, Homebrew retiré, RAW affiché, correction posée, JPEG exporté, original intact, captures regardées. macOS demande l'accès au réseau local à la première ouverture |
| Une semaine d'usage réel sans perte ni blocage | à juger par l'utilisateur | |

« À recalculer », prévu par le carnet, n'existe pas : l'app recalcule la retouche avec la photo.

### Revue de toute l'app par un agent Fable

Demandée par l'utilisateur. Avis : agréable, cohérente, aucun plantage, aucun travail perdu, l'export est ce que montre l'écran, retouche proche de Lightroom (0,2 à 0,5 s par poussière). Seize points corrigés, `test_lot13_*.py` : un clic ouvre une photo dans la bande, touches de la grille, tri `photo_2` avant `photo_10`, photos rejetées plus lisibles, « Tout réinitialiser » avec « Annuler », boutons sans IA grisés avec leur raison, albums nommés d'après le dossier, noms des masques dans l'historique.

Ajoutés ensuite, l'utilisateur ayant choisi la version avec ces deux changements (29 décembre 2026) :

- Un dossier du disque reste sur place à l'import ; une carte, une clé, un boîtier ou un disque inconnu est toujours copié. `test_lot14_import.py`, `test_lot9_surete.py`.
- « Négatif » s'ouvre seul sur un scan qui ressemble à un négatif couleur, sans rien convertir. `test_lot14_negatif.py`. Sur des images réelles : 6 négatifs sur 13 et aucune des 63 photos ou scans déjà positifs.

Un agent neuf a trouvé que la section s'ouvrait aussi sur un tirage à bord clair, et qu'un dossier de raccourcis vers une carte restait sur la carte : corrigés, avec un test chacun, sans nouveau contrôle par un autre agent. Seuls les tests des parties touchées ont été repassés.

Non fait :

- Curseur de même nom dans « Négatif » et « Lumière », feuilles qui ne se ferment pas au clic dehors, « Peau » replié au départ.

Limites connues :

- Voile à 100 % : jusqu'à 22 niveaux d'écart sur une bande d'environ 15 px au bord visible après un zoom. L'export est juste. `lot11_voile` échoue environ une fois sur quatre pour cela.
- Ouvrir une photo que l'app est en train d'écrire attend la fin de l'écriture.
- Sous Linux, un disque monté ailleurs que dans les dossiers habituels est laissé sur place à l'import. Sur Mac, un partage réseau n'a pas été essayé.
- Deux dossiers de même nom vont dans le même album. Une virgule dans le nom d'un dossier devient « - » dans celui de l'album.
- Une coupure pendant l'écriture même de la base peut l'abîmer : réglage de darktable, d'où les copies.
- Au démarrage après un arrêt brutal, le journal peut dire « history seems to be corrupted! » ; aucune perte constatée.

## Lot 12, exigences

| Exigence | État | Preuve |
| --- | --- | --- |
| Convertir un négatif scanné en un clic, avec `negadoctor` | validé | `test_lot12_negatif.py` ; 1,7 s sur un scan de 5904 px |
| Couleur, noir et blanc et bord du film trouvés seuls | validé, sauf cas ci-dessous | 120 négatifs fabriqués : bon type de film sur 120, écart de couleur moyen ΔE76 14,4 ; 8 vrais scans regardés |
| Réglages à la main et pipettes | validé | `test_lot12_negatif.py` |
| TIFF 8, 16 et 32 bits, gris, RAW | validé | `test_lot12_formats.py` |
| Revenir au scan rend la balance des blancs d'avant | validé | `test_lot12_balance.py` |
| Changer de photo pendant une conversion n'en perd aucune | validé | `test_lot12_fleches.py` : 8 pertes sur 12 avant, 0 après |
| Ouvrir une photo pendant qu'une tâche l'écrit ne perd rien | validé | `test_lot12_retour.py`, `test_lot12_mains.py`, `test_lot12_serie.py` : jusqu'à 23 pertes sur 24 avant, 0 après |
| Poussières cherchées et corrigées sur un négatif | validé | `test_lot12_poussieres.py` |
| Copie, presets, versions, masques et export d'un négatif | validé | `test_lot12_suite.py`, `test_lot12_ailleurs.py` |
| Couleurs sur de vrais films | à juger par l'utilisateur | |

Limites connues :

- « Négatif » ne s'ouvre pas seul sur un film noir et blanc ni sur un RAW, et manque environ la moitié des négatifs. Une photo sous une lumière très orange peut l'ouvrir pour rien ; un clic la replie.
- Un film noir et blanc teinté peut être pris pour un film couleur : un clic sur le type corrige. Le type noir et blanc sur un film couleur garde des couleurs.
- Un TIFF 16 bits linéaire sans profil donne des tons moyens trop clairs.
- Une diapositive n'est pas toujours reconnue comme déjà positive.
- Le bord du film, visible, n'est pas trouvé sur environ 3 vrais scans ; un scan tourné de 12° avec des coins blancs sort terne, l'app prévient.
- Une balance réglée dans le module Couleur de darktable avant la conversion est remise à zéro ; la charte du mode avancé remplace la balance gardée.
- « Ciel » ne trouve rien tant que le bord du film est visible.

## Lot 1, mesures sur les photos de contrôle

Première approche : relevé des taches à plusieurs tailles, puis score par somme pondérée. Mesures refaites à l'identique sur une copie propre, 37 tests passent.

| Exigence | Objectif | Obtenu | État |
| --- | --- | --- | --- |
| Capteur, poussières trouvées | 9 sur 10 | 103 sur 136 | refusé |
| Capteur, fausses alertes par photo | 3 au plus | 0 à 8, 8 photos sur 10 dans l'objectif | refusé |
| Scans, défauts trouvés | 8 sur 10 | 1268 sur 1985 | refusé |
| Scans, fausses alertes pour 5 vraies | 1 au plus | 1,8 | refusé |
| Scan propre, fausses alertes | 5 au plus | médiane 48 | refusé, mais les scans dits propres gardent de vrais points |
| Marquage des RAW relu | oui | non | à juger par l'utilisateur |

Décision de l'utilisateur : garder cette version pour l'instant et continuer l'app. L'outil manuel, où il sélectionne les points à enlever, doit être présent. Dans le lot 4, le détecteur propose et l'utilisateur trie.

## Fichiers de darktable modifiés

| Fichier | Pourquoi |
| --- | --- |
| `AGENTS.md` | renvoi vers ce dossier |
| `src/common/file_location.[ch]`, `darktable.c`, `ai_models.c`, `spektra_fetch.[ch]`, `src/ai/backend_common.c`, `src/iop/spektrafilm.c`, `src/osx/osx.mm` | dossiers `darktable-retouche` au lieu de `darktable` |
| `src/common/dbus.[ch]`, `src/common/pwstorage/backend_apple_keychain.c`, `tools/purge_*.sh`, `tools/watch_folder.sh` | noms séparés d'un darktable installé |
| `packaging/macosx/` : `Info.plist`, `3_make…sh`, `4_make…sh` | l'app s'appelle Retouche.app, pour ne pas remplacer darktable.app |
| `src/gui/gtk.c`, `src/common/darktable.c`, `src/osx/osx.mm` | lancement du cadre, ouverture d'une photo depuis le Finder |
| `src/gui/accelerators.c`, `src/common/act_on.c` | touches du cadre, photo visée par une action |
| `src/common/undo.[ch]` | notes et réglages de plusieurs photos annulables après un changement de photo, type et photo de l'étape |
| `src/common/database.c` | deux tâches qui commencent une transaction ensemble restent dans une seule |
| `src/develop/develop.c`, `src/control/jobs/sidecar_jobs.c` | une coupure pendant la lecture d'une photo ne coupe plus son historique ; `.xmp` jamais écrit avec une partie des réglages |
| `src/develop/imageop.c` | un module libéré ne garde plus le focus |
| `src/views/darkroom.c`, `src/libs/history.c` | un seul chargement pour plusieurs flèches ; l'ouverture d'une photo ne s'annule pas |
| `src/common/styles.c` | pas de message pour les styles au premier lancement |
| `src/lua/call.c`, `src/lua/gui.c`, `src/control/signal.c` | plantages au démarrage |
| `src/dtgtk/thumbnail.[ch]`, `src/dtgtk/thumbtable.c` | vignettes de la grille et du film |
| `src/control/jobs/control_jobs.c`, `src/views/darkroom.c` | fusion HDR : échecs et messages ; photo introuvable : message du cadre |
| `src/common/darktable.c`, `src/control/jobs/sidecar_jobs.[ch]` | fermer l'app juste après une action pouvait laisser l'ancien `.xmp`, relu à l'ouverture suivante. Prouvé en allongeant la fermeture de 1,5 s : 3 pertes sur 3 sans la correction, 0 avec. Sans allonger, `test_lot11_quitter.py` ne montre pas la perte |
| `src/common/image.c`, `src/common/dtdata.c` | le `.xmp` de `scan_01.png` n'est plus pris pour un double de `scan.png` ; une version cachée ne compte pas quand on supprime une photo du disque |
| `src/common/cups_print.c` | plantage quand l'imprimante a disparu |
| `src/common/mipmap_cache.c` | une étoile donnée pendant la lecture d'une photo n'est plus perdue |
| `src/gui/gtk.c` | quitter pendant un export demande d'abord |
| `src/iop/hazeremoval.c` | voile : la photo attendait une mesure qui ne venait jamais |
| `src/iop/hazeremoval.c`, `src/iop/ashift.c` | voile mesuré sur la zone reçue ; boucle sans fin sur une zone de 1 px |
| `src/common/collection.c` | tri des noms : `photo_2` avant `photo_10` |
| `src/common/database.c` | attend jusqu'à 3 s une base occupée au lieu d'échouer |
| `src/common/mipmap_cache.c`, `src/common/ratings.c`, `src/common/undo.c` | original remis en place relu ; notes de beaucoup de photos plus rapides ; `.xmp` réécrit après une annulation |
| `src/develop/develop.c`, `src/develop/pixelpipe_hb.c`, `src/views/view.c`, `src/views/darkroom.c` | position de la vue impossible à calculer, blocage à la première photo, réglage fait pendant la lecture de la photo suivante |
| `src/develop/blend_gui.c`, `src/dtgtk/thumbnail.c`, `src/dtgtk/thumbtable.c`, `data/themes/app.css` | première photo ouverte plus vite, bulles d'aide de darktable retirées, un clic dans la bande de photos |
| `data/darktableconfig.xml.in` | réglages du cadre, aucune étoile sur une photo neuve |
| `src/CMakeLists.txt`, `data/CMakeLists.txt`, `src/tests/unittests/CMakeLists.txt` | nos fichiers et nos tests |
| `src/tests/unittests/common/` : `CMakeLists.txt`, `test_spektra_pack.c` | test des dossiers séparés |

## À juger par l'utilisateur

- Agrément des curseurs, et leur vitesse sur son Mac (lot 5).
- Ressemblance des presets avec Lightroom, sur ses propres presets et photos (lot 7).
- Tirage sur papier et impression sur sa vraie imprimante (lot 8).
- Présentation des versions et de la fenêtre « Copier les réglages » (lot 10).
- Retouche sur ses vrais scans TIFF, surtout dans un feuillage contrasté (lot 3).
- Peau, Sujet et Objet sur de vraies photos (lot 6).
- Couleurs des négatifs sur ses propres films (lot 12).
- Fluidité sur son Mac, et une semaine d'usage réel sans perte ni blocage (lot 11).
- Import d'une vraie carte et d'un vrai SSD, capture avec un vrai boîtier (lot 9).
- Sensibilité de la recherche de poussières : 50 au départ, 60 dans la maquette (lot 4).
- Marquage des poussières sur les RAW, `essai-poussieres/marquage_raw.json`.

## Décisions et blocages

- Grille : l'utilisateur demande un bouton « Préréglage… » qui applique un preset à toutes les photos choisies (27 décembre 2026). Absent des carnets et de la maquette, fait dans le lot 7.
- DMG : à la demande de l'utilisateur (27 décembre 2026), « DMG Mac » ne tourne que sur un tag `app-v…`, et le lien est envoyé pour la version finale. Les lots 3, 5 et suivants sont donc validés sous Linux ; ce qui est propre au Mac reste à prouver sur le tag, avant d'envoyer le lien.
- Outil Retouche : l'utilisateur demande de suivre strictement le dessin de Lightroom (27 décembre 2026). Cette demande passe avant `DESIGN.md` et la maquette pour cet outil : une seule série de curseurs, repères fins et vides au milieu, cachés quand le pointeur quitte la photo, aucune trace peinte sur le résultat, `Option` + clic pour supprimer.
- L'essai de l'utilisateur sur un TIFF portait sur l'ancien module de darktable, réglé sur une seule couche d'ondelettes : il ne corrigeait presque rien. Le nouvel outil enlève les poussières sur des TIFF simulés de 8, 16 et 32 bits, gris ou avec couche alpha.
- Curseur Contraste : l'utilisateur garde la version actuelle, faite avec `colorbalancergb`, plutôt que `sigmoid` cité dans `TECHNIQUE.md` (27 décembre 2026, sur images de comparaison).
- Nom de l'app : à trouver. « Retouche » est provisoire, dans le nom du fichier seulement. Le dossier de réglages, `darktable-retouche`, ne changera pas avec le nom.
- Machines Mac de GitHub saturées le 26 décembre 2026 : « The job was not acquired by Runner ». Les passages sont relancés sans toucher au code.
- Non corrigé : trois textes d'aide des préférences avancées citent encore `~/.config/darktable` et `.cache/darktable`. Les changer casserait leur traduction.
- 28 décembre 2026, tests allégés, décidé avec l'utilisateur : après une correction, seuls les tests de la partie touchée. La série complète passe avant chaque fusion dans `app/socle`, puis une fois à la fin. Un petit défaut rare, sans plantage, sans travail perdu et sans photo abîmée, est noté ici au lieu d'être poursuivi.
- 28 décembre 2026, demandé par l'utilisateur : une fois tous les lots réunis et l'app compilée, un agent du modèle Fable passe toute l'app en revue avant la livraison : ergonomie, agrément, défauts. Prévu sur l'app Linux, avant l'unique fabrication du DMG, pour que ses corrections soient dans le DMG.
- 28 décembre 2026, l'utilisateur est d'accord pour une fabrication du DMG final, quand tous les lots sont terminés. Une deuxième demande un nouvel accord.
- 28 décembre 2026 : l'inversion des négatifs scannés, notée « Existe » dans `DESIGN.md` mais sans lot ni écran, manquait à l'app. L'utilisateur demande cet outil dans cette version : lot 12, fait avec le module `negadoctor` de darktable, avant la revue de toute l'app et le DMG.
- 29 décembre 2026 : le [passage 52497934028](https://github.com/simonmeoni/darktable/actions/runs/52497934028), tag `app-v1.0`, n'a rien compilé : aucun Mac libre chez GitHub, 0 minute facturée. La version finale est `app-v1.1`, publiée par l'utilisateur : la session ne peut pas pousser de tag.
- 29 décembre 2026 : version `app-v1.1` publiée, [passage 52591767322](https://github.com/simonmeoni/darktable/actions/runs/52591767322). Premier essai sans Mac libre chez GitHub, relancé.
- 29 décembre 2026, accepté par l'utilisateur, pour la version qui suit la 1.1 : fabrication du DMG raccourcie. Chemins des bibliothèques réécrits en un appel par fichier, GraphicsMagick refait depuis sa seule recette, cache de compilation gardé d'une version à l'autre (utile à partir de la deuxième), tests internes sous Linux seulement. Mesuré avant : 23 min avec cache. Estimé après : 11 à 12 min avec cache, 18 min sans. Essayé sous Linux sur de petites bibliothèques Mac (résultat identique à l'ancien) et avec le vrai Homebrew jusqu'à l'installation simulée ; **jamais encore lancé sur un Mac**.
- 29 décembre 2026 : huit essais de la 1.1 sans Mac libre chez GitHub, aucun DMG. L'utilisateur choisit de la fabriquer sur son Mac et de la déposer lui-même dans la version publiée : `.ci/dmg-local.sh`. Images peu courantes lues avec ImageMagick au lieu de GraphicsMagick, pour ne rien refaire dans son Homebrew. Déroulé essayé sous Linux avec de faux outils Mac ; **pas encore lancé sur un Mac**.
- 30 décembre 2026 : DMG de la 1.1 fabriqué au dixième essai, [passage 52591767322](https://github.com/simonmeoni/darktable/actions/runs/52591767322). Le passage est rouge à cause d'un test interne : `test_revue_search` demandait 4 fils de calcul sur un Mac de 3 cœurs et écrivait hors de sa mémoire. Même arrêt obtenu sous Linux limité à 3 cœurs. L'app n'est pas concernée : elle ne prend jamais plus de fils que de cœurs. `test_revue_filters` avait la même erreur. Les deux sont corrigés et passent à 3 et 4 cœurs. Les autres tests Mac passent, sauf un non lancé (`test_colorin_rgb_opencl`).
- 30 décembre 2026 : version 1.1 livrée et essayée par l'utilisateur. Il passe en mode projet : améliorations progressives, Claude vérifie lui-même l'app dans le cloud, l'utilisateur l'essaie sur son Mac quand il veut. Règles dans `LISEZMOI.md`, liste dans `AMELIORATIONS.md`, commandes dans `atelier.sh`. Essayé sous Linux sur une copie neuve : compilée de zéro en 3 min, visite des écrans, retouche sur un TIFF, tests ciblés. La partie Mac (`essayer`) n'a tourné qu'avec de faux outils Mac.
