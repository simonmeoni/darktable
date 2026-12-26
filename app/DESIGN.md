# Carnet de specs design

La photo au centre, une barre d’icônes de chaque côté, un seul panneau ouvert à la fois. La maquette à essayer est dans [maquette.html](maquette.html).

## On reprend la logique de Lightroom, et on va plus loin en retouche

Écrans de Lightroom observés : Modifier, Préréglages, Recadrer, Supprimer, Masquage, albums et grille. Versions, Infos, Importer, Exporter et Comparer n'ont pas été ouverts : ces écrans sont une proposition.

### On garde

- Fond presque noir, sans couleur.
- Outils à droite, organisation à gauche, vues et notes en bas.
- Histogramme toujours visible, œil sur chaque section.
- Albums rangés dans des dossiers.

### On fait mieux

- Chaque tache trouvée se voit, se refuse et se reprend.
- Les scans de film ont leur propre recherche.
- La copie sur une série passe par un contrôle photo par photo.
- Les presets importés donnent un bilan, réglage par réglage.

### On retire

- Cloud, partage, communauté, tutoriels, notifications.
- Tri par IA, personnes, panorama.
- Tout ce qui est génératif.
- Fenêtres d'accueil et visites guidées.

Icônes, textes et nom seront originaux. On n'utilise ni logo, ni police, ni image, ni preset d'Adobe.

## Cinq zones qui ne bougent jamais

| Zone | Taille | Contenu |
| --- | --- | --- |
| Barre du haut | 46 px | Recherche, annuler, rétablir, exporter |
| Barres d’icônes | 48 px chacune | Gauche : importer, albums, filtres, raccourcis. Droite : les outils |
| Panneau de droite | 300 px, réglable de 270 à 380 | Histogramme, prise de vue, outil ouvert |
| Bande de photos | 74 px, réglable | Photos de l’album, masquable |
| Barre du bas | 46 px | Vues, notes, drapeaux, zoom, avant / après ; en grille : tri et taille des vignettes |

- Fenêtre minimale : 1180 × 740 px. En dessous de 1400 px, ouvrir un panneau à droite replie les albums, avec un bouton pour les rouvrir.
- Recliquer sur l'icône active ferme le panneau. `F` ne laisse que la photo ; la touche Tab reste réservée au déplacement entre les boutons.
- Chaque panneau garde son défilement et ses sections ouvertes d'une photo à l'autre.
- Un point sur une icône indique que l'outil a servi sur cette photo.

## Du gris neutre, une seule couleur

Le corail signale une seule famille de choses : l'élément sur lequel tu agis (tache choisie), un résultat à recalculer, une erreur. Il ne sert ni aux masques, ni au contour de la touche Tab, ni à la décoration.

- Fond photo : `#151515`
- Panneaux : `#1c1c1c`
- Cartes : `#121212`
- Survol : `#2d2d2d`
- Rails : `#4d4d4d`
- Texte discret : `#a6a6a6`
- Texte : `#e4e4e4`
- Actif : `#dbdbdb`
- Attention : `#ff7a5c`

### Texte

- Police du système. Réglages 13 px, sections 14 px, titre du panneau 15 px.
- Chiffres à largeur fixe, signe et virgule : + 0,25.
- Contraste minimal : 4,5 pour 1.

### Curseur

- Rail de 3 px, rempli depuis la valeur d'origine.
- La valeur se tape au clavier. Double-clic : retour à l'origine.
- Rail coloré seulement pour la température, la teinte et les couleurs.

### Repères sur la photo

- Blanc cerclé de noir, lisible sur tout fond.
- Ils disparaissent pendant le geste. `H` les cache.
- Zone d'un masque : rouge, vert, bleu ou blanc, au choix.

## La retouche passe en premier

Trois outils à la main, une recherche automatique, une revue rapide. Rien n'est corrigé sans avoir été montré, et le nombre annoncé est le nombre corrigé.

| Outil | Ton geste | Ce que fait l’app | Ensuite |
| --- | --- | --- | --- |
| Effacer | Tu peins l’objet | Choisit une source et reconstruit le fond | « Autre source » propose une variante |
| Corriger | Clic ou trait | Copie la texture et raccorde la lumière sur les bords | Tu glisses la correction ou sa source |
| Cloner | Clic ou trait | Copie à l’identique | Tu glisses la source où tu veux |
| Chercher | Un bouton, une sensibilité | Entoure ce qu’elle croit être un défaut | Tu refuses d’un clic, ou tu revois une à une |
| Corriger les N | Un bouton | Corrige exactement les taches non refusées, fausses alertes comprises | Chaque correction se reprend ou se supprime |
| Pinceau | `Option` + molette : taille | Deux cercles : le bord et la partie pleine | `Maj` + molette : douceur du bord, dans l’app |

### Cinq gestes qui font la différence

1. **Revue au clavier.** `N` centre la tache suivante en gros plan. `Entrée` corrige, `Retour arrière` refuse, et on avance. Compteur « 4 / 27 ». À la fin, le zoom et la position d'avant reviennent.
2. **Comparer une seule tache.** `V` maintenu montre la photo sans cette correction.
3. **Source à la volée.** On glisse le rond blanc, le résultat suit. `/` propose une autre source.
4. **Balayage.** Photo zoomée, `Espace` avance d'un écran, en serpentin. Une petite carte montre ce qui a été vu.
5. **Planche de contrôle.** Toutes les corrections côte à côte, avant et après, les moins sûres en premier. Clic pour refuser, `Maj` + clic pour une plage.

### Poussières de capteur

- Taches sombres et floues, au même endroit du capteur d'une photo à l'autre.
- « Appliquer à la série… » : choix des photos, contrôle avant et après, puis « Appliquer à N photos ». Une seule annulation défait tout.
- Les positions sont stockées sur l'image brute, avant recadrage et rotation.
- La source est recalculée sur chaque photo.

### Poussières de scan

- Claires, sombres ou les deux.
- Points, poils et rayures, avec leur nombre et une taille minimale.
- Un poil ou une rayure se corrige le long de son tracé, pas avec un gros rond.
- « Protéger le grain » est actif au départ. Le grain vient de la source et n'est jamais lissé.
- Pas de copie sur la série : la poussière change de place à chaque vue.

### Voir les défauts

- `A` affiche tout défaut en blanc sur gris, qu'il soit clair ou sombre. « Seuil » dose l'affichage.
- Les bords du décor ressortent aussi : c'est une aide pour l'œil, pas une détection.
- Avant / après compare avec l'original, ou seulement sans la retouche.

### Raccourcis de calcul et leurs risques

- **Recherche sur une image réduite :** rapide, mais rate les petites taches. En gros plan, l'app relance en pleine taille sur la zone visible.
- **Résultat gardé en mémoire :** faux si l'optique change ensuite. Il passe « À recalculer » et se refait avant l'export.
- **Limite de 300 corrections :** elle existe dans darktable, par passe de retouche. Au-delà, l'app ajoute une passe et l'affiche : « 312 taches, 2 passes ». Aucune tache n'est laissée de côté en silence. La vitesse à plusieurs passes reste à mesurer.

## La peau reste de la peau

### Boutons

- Même parcours que les poussières : chercher, revoir, corriger.
- Clic droit, « Toujours garder » : un grain de beauté n'est plus jamais proposé sur cette photo.
- Cicatrices et grains de beauté sont proposés avec une sûreté basse, jamais corrigés d'office.

### Lisser

- Départ à 0, jamais appliqué par « Auto ».
- « Taille des taches adoucies » choisit ce qui est uni.
- « Garder la texture » remet le grain de peau par-dessus. Départ : 75.

### Zone

- La peau est repérée seule ; yeux, bouche et cheveux sont exclus.
- « Afficher la zone de peau » permet de vérifier.
- Dans l'app, la zone se corrige au pinceau, comme un masque. Ce point n'est pas dans la maquette.

## Les réglages, avec leurs limites et leur départ

| Section | Réglages | Limites | Départ |
| --- | --- | --- | --- |
| Profil | Neutre, Éclatant, Portrait, Film doux | Liste | Neutre |
| Lumière | Exposition | ± 4 IL, pas de 0,05 | 0 |
| Lumière | Contraste, hautes lumières, ombres, blancs, noirs | ± 100 | 0 |
| Courbe | Points libres ; rouge, vert et bleu séparés dans l’app | 16 points | Droite |
| Couleur | Température, avec pipette | 2 500 à 10 000 K | Valeur de l’appareil |
| Couleur | Teinte, vibrance, saturation | ± 100 | 0 |
| Mélangeur | 8 couleurs : teinte, saturation, luminosité | ± 100 | 0 |
| Étalonnage | Ombres, tons moyens, hautes lumières : teinte et force | 0 à 360°, 0 à 100 | 0 |
| Effets | Texture, clarté, voile, vignetage ; grain | ± 100 ; 0 à 100 | 0 |
| Détail | Netteté ; bruit | 0 à 150 ; 0 à 100 | Selon l’appareil |
| Optique | Objectif, franges colorées | Oui ou non | Oui |
| Recadrer | Format, redresser, perspective, retourner | ± 15° ; ± 100 | Format d’origine |

- « Auto » ne touche qu'à Lumière et à Vibrance. « N&B » garde tes couleurs en réserve : le désactiver les rend.
- « Copier les réglages » exclut toujours le cadre, la retouche et les masques.
- Les modules darktable restent accessibles par un lien en bas du panneau. Un réglage changé là-bas affiche « Réglé dans darktable » à côté du curseur.

## Des masques qu'on voit et qu'on combine

### Créer

- Sujet, Ciel, Fond : un clic.
- Objet : clic sur l'objet.
- Pinceau : on peint. Dégradés : on glisse, puis on déplace les poignées.
- Plage de lumière : deux valeurs. Plage de couleur : à ajouter dans l'app.

### Combiner

- Ajouter, Soustraire, Croiser, Inverser.
- Plusieurs masques par photo, chacun avec son œil et son nom.
- « Afficher la zone », avec la couleur de ton choix.

### Régler

- Exposition, contraste, hautes lumières, ombres, température, saturation, texture, clarté.
- Un masque calculé (sujet, ciel) suit la photo si on colle les réglages ailleurs : il est refait, pas copié.

## Importer, trier, ranger

| Écran | Ce qu’il fait | Règle importante |
| --- | --- | --- |
| Importer | Source, vignettes à cocher, copier ou laisser sur place, dossier, album, préréglage, deuxième copie | Les photos déjà importées sont grisées. « Tu peux éjecter la carte » n’apparaît qu’après vérification des fichiers |
| Capture connectée | Dans Importer : boîtier branché, les photos arrivent dans l’album choisi avec le préréglage choisi | Si le câble lâche, rien de reçu n’est perdu |
| Grille | Clic : choisir. `Cmd` et `Maj` : plusieurs. Double-clic : ouvrir | Échap ramène au même endroit de la grille |
| Trier | Notes, retenue, rejetée ; « Avancer après une note » | Une photo rejetée est grisée, jamais supprimée |
| Filtrer | Note, drapeau, modifiée, RAW ou scan ; tri par nom, note ou ordre de l’album | Un filtre actif allume son icône |
| Albums | Dossiers d’albums, « Nouvel album », ordre à la main pour une série de tirages | Une photo peut être dans plusieurs albums sans être copiée |
| Fusion HDR | Dès deux photos choisies | Crée un nouveau fichier, garde les originaux |
| Versions | Enregistrer, nommer, comparer, revenir ; historique de la session | Revenir en arrière est une étape annulable |

### Le menu d'un album

- Clic droit sur l'album, ou bouton **⋯** à côté de son nom.
- Exporter en Tirage, Web ou Archive, choisir les réglages, renommer, supprimer.
- Supprimer un album ne supprime jamais ses photos.
- Dans la grille, « Retirer de l'album » enlève les photos choisies de l'album seulement.

## Venir de Lightroom sans tout perdre

Voici ce qui peut passer pour une bibliothèque rangée en albums et en dossiers. Rien n'a encore été essayé sur de vraies photos.

| Élément | Passe ? | Comment |
| --- | --- | --- |
| Photos originales | Oui | Fichiers exportés en « Original » |
| Albums et dossiers | En partie | Un dossier exporté devient un album ; l’ordre à la main est à refaire |
| Notes, mots-clés, lieu | Oui | Lus dans le fichier `.xmp` de la photo |
| Recadrage, exposition, noirs, courbe, couleurs, virage, grain, clarté | Approché | [lightroom.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/develop/lightroom.c) les lit déjà, photo par photo |
| Taches retirées | En partie | Les ronds simples sont lus ; les traits et l’effacement récent sont à tester |
| Autres réglages | À écrire | Même traduction que les presets |
| Masques automatiques | Non | À recréer avec nos masques |
| Versions, retouche générative | Non | Exporter une image finie si tu y tiens |

- **Toi :** exporter depuis Lightroom les originaux avec leurs réglages, album par album.
- **L'app :** lire le dossier, recréer un album par dossier, donner un bilan par photo.
- Lightroom reste installé et intact tant que tu n'as pas validé le résultat.

## Tes presets s'importent, avec un bilan honnête

Un preset Lightroom est un fichier `.xmp` : une liste de réglages en texte lisible. L'ancien format est `.lrtemplate`. La maquette lit déjà les deux : tu peux lui donner un de tes fichiers. Son rendu est approximatif et ne présage pas de celui de l'app.

| Réglage du preset | Résultat attendu | Déjà lu par darktable 5.8, par photo |
| --- | --- | --- |
| Exposition, noirs, clarté | Repris | [Oui](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/develop/lightroom.c#L880) |
| Mélangeur de couleurs, virage partiel | Repris | [Oui](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/develop/lightroom.c#L1068) |
| Courbe, grain, vignetage | Repris | [Oui](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/develop/lightroom.c#L1325) |
| Contraste, blancs, vibrance, saturation, température, teinte | Repris, échelle à calibrer | Non, à écrire |
| Hautes lumières, ombres, texture, voile, étalonnage, netteté, bruit | Approché | Non, à écrire |
| Masques du preset | Ignoré, puis refait avec nos masques | Non, à écrire |
| Profils Adobe, flou d’arrière-plan | Ignoré | Non |

### Règles

- Un preset ne change que les réglages qu'il contient. Il ne touche ni au cadre, ni à la retouche, ni aux masques.
- Survol : aperçu sans rien modifier. « Intensité » de 0 à 200 %.
- Un doublon est renommé, jamais remplacé.

### Automatique

- Lecture, traduction, bilan : repris, approché, ignoré, et pourquoi.
- Un fichier abîmé est signalé, les autres passent.
- Une copie du fichier d'origine est gardée.

### À la main

- Dans Lightroom : clic droit sur le preset ou son groupe, puis Exporter. Chemin à confirmer dans ta version.
- Décompresser les packs achetés.
- Comparer le rendu de tes favoris avec Lightroom.

Risque : si la traduction s'améliore plus tard, les photos déjà traitées gardent l'ancienne version.

## Exporter pour le mur, pour l'écran, pour garder

| Réglage | Tirage | Web | Archive |
| --- | --- | --- | --- |
| Format | TIFF 16 bits ou JPEG 95 | JPEG 85 | TIFF 16 bits et réglages `.xmp` |
| Taille | En cm et en dpi | Grand côté en pixels | Taille d’origine |
| Couleur | Profil du papier, ou Adobe RGB | sRGB | ProPhoto RVB |
| Netteté de sortie | Selon papier mat ou brillant | Écran | Aucune |
| En plus | Marges, épreuve à l’écran | Retrait du lieu, titre et auteur seulement | Contrôle du fichier après écriture |

### Un album entier, sans rien sélectionner

- Clic droit sur l'album, puis le format : l'export part tout de suite avec les réglages de ce format.
- Toutes les photos de l'album partent, même si un filtre en cache certaines à l'écran.
- Elles arrivent dans `Exports / nom de l'album`. L'avancement s'affiche et tu peux continuer à travailler.
- « Choisir les réglages… » ouvre la fenêtre complète, avec une option pour numéroter selon l'ordre de l'album.
- Si une photo échoue, les autres continuent. Le message final donne la liste des échecs.

- La fenêtre affiche toujours le nombre de photos, un exemple de nom et le poids estimé.
- « Épreuve à l'écran » simule le papier et signale les couleurs non imprimables. Elle demande le profil ICC de ton labo ou de ton papier, et un écran calibré.
- Un fichier existant n'est jamais remplacé : l'app ajoute un numéro.
- Impression directe : l'écran d'impression de darktable, habillé avec notre style.

## L'app dit toujours où elle en est

| Situation | Message | Comportement |
| --- | --- | --- |
| Recherche en cours | « Recherche des poussières… » | Progression et bouton Arrêter ; les réglages restent utilisables |
| Rien trouvé | « Rien trouvé. Augmente la sensibilité ou peins à la main. » | La sensibilité reste affichée |
| Source douteuse | « À vérifier » | La correction passe en tête de la planche de contrôle |
| Résultat dépassé | « À recalculer » en corail | L’ancien résultat reste visible ; recalcul au clic et avant l’export |
| Fichier absent | « Original introuvable » | Bouton Retrouver ; réglages conservés |
| Disque plein pendant l’import | « Il manque 3,2 Go. Rien n’a été effacé de la carte. » | Reprise là où l’import s’est arrêté |
| Calcul impossible | « La retouche n’a pas abouti » | Photo inchangée, bouton Réessayer, détail copiable |
| Export terminé | « 24 photos exportées » | Ouvrir le dossier ; les échecs sont listés à part |

## Trier, revoir et exporter sans la souris

Les notes utilisent la rangée des chiffres sans `Maj`, y compris sur un clavier AZERTY. Peindre et glisser demandent la souris ou un stylet. Toutes les touches seront modifiables. Dans la maquette, clique d'abord dedans pour activer le clavier.

| Action | Touche |
| --- | --- |
| Grille / photo | `G` `D` |
| Réglages | `E` |
| Retouche | `T` |
| Masques | `M` |
| Recadrer | `C` |
| Photo précédente / suivante | `←` `→` |
| Zoom sur le détail | `Z` |
| Se déplacer dans la photo | `Espace + glisser` |
| Balayer la photo zoomée | `Espace` |
| Tache suivante | `N` |
| Corriger / refuser la tache | `Entrée` `Retour arrière` |
| Autre source | `/` |
| Voir sans cette correction | `V maintenu` |
| Voir l’original | `O maintenu` |
| Visualiser les taches | `A` |
| Cacher les repères | `H` |
| Taille du pinceau | `Option + molette` |
| Avant / après | `Y` |
| Note | `0` `à` `5` |
| Retenir / rejeter / enlever | `P` `X` `U` |
| Photo seule à l’écran | `F` |
| Annuler / rétablir | `Cmd Z` `Cmd Maj Z` |
| Copier / coller les réglages | `Cmd Maj C` `Cmd Maj V` |
| Masques : objet, pinceau, dégradés | `S` `B` `L` `R` |

## Ce qui existe déjà et ce qu'il faut écrire

Vérifié dans le code de darktable 5.8.0. « Existe » veut dire que le calcul est là : l'écran, lui, est toujours à refaire. La suite est dans le [carnet technique](TECHNIQUE.md).

| Fonction | État | Base dans darktable |
| --- | --- | --- |
| Corriger, cloner, flouter, passes multiples | Existe | [retouch.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/iop/retouch.c#L44), 300 formes par passe |
| Masques : pinceau, dégradés, objet, combinaisons | Existe | [masks.h](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/develop/masks.h#L40) |
| Impression, marges, profils papier | Existe | [print.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/views/print.c) et [print_settings.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/libs/print_settings.c) |
| Épreuve à l’écran, couleurs hors papier | Existe | [darkroom.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/views/darkroom.c#L1253) |
| Inversion des négatifs scannés | Existe | [negadoctor.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/iop/negadoctor.c#L139), prévu pour les scans de film |
| Exporter un album en un clic | À adapter | L’export existe et reçoit une liste de photos ([export.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/libs/export.c#L450)) ; il reste à lui donner l’album et à écrire le menu |
| Capture connectée, fusion HDR | Existe | [tethering.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/views/tethering.c) et [control_jobs.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/control/jobs/control_jobs.c#L2229) |
| Lumière, couleur, courbe, effets, détail, optique | À adapter | Modules existants, à réunir derrière des curseurs simples et à calibrer |
| Import, export, versions, albums | À adapter | [import.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/libs/import.c), [export.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/libs/export.c), [duplicate.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/libs/duplicate.c) |
| Réglages d’une photo Lightroom | À adapter | [lightroom.c](https://github.com/darktable-org/darktable/blob/release-5.8.0/src/develop/lightroom.c) |
| Sujet et ciel en un clic | À adapter | Le masque d’objet existe ; le choix automatique est à écrire |
| Recherche des poussières, poils, rayures | À écrire | Rien d’équivalent trouvé dans le module Retouche |
| Choix automatique de la source, « Autre source » | À écrire | Aujourd’hui, la source se place à la main |
| Boutons et zone de peau | À écrire | Modèle de repérage à choisir |
| Revue au clavier, planche de contrôle, série | À écrire | Nouveaux écrans |
| Presets Lightroom et bilan | À écrire | Peut réutiliser une partie de la lecture ci-dessus |

## Ce qui permettra de dire « c'est bon »

### Le jeu de test

20 photos RAW et 20 scans libres de droits. Chaque défaut est marqué et relu avant de voir le résultat de l'app. S'y ajoutent des scans propres avec du grain et des RAW sans poussière. Aucune photo n'entre dans ce dépôt.

| Test | Objectif | Qui juge |
| --- | --- | --- |
| Poussières de capteur | 9 défauts marqués sur 10 trouvés, au plus 3 fausses alertes par photo | Tes marques |
| Poussières de scan | 8 défauts marqués sur 10 trouvés, au plus 1 fausse alerte pour 5 vraies | Tes marques |
| Scan propre avec grain | Au plus 5 fausses alertes, grain protégé | Comptage |
| Corrections invisibles | 19 sur 20 non repérées à 100 %, sans savoir où elles sont | Toi, sur la planche |
| Série | 10 photos nettoyées et contrôlées en moins de 3 minutes | Chronomètre |
| Presets | 20 des tiens : aucun réglage oublié dans le bilan, rendu côte à côte avec Lightroom | Toi |
| Vitesse | Un curseur répond en moins de 100 ms sur ton Mac | Mesure |
| Tirage | Un tirage 30 × 20 cm conforme à l’épreuve à l’écran | Toi, avec ton labo |
| Sécurité | Aucun original modifié : empreinte des fichiers identique avant et après | Mesure |
| Annuler | Chaque action revient exactement à l’état d’avant | Mesure |
| Clavier | Trier, revoir les taches et exporter sans souris | Toi |

Les seuils chiffrés sont des objectifs de départ, pas des mesures. On les ajuste après le premier essai.

### Hors du projet

- Synchronisation cloud et mobile.
- Tri par IA, panorama, visages, images générées.
- Copie exacte du rendu d'Adobe.
- Thème clair en version 1.

### Après la version 1

- Import des tables de couleurs `.cube` et des fichiers `.zip`.
- Tables de couleurs tirées de Lightroom avec une mire, pour coller de plus près à un preset favori.
- Profils d'appareil `.dcp`.

### Choix retenus

- **Flou d'arrière-plan :** non.
- **Construction :** nouveaux panneaux dans darktable d'abord, app Mac séparée seulement si c'est trop lent.
- **Couleur d'attention :** corail.
- **Nom de l'app :** à trouver.
