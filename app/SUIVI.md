# Suivi

États : à faire, en cours, à vérifier, validé, bloqué.

| Lot | État | Attend | Branche | Preuves |
| --- | --- | --- | --- | --- |
| 0. Socle | validé | rien | `app/socle` | [passage 51964415478](https://github.com/simonmeoni/darktable/actions/runs/51964415478), détail ci-dessous |
| 1. Essai poussières | objectifs non atteints, version gardée ; portage en C après la retouche manuelle | rien pour l'essai, 0 pour le portage en C | | [résultats](essai-poussieres/RESULTATS.md) |
| 2. Cadre de l'app | en cours | rien | `app/lot-2-cadre` | |
| 3. Retouche | à faire | 2 | | |
| 4. Revue des défauts | à faire | 1, 3 | | |
| 5. Réglages simples | à faire | 2 | | |
| 6. Masques et peau | à faire | 3, 5 | | |
| 7. Presets Lightroom | à faire | 5 | | |
| 8. Albums et export | à faire | 9 | | |
| 9. Import et tri | à faire | 2 | | |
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
| L'app s'ouvre sur le Mac de l'utilisateur | à juger par l'utilisateur | |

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
| `src/tests/unittests/common/` : `CMakeLists.txt`, `test_spektra_pack.c` | test des dossiers séparés |

## À juger par l'utilisateur

- Marquage des poussières sur les RAW, `essai-poussieres/marquage_raw.json`.

## Décisions et blocages

- Nom de l'app : à trouver. « Retouche » est provisoire, dans le nom du fichier seulement. Le dossier de réglages, `darktable-retouche`, ne changera pas avec le nom.
- Machines Mac de GitHub saturées le 26 décembre 2026 : « The job was not acquired by Runner ». Les passages sont relancés sans toucher au code.
- Non corrigé : trois textes d'aide des préférences avancées citent encore `~/.config/darktable` et `.cache/darktable`. Les changer casserait leur traduction.
