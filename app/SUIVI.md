# Suivi

États : à faire, en cours, à vérifier, validé, bloqué.

| Lot | État | Attend | Branche | Preuves |
| --- | --- | --- | --- | --- |
| 0. Socle | validé | rien | `app/socle` | [passage 51964415478](https://github.com/simonmeoni/darktable/actions/runs/51964415478), détail ci-dessous |
| 1. Essai poussières | objectifs non atteints, version gardée ; portage en C après la retouche manuelle | rien pour l'essai, 0 pour le portage en C | | [résultats](essai-poussieres/RESULTATS.md) |
| 2. Cadre de l'app | validé | rien | `app/lot-2-cadre` | [passage 52010702779](https://github.com/simonmeoni/darktable/actions/runs/52010702779), détail ci-dessous |
| 3. Retouche | en cours | 2 | `app/lot-3-retouche` | |
| 4. Revue des défauts | à faire | 1, 3 | | |
| 5. Réglages simples | en cours | 2 | `app/lot-5-reglages` | |
| 6. Masques et peau | à faire | 3, 5 | | |
| 7. Presets Lightroom | à faire | 5 | | |
| 8. Albums et export | à faire | 9 | | |
| 9. Import et tri | en cours | 2 | `app/lot-9-import` | |
| 10. Copier et versions | à faire | 5 | | |
| 11. Finition | à faire | 4, 6, 7, 8, 10 | | |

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
- Importer un dossier ignore ses sous-dossiers, et Cmd A ne fait rien dans la grille : lot 9.
- Rétablir peut être perdu si Cmd Z est tapé avant la fin du chargement de la photo.
- Corrigé depuis, sur `app/socle` : plantage au démarrage, dans darktable aussi. Un script Lua dessinait l'interface depuis un autre fil. Après correction, 0 plantage sur 51 premiers lancements et sur 50 démarrages en mode avancé (7 sur 50 juste avant). La touche X ignorée une fois sur deux et deux Cmd Z rapides qui annulaient trois étapes sont corrigés aussi.
- Vu une seule fois sous Linux : plantage pendant le dessin des repères du module Retouche d'origine (`_brush_events_post_expose`, `src/develop/masks/brush.c`), photo ouverte. Le lot 3 dessine ses propres repères ; à garder en tête pour le lot 6 et le mode avancé.
- macOS demande l'accès au réseau local à la première ouverture. Cause non cherchée.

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
| `src/common/undo.[ch]` | notes annulables après un changement de photo, type et photo de l'étape |
| `src/common/styles.c` | pas de message pour les styles au premier lancement |
| `src/lua/call.c`, `src/lua/gui.c`, `src/control/signal.c` | plantages au démarrage |
| `src/dtgtk/thumbnail.c`, `src/dtgtk/thumbtable.c` | vignettes de la grille et du film |
| `data/darktableconfig.xml.in` | réglages du cadre, aucune étoile sur une photo neuve |
| `src/CMakeLists.txt`, `data/CMakeLists.txt`, `src/tests/unittests/CMakeLists.txt` | nos fichiers et nos tests |
| `src/tests/unittests/common/` : `CMakeLists.txt`, `test_spektra_pack.c` | test des dossiers séparés |

## À juger par l'utilisateur

- Marquage des poussières sur les RAW, `essai-poussieres/marquage_raw.json`.

## Décisions et blocages

- Nom de l'app : à trouver. « Retouche » est provisoire, dans le nom du fichier seulement. Le dossier de réglages, `darktable-retouche`, ne changera pas avec le nom.
- Machines Mac de GitHub saturées le 26 décembre 2026 : « The job was not acquired by Runner ». Les passages sont relancés sans toucher au code.
- Non corrigé : trois textes d'aide des préférences avancées citent encore `~/.config/darktable` et `.cache/darktable`. Les changer casserait leur traduction.
