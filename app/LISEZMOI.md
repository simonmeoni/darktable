# App photo construite sur darktable

Ce fork part de darktable 5.8.0. Il garde son moteur et ajoute une interface plus simple, avec la retouche en premier : poussières, taches, peau. Il n'est pas lié au projet darktable et suit la même licence, GPL-3.0.

- [DESIGN.md](DESIGN.md) : les écrans, les gestes, les objectifs
- [maquette.html](maquette.html) : la maquette à ouvrir dans un navigateur
- [TECHNIQUE.md](TECHNIQUE.md) : le graphe des 12 lots, l'architecture, les tests
- [SUIVI.md](SUIVI.md) : où on en est
- [AMELIORATIONS.md](AMELIORATIONS.md) : ce qui reste à améliorer

## Mode projet, depuis la version 1.1

Les 12 lots sont finis. L'app s'améliore maintenant par petites étapes, décidées par l'utilisateur. Cette partie passe avant « Règles pour la session qui code », qui raconte la construction des lots. Les « Limites » plus bas valent toujours.

Lui parler en français simple, court, sans détail technique. Il juge l'app, pas le code.

### Une amélioration

1. Partir de `app/socle` à jour. Lire `AMELIORATIONS.md`, prendre **un seul sujet**, celui que l'utilisateur demande, sinon lui proposer le plus gênant. S'il touche au dessin d'un écran, dire en deux phrases ce qui va changer avant de coder. Modèle : Lightroom.
2. Regarder l'écran concerné avant, coder, regarder après :

   ```bash
   app/atelier.sh voir                                   # visite : tous les écrans
   app/atelier.sh voir "show photo" "tool reglages" "image avant"
   ```

   Ouvrir les images et les regarder vraiment. Cliquer comme l'utilisateur (`mouse`, `drag`, `type`), pas seulement lire l'état. Recommencer jusqu'à ce que ce soit juste.
3. Écrire ou corriger le test de ce qui change, puis lancer **seulement les tests de la partie touchée** : `app/atelier.sh tester lot5 lot12`.
4. Committer sur `app/socle` et pousser, si la session en a le droit ; sinon sur sa propre branche, et le dire. Mettre la ligne d'`AMELIORATIONS.md` à « à essayer ».
5. Envoyer à l'utilisateur une capture avant et une après, et une ou deux phrases. Lui seul fait passer une ligne à « validé ».

Une seule session modifie `app/socle` à la fois.

### L'utilisateur essaie sur son Mac

Dans une session Claude ouverte sur son Mac, il dit « lance-la sur ma machine » :

```bash
app/atelier.sh essayer
```

La commande récupère `app/socle`, compile ce qui a changé et ouvre l'app. La première fois, elle installe les bibliothèques avec Homebrew, ce qui est long. La version d'essai a sa bibliothèque et ses réglages à elle, dans `darktable-retouche-essai`. Mais les `.xmp` s'écrivent à côté des photos : conseiller d'essayer sur une copie d'un dossier.

`voir` marche aussi sur Mac, sans `type` ni `drag`. Une session cloud ne peut pas agir sur son Mac, sauf si `list_computer_folders` propose un dossier.

### Sortir une version

Seulement quand l'utilisateur le demande, d'habitude après 5 à 10 améliorations validées : une version est un DMG fabriqué par GitHub, une seule fois.

1. `app/atelier.sh tester tout`, puis corriger. Mettre `SUIVI.md` à jour.
2. L'utilisateur publie la version `app-v1.2` depuis `app/socle` dans l'onglet Releases : une session ne peut ni pousser de tag ni modifier une version.
3. Suivre « DMG Mac ». « The job was not acquired by Runner » : aucun Mac libre, rien n'est compté, relancer le même passage une fois par heure au plus, car chaque échec envoie un mail. Un échec après la compilation : demander avant de relancer.
4. Envoyer le DMG à l'utilisateur, qui le dépose dans la version.

Sans Mac libre, `.ci/dmg-local.sh` fabrique le DMG sur le Mac de l'utilisateur.

### S'arrêter et demander

- ajouter une dépendance, changer le format de la base, enlever une fonction ;
- trois approches n'ont rien donné ;
- la demande peut se comprendre de deux façons qui donnent deux écrans différents.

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

1. Tous les tests passent sous Linux, et le code est relu avec les règles du compilateur du Mac. Le DMG ne se fabrique plus à chaque lot, mais seulement sur un tag de version `app-v…`.
2. Un agent neuf, qui n'a pas écrit le code, vérifie le lot avec les deux carnets et cherche ce qui ne marche pas.
3. `SUIVI.md` reçoit une ligne par exigence : validé avec sa preuve (test, mesure ou capture), refusé, ou à juger par l'utilisateur. Une exigence sans preuve n'est pas validée.
4. Les branches sont fusionnées une par une dans `app/socle`. Après chaque fusion, on recompile et on relance les tests.

On n'attend pas l'utilisateur entre deux lots. Il reçoit la liste de ce qui reste à juger, et le lien du DMG seulement pour la version finale. Ses retours passent avant le lot suivant.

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
