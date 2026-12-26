# Carnet de specs technique

On part de darktable 5.8.0. On garde son moteur, on ajoute nos écrans et nos outils de retouche. La recherche automatique des poussières se teste en premier, sur de vraies photos, car c’est le plus gros risque.

## Graphe de développement

Après le socle, l’essai des poussières et le cadre de l’app ne dépendent pas l’un de l’autre. Les numéros donnent l’ordre conseillé, sauf l’import (9), à faire avant les albums (8).

Une flèche veut dire « il faut finir ceci avant ».

```mermaid
graph TD
  L0[0. Socle] --> L1[1. Essai poussières]
  L0 --> L2[2. Cadre de l'app]
  L2 --> L3[3. Retouche]
  L2 --> L5[5. Réglages]
  L2 --> L9[9. Import et tri]
  L1 --> L4[4. Revue des défauts]
  L3 --> L4
  L3 --> L6[6. Masques et peau]
  L5 --> L6
  L5 --> L7[7. Presets Lightroom]
  L5 --> L10[10. Copier et versions]
  L9 --> L8[8. Albums et export]
  L4 --> L11[11. Finition]
  L6 --> L11
  L7 --> L11
  L10 --> L11
  L8 --> L11
```

## Les 12 lots

Chaque lot se termine par une version Mac à essayer. La façon de valider est dans [LISEZMOI.md](LISEZMOI.md). La taille est une estimation relative, pas une durée.

| Lot | Ce qu’on fait | Preuve de fin | Taille |
| --- | --- | --- | --- |
| 0. Socle | Compiler darktable 5.8.0 pour Mac sur GitHub, avec une bibliothèque séparée | Le DMG s’ouvre, des photos s’affichent, les tests d’origine passent | Moyenne |
| 1. Essai poussières | Programme de recherche des défauts, sans interface | Résultat mesuré sur 20 RAW et 20 scans libres de droits | Grande |
| 2. Cadre de l’app | Nouveau thème, barre d’outils, panneaux gauche et droit | On passe de la bibliothèque au développement comme dans le prototype | Grande |
| 3. Retouche | Panneau gomme : correcteur, clone, taille, contour, opacité | Tu retouches une vraie photo du début à la fin | Grande |
| 4. Revue des défauts | Bouton de recherche, revue au clavier, planche de contrôle, série de photos | Une photo poussiéreuse nettoyée sans placer un seul cercle à la main | Moyenne |
| 5. Réglages simples | Lumière, couleur, effets, détail, optique, géométrie | Chaque curseur du prototype agit sur l’image | Grande |
| 6. Masques et peau | Sujet, objet, pinceau, dégradés, lissage de peau | Un portrait retouché, texture de peau conservée | Grande |
| 7. Presets Lightroom | Lecture des fichiers `.xmp` et `.lrtemplate` | 20 de tes presets s’appliquent et 20 photos Lightroom sont reprises, avec la liste de ce qui manque | Moyenne |
| 8. Albums et export | Albums, clic droit, export de l’album entier | Un album exporté en un clic | Moyenne |
| 9. Import et tri | Import, notes, drapeaux, filtres | Une carte importée puis triée au clavier | Moyenne |
| 10. Copier et versions | Copier les réglages, versions, historique, avant/après | Un réglage copié sur 50 photos, puis annulé | Petite |
| 11. Finition | Vitesse, raccourcis, impression, installation sur Mac | Une semaine d’usage réel sans perte ni blocage | Moyenne |

## Architecture

On ne réécrit pas le traitement d’image. On ajoute notre interface et trois calculs, dans des fichiers séparés, pour pouvoir suivre les mises à jour de darktable.

À écrire : l’interface · Bibliothèque · albums, tri, import, export · Développement · réglages, masques, presets · Retouche · gomme, revue des défauts\
À écrire : les calculs, sans interface · Albums · ordre, export complet · Presets Lightroom · lecture et conversion · Recherche des défauts · poussières, taches, peau\
Gardé de darktable : le moteur · Import et export · lecture RAW, tâches de fond · Modules d’image · environ 100 traitements · Masques et retouche · formes, correction, IA locale\
Sur ton Mac : les données · Photos d’origine · jamais modifiées · Base de l’app · réglages, albums, versions · Fichiers .xmp · copie des réglages

- **Langage.** C et GTK 3, comme darktable. L’apparence passe par un thème CSS dans `data/themes`.
- **Panneaux.** Chaque panneau est un nouveau fichier dans `src/libs`, l’emplacement prévu par darktable.
- **Calculs.** Ils ne connaissent pas l’interface. On peut donc les tester seuls, en ligne de commande.
- **Panneaux d’origine.** Ils restent accessibles dans un mode « avancé », utile tant que les nôtres ne couvrent pas tout.
- **Fichiers d’origine modifiés.** On en touche le moins possible et on tient la liste à jour dans le dépôt.

## Retouche et recherche des défauts

La correction existe déjà dans darktable, la recherche automatique reste à écrire. Le module [retouch.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/iop/retouch.c) sait corriger, cloner, flouter et remplir. On lui donne un panneau clair et on calcule les cercles à sa place.

### Le trajet d’une poussière

1. **Automatique.** On calcule l’image telle qu’elle arrive au module de retouche.
2. **Automatique.** On repère les petites taches qui tranchent avec leur voisinage, à plusieurs tailles, avec les ondelettes de `src/common/dwt.c`.
3. **Automatique.** On écarte les détails réels selon la taille, la forme, le contraste et la texture autour. Chaque tache reçoit un score.
4. **Automatique.** On choisit une zone source propre à proximité.
5. **Manuel.** Tu vois les cercles proposés, tu en refuses, tu en ajoutes, puis tu valides.
6. **Automatique.** Les cercles validés deviennent des retouches darktable normales, modifiables ensuite.

### Règles

- **Rien n’est corrigé sans ta validation.** Le curseur de sensibilité change les propositions, jamais l’image.
- **300 formes par passe.** C’est la limite du module (`RETOUCH_NO_FORMS`). Au-delà, on ouvre une deuxième passe, sans couper la liste.
- **Position stable.** La retouche passe avant le recadrage, mais après la correction optique. Les positions sont converties avec `dt_dev_distort_backtransform_plus`.
- **Écriture.** On reprend la méthode de `_add_retouch_hist()` dans [lightroom.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/develop/lightroom.c#L1530), qui transforme déjà des taches Lightroom en retouches darktable.
- **Une seule annulation.** Valider 80 cercles compte comme une action.

### Poussière du capteur

Une poussière du capteur tombe au même endroit sur plusieurs photos. On compare donc les positions sur une série du même boîtier, puis on propose la correction sur toute la série. Chaque photo garde sa propre zone source.

### Poussière d’un scan de film

Les scans sont des fichiers importés comme les autres. La recherche y repère aussi les poils et les rayures, clairs ou sombres, corrigés le long de leur tracé. Elle ne se copie pas sur la série, car la poussière change de place à chaque vue. Le grain est protégé.

### Peau

Même recherche, limitée à la peau, avec des seuils plus doux. Le lissage travaille sur les tons et conserve la texture fine. Aucune forme du visage n’est modifiée.

## Les autres fonctions

Presque tout s’appuie sur du code existant. Le travail porte surtout sur l’interface et les raccourcis entre fonctions.

| Fonction | On réutilise | On écrit |
| --- | --- | --- |
| Lumière | `exposure`, `sigmoid`, `toneequal` | Un panneau unique avec les curseurs du prototype |
| Couleur | `temperature`, `colorbalancergb`, `colorequal` | Balance, vibrance, saturation, mélangeur par couleur |
| Effets et détail | `bilat`, `diffuse`, `hazeremoval`, `vignette`, `grain`, `sharpen`, `denoiseprofile` | Texture, clarté, voile, netteté et bruit au même endroit |
| Optique et géométrie | `lens`, `ashift`, `crop` | Recadrage direct sur l’image |
| Masques | `src/develop/masks`, `src/common/ai/segmentation.h` | Choix automatique du sujet et du ciel, repérage de la peau |
| Presets Lightroom | Conversions de `lightroom.c`, styles darktable | Lecture d’un preset seul, `.lrtemplate`, rapport de conversion |
| Albums | Mots-clés de `src/common/tags.h` | Panneau Albums, ordre des photos, menu clic droit |
| Export d’album | `dt_control_export()` | Choix Tirage, Web et Archive, dossier au nom de l’album |
| Copier et versions | `src/common/history.h`, `src/libs/duplicate.c` | Choix des réglages à copier, noms des versions |

- **Albums.** Un album est un mot-clé rangé sous `albums`. Supprimer un album ne supprime aucune photo.
- **Export.** Il prend toutes les photos de l’album, sans sélection. Un fichier déjà présent n’est jamais écrasé en silence.
- **Presets.** Le rendu sera proche, pas identique, car les calculs d’Adobe sont différents. Les profils et tables de couleurs Adobe ne sont pas repris.
- **Objet par IA.** Le moteur est désactivé par défaut (`USE_AI`), on l’active à la compilation. Le modèle est téléchargé à part, puis tourne sur ton Mac.

* **Reprise de Lightroom.** Tu exportes tes albums en « Original » avec leurs réglages. L’app recrée un album par dossier et donne un bilan par photo. C’est dans le lot 7, avec les presets.

## Données et sécurité des photos

Les fichiers photo d’origine ne sont jamais modifiés. Les réglages vont dans la base de l’app et dans un petit fichier `.xmp` à côté de chaque photo.

- **Bibliothèque séparée.** L’app utilise son propre dossier de réglages et son propre cache. Un darktable déjà installé n’est pas touché.
- **Même format que darktable.** On garde la base en version 57 sans ajouter de table. Tes retouches restent lisibles par darktable 5.8.0.
- **Attention aux `.xmp`.** Lightroom et darktable peuvent écrire à côté de la même photo. Les essais se font donc sur une copie de tes photos.
- **Sauvegarde.** La base est copiée avant chaque mise à jour de l’app.
- **Photos de test.** Aucune photo n’entre dans ce dépôt. Le jeu de test est libre de droits et se télécharge à part. Les photos personnelles ne quittent jamais le Mac de leur propriétaire.

## Tests et vitesse

Le test qui compte le plus est la recherche des poussières sur 20 RAW et 20 scans libres de droits, où les vrais défauts sont marqués et relus. Les objectifs sont ceux du carnet design, rien n’est encore mesuré.

| Ce qu’on vérifie | Objectif | Comment |
| --- | --- | --- |
| Poussières de capteur | 9 sur 10 trouvées, au plus 3 fausses alertes par photo | Marques relues sur 20 RAW |
| Poussières de scan | 8 sur 10 trouvées, au plus 1 fausse alerte pour 5 vraies | Marques relues sur 20 scans |
| Scan propre avec grain | Au plus 5 fausses alertes | Comptage |
| Corrections invisibles | 19 sur 20 non repérées à 100 % | Toi, sans savoir où elles sont |
| Position des corrections | Écart de 1 pixel au plus | Avec et sans recadrage, rotation, correction optique |
| Réaction d’un curseur | Moins de 0,1 seconde | Mesure sur un Mac Apple Silicon |
| Moteur d’image inchangé | Rendu identique à darktable 5.8.0 | Mêmes photos exportées par les deux versions |
| Originaux intacts | Empreinte des fichiers identique avant et après | Mesure automatique |

- **À chaque changement :** tests unitaires, dans la structure `cmocka` de darktable.
- **À chaque lot :** rendu de photos de référence avec `darktable-cli`, vérification indépendante, puis essai dans l’app.
- **Aperçu réduit.** La première recherche est rapide mais rate les petites taches. En gros plan, l’app relance donc en taille réelle sur la zone visible.
- **Cache.** Si l’optique ou la géométrie change, le résultat gardé en mémoire peut être décalé. Il passe « À recalculer » et se refait avant l’export.

## Risques

| Risque | Ce qu’on fait |
| --- | --- |
| La recherche confond poussières et vrais détails | Lot 1 avant l’interface. Si le seuil n’est pas atteint, la retouche reste manuelle et assistée |
| L’interface GTK ne permet pas tout le prototype | Le lot 2 teste d’abord les panneaux et le menu clic droit |
| Les mises à jour de darktable cassent le fork | Nos ajouts restent dans des fichiers séparés |
| L’app n’est pas signée par un compte développeur Apple | macOS demande une autorisation à la première ouverture |

## À décider

- [ ] Nom de l’app
- [ ] Boîtier de référence et série du même boîtier pour tester la correction en série

## Hors du projet

Scanner, dossier surveillé, synchronisation cloud, version mobile, tri par IA, panorama, reconnaissance des visages, flou d’arrière-plan et retouche générative.

## Sources

Lu dans le code de darktable 5.8.0.

- [Module de retouche](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/iop/retouch.c)
- [Import Lightroom](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/develop/lightroom.c)
- [Interface des panneaux](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/libs/lib_api.h)
- [Mots-clés](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/common/tags.h)
- [Options de compilation](https://github.com/darktable-org/darktable/blob/release-5.8.0/DefineOptions.cmake)
- [Compilation sur Mac](https://github.com/darktable-org/darktable/blob/release-5.8.0/packaging/macosx/BUILD_hb.txt)
- [Carnet de specs design](DESIGN.md)
