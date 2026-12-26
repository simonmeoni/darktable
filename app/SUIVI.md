# Suivi

États : à faire, en cours, à vérifier, validé, bloqué.

| Lot | État | Attend | Branche | Preuves |
| --- | --- | --- | --- | --- |
| 0. Socle | en cours | rien | `app/socle` | |
| 1. Essai poussières | objectifs non atteints, à améliorer puis porter en C | rien pour l'essai, 0 pour le portage en C | | [résultats](essai-poussieres/RESULTATS.md) |
| 2. Cadre de l'app | à faire | 0 | | |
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
| L'app du DMG démarre sans les bibliothèques de la machine de compilation | à faire | |
| L'app utilise son propre dossier de réglages et son propre cache | à faire | |
| Les tests d'origine passent sur Mac | à faire | |
| Une photo RAW s'affiche et s'exporte | en cours | export vérifié sur un Mac avec le DMG du passage 51950215372 : 1982.CR2, 5346.ARW et 1435.RAF. Affichage d'un RAW à vérifier |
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

Suite, sans bloquer les autres lots :

1. Compléter la vérité des scans sur quelques images, à l'œil et avant de toucher au détecteur.
2. Essayer deux autres approches au plus. Régler seulement sur les photos de réglage. Les photos de contrôle ont déjà été vues : en prendre de nouvelles pour la mesure finale.
3. Si les objectifs restent hors d'atteinte, garder le meilleur détecteur comme aide : il propose, l'utilisateur trie. Le lot 4 est construit dans ce sens et ne dépend pas de la réussite des objectifs.

## Fichiers de darktable modifiés

| Fichier | Pourquoi |
| --- | --- |
| `AGENTS.md` | renvoi vers ce dossier |

## À juger par l'utilisateur

- Marquage des poussières sur les RAW, `essai-poussieres/marquage_raw.json`.

## Décisions et blocages

- Nom de l'app : à trouver.
