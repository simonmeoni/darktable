# App photo construite sur darktable

Ce fork part de darktable 5.8.0. Il garde son moteur et ajoute une interface plus simple, avec la retouche en premier : poussières, taches, peau. Il n'est pas lié au projet darktable et suit la même licence, GPL-3.0.

- [DESIGN.md](DESIGN.md) : les écrans, les gestes, les objectifs
- [maquette.html](maquette.html) : la maquette à ouvrir dans un navigateur
- [TECHNIQUE.md](TECHNIQUE.md) : le graphe des 12 lots, l'architecture, les tests
- [SUIVI.md](SUIVI.md) : où on en est

## Règles pour la session qui code

Une seule session suit le graphe du début à la fin.

1. Au démarrage, et après chaque résumé de conversation, relire `SUIVI.md`. Il fait foi, pas la mémoire de la session.
2. Prendre un seul lot à la fois, dont tous les lots précédents dans le graphe sont validés.
3. Créer une branche `app/lot-N-nom` depuis `app/socle`. Écrire d'abord le test qui échoue, puis le code. Chaque commit doit compiler.
4. Attendre que le workflow « DMG Mac » soit vert, puis regarder sa capture d'écran.
5. Faire vérifier le lot par un sous-agent neuf, qui n'a pas écrit le code. Il reçoit les deux carnets, la branche et le DMG, et cherche ce qui ne marche pas.
6. Noter dans `SUIVI.md` une ligne par exigence : validé avec sa preuve (test, mesure ou capture), refusé, ou à juger par l'utilisateur. Une exigence sans preuve n'est pas validée.
7. Corriger ce qui est refusé, puis fusionner la branche dans `app/socle` et passer au lot suivant.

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
