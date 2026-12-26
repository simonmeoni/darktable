# App photo construite sur darktable

Ce fork part de darktable 5.8.0. Il garde son moteur et ajoute une interface plus simple, avec la retouche en premier : poussières, taches, peau. Il n'est pas lié au projet darktable et suit la même licence, GPL-3.0.

- [DESIGN.md](DESIGN.md) : les écrans, les gestes, les objectifs
- [maquette.html](maquette.html) : la maquette à ouvrir dans un navigateur
- [TECHNIQUE.md](TECHNIQUE.md) : le graphe des 12 lots, l'architecture, les tests
- [SUIVI.md](SUIVI.md) : où on en est

## Règles pour la session qui code

Une seule session cloud pilote tout. Elle lance plusieurs agents en parallèle, relit leur travail et fusionne. Elle est la seule à écrire dans `SUIVI.md` et dans `app/socle`.

Au démarrage, et après chaque résumé de conversation, elle relit `SUIVI.md`. Il fait foi, pas sa mémoire.

### Les vagues

| Vague | Lots lancés ensemble | Condition |
| --- | --- | --- |
| A | 0 | aucune |
| B | 2 | 0 validé |
| C | 3, 5, 9 | 2 validé |
| D | 6, 7, 8, 10, puis le portage en C du lot 1 et le lot 4 | selon le graphe, dès que les lots attendus sont validés |
| E | 11 | tout le reste validé |

Un lot part dès que ses propres dépendances sont validées, sans attendre la fin de la vague. La retouche manuelle passe avant la détection automatique : l'utilisateur sélectionne lui-même les points à enlever, et cet outil doit être présent et facile à trouver dans chaque DMG à partir du lot 3. Le module « Retouche » de darktable en est la base.

Le détecteur reste dans sa version actuelle, celle de `essai-poussieres/`. Ne pas chercher à l'améliorer sans demande de l'utilisateur. Ses objectifs manqués sont connus et acceptés pour l'instant : ils ne bloquent aucun lot. Quatre agents qui codent en même temps au plus.

### Un agent par lot

1. Il travaille dans son propre worktree, sur une branche `app/lot-N-nom` partie de `app/socle`.
2. Il reçoit les fichiers qu'il a le droit de modifier. Deux agents ne touchent jamais le même fichier en même temps. Les fichiers communs (`CMakeLists.txt`, thème, `darktableconfig.xml.in`, raccourcis) sont modifiés par la session pilote.
3. Il écrit d'abord le test qui échoue, puis le code. Chaque commit doit compiler.
4. Il compile et teste sous Linux dans la session. Les parties indépendantes des tests tournent en même temps, sans en sauter.

### Avant de fusionner

1. Le workflow « DMG Mac » est vert sur la branche et sa capture d'écran a été regardée. Si GitHub répond « The job was not acquired by Runner », aucune machine Mac n'était libre : relancer le même passage, sans toucher au code.
2. Un agent neuf, qui n'a pas écrit le code, vérifie le lot avec les deux carnets et cherche ce qui ne marche pas.
3. `SUIVI.md` reçoit une ligne par exigence : validé avec sa preuve (test, mesure ou capture), refusé, ou à juger par l'utilisateur. Une exigence sans preuve n'est pas validée.
4. Les branches sont fusionnées une par une dans `app/socle`. Après chaque fusion, on recompile et on relance les tests.

On n'attend pas l'utilisateur entre deux lots. Il reçoit le DMG et la liste de ce qui reste à juger, et ses retours passent avant le lot suivant.

S'arrêter et demander dans ces cas :

- un objectif chiffré n'est pas atteint après trois approches différentes ;
- il faudrait changer un carnet, le format de la base ou ajouter une dépendance ;
- une fonction absente de darktable et des carnets semble utile. Ne pas l'ajouter.

Seul l'utilisateur juge : l'agrément des gestes, le naturel de la peau, les corrections invisibles, la fidélité d'un tirage et des presets.

## Limites

- Ne jamais ouvrir de pull request, d'issue ou de commentaire chez `darktable-org`. Toujours passer `--repo` avec ce fork à `gh`.
- Ne jamais modifier la branche `master` ni forcer un push.
- Aucune photo, donnée personnelle ou preset dans ce dépôt : il est public.
- Ne pas copier de code venant d'un projet sous licence incompatible.
- Commits au format `feat:`, `fix:`, `docs:`, `ci:`. La session peut committer et pousser sur les branches `app/*`.

## Installer une version

1. Dans l'onglet Actions, ouvrir le dernier passage vert de « DMG Mac » et télécharger `dmg-mac`. Il faut un Mac Apple Silicon avec macOS 15 ou plus.
2. Ouvrir le DMG et glisser l'app dans Applications.
3. À la première ouverture, macOS la bloque car elle n'est pas signée. L'autoriser dans Réglages Système, Confidentialité et sécurité.
