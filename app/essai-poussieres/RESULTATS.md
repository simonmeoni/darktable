# Résultats du premier essai

**Les objectifs de détection ne sont pas atteints.** Le programme marche et ses tests
passent, mais il manque trop de défauts et donne trop de fausses alertes.

| Mesure, sur les photos de contrôle | Objectif | Obtenu | |
|---|---|---|---|
| Capteur : poussières trouvées | 9 sur 10 | 103 sur 136 (7,6 sur 10) | échec |
| Capteur : fausses alertes par photo | 3 au plus | de 0 à 8 ; 8 photos sur 10 dans l'objectif | échec |
| Scans : défauts trouvés | 8 sur 10 | 1268 sur 1985 (6,4 sur 10) | échec |
| Scans : fausses alertes pour 5 vraies | 1 au plus | 1,8 (463 en tout) | échec |
| Scan propre : fausses alertes | 5 au plus | de 6 à 221, médiane 48 ; 0 scan sur 10 dans l'objectif | échec |
| Temps par RAW | – | 2,1 s (médiane), 3,3 s au pire | |
| Temps par scan | – | 3,2 s (médiane), 4,1 s au pire | |

Temps pris sur un Mac M4, une photo à la fois, lecture du fichier comprise.

## Détail par photo de contrôle

« Douteux » : alerte tombée sur une marque douteuse, comptée ni juste ni fausse.

| RAW | poussières sûres | trouvées | fausses | sur douteux |
|---|---|---|---|---|
| 1435.RAF | 2 | 1 | 2 | 4 |
| 1785.NEF | 25 | 21 | **8** | 7 |
| 2055.DNG | 2 | 2 | 0 | 1 |
| 2852.NEF | 10 | 7 | 0 | 9 |
| 3550.iiq | 51 | 31 | 3 | 11 |
| 4229.NEF | 9 | 7 | 2 | 2 |
| 4750.CR2 | 2 | 1 | 1 | 0 |
| 5346.ARW | 33 | 32 | **6** | 21 |
| 1982.CR2 | 0 | 0 | 1 | 2 |
| 757.NEF | 2 | 1 | 0 | 1 |

« Faible » : alerte tombée sur une retouche trop pâle pour compter comme vrai défaut.

| Scan | vrais défauts | trouvés | fausses | sur faible | fausses sur le scan propre |
|---|---|---|---|---|---|
| cinestill50d_half_1 | 866 | 541 | 117 | 17 | 221 |
| cinestill800t_half_1 | 116 | 58 | 39 | 7 | 51 |
| cinestill800t_half_14 | 154 | 73 | 35 | 7 | 50 |
| cinestill800t_half_5 | 97 | 63 | 27 | 20 | 41 |
| cinestill800t_half_9 | 197 | 142 | 56 | 5 | 83 |
| gold200_135_1 | 162 | 134 | 24 | 16 | 31 |
| gold200_135_2 | 21 | 7 | 0 | 1 | 6 |
| portra400_135_1 | 29 | 26 | **133** | 1 | 137 |
| portra400_135_3 | 335 | 219 | 32 | 16 | 46 |
| superia400_135_1 | 8 | 5 | 0 | 1 | 18 |

## Changer la sensibilité ne suffit pas

Courbe tracée après la mesure, pour information. Elle n'a servi à rien choisir :
la valeur par défaut reste 0,5, fixée sur les photos de réglage.

| Sensibilité | Capteur : trouvées / 136 | fausses, pire photo | Scans : trouvés / 1985 | fausses | scan propre, médiane |
|---|---|---|---|---|---|
| 0,1 | 68 | 1 | 120 | 20 | 1,5 |
| 0,3 | 89 | 4 | 628 | 121 | 9 |
| **0,5** | **103** | **8** | **1268** | **463** | **48** |
| 0,7 | 117 | 21 | 1672 | 1263 | 122 |
| 0,9 | 122 | 54 | 1832 | 2456 | 259 |

Le premier relevé voit presque tout : 128 poussières sur 136 et 1916 défauts sur 1985.
C'est le **tri** entre vrais et faux qui bloque, pas la recherche des taches.

## Ce qui échoue

- **Nuages (1785).** Sept des huit fausses alertes sont de petits nuages sombres.
- **Ciel uni (5346).** Six creux à peine visibles, impossibles à juger à l'œil.
- **Petites poussières sur fond chargé (3550).** 20 manquées sur 51.
- **Défauts pâles des scans.** Entre 7 et 10 fois le grain, 46 % sont trouvés ;
  au-dessus de 10, 72 %.
- **Petits objets nets (portra400_135_1).** Lampadaires, coins de toit et bords de
  façade sont pris pour des défauts.
- **Pièges.** Aucun des 11 pièges marqués dans les photos de contrôle n'est signalé
  (3550, 4229 et 4750), ni aucun oiseau de `hovercraft`, qui est une photo de réglage.

## Ce que valent ces chiffres

- **La vérité des scans est incomplète.** Le restaurateur a laissé beaucoup de petits
  points. J'ai regardé 24 fausses alertes sur chacun de deux scans : environ 16 sur 24
  (portra400_135_1) et 23 sur 24 (cinestill50d_half_1) ressemblent à de vrais petits
  points clairs. Les fausses alertes sont donc surestimées, surtout sur les scans dits
  propres. Je n'ai rien retiré du compte, et je ne sais pas chiffrer l'écart total.
- **Le marquage des RAW est le mien, à l'œil, et tu ne l'as pas encore relu.** Au moins
  deux fausses alertes de 3550 ont l'air de vraies poussières oubliées. Je ne les ai pas
  ajoutées après coup.
- **757.NEF n'est pas propre.** Le jeu l'annonce sans poussière ; j'y vois deux disques
  nets. Il ne reste que 1982.CR2 comme RAW propre de contrôle.
- **Deux scans pèsent peu.** Presque toutes les retouches de gold200_135_2 (21 vraies sur
  814) et de superia400_135_1 (8 sur 194) sont trop pâles pour le seuil.
- **Peu de photos pour le capteur.** 71 des 109 poussières de réglage viennent d'une seule
  photo (3708). Notées par un modèle qui n'a pas vu la photo, 53 sur 109 sont trouvées :
  le résultat dépend donc beaucoup des photos choisies.

## Comment la vérité a été établie

**Scans.** Un défaut est une zone où le scan et sa version `_restored` diffèrent d'au moins
4 niveaux sur 255, sur 8 pixels ou plus. Il compte comme vrai si son contraste atteint
**7 fois le grain local**. Pourquoi 7 : remplacer du grain par le grain voisin, sans aucun
défaut, donne un contraste inférieur à 6,8 dans 95 % des cas. En dessous, on ne distingue
plus une vraie poussière d'un simple coup de tampon. Le seuil vient des seuls scans de
réglage et a été fixé avant le détecteur.

**RAW.** `marquage_raw.json` donne chaque position en millièmes de la largeur, classée
`sur`, `douteux` ou `piege`. Il a été enregistré avant l'écriture du détecteur.

**Séparation.** 10 RAW et 10 scans de chaque côté, listés dans `separation.json` avant tout
réglage. Le détecteur a été enregistré avant la première mesure de contrôle. J'avais
seulement vu les RAW de contrôle pour les marquer.

Cette première mesure a révélé un bogue d'arrondi (une mesure invalide dans les zones
presque plates). Je l'ai corrigé puis j'ai tout remesuré : aucun compte n'a changé.

## Comment ça marche

1. Relever les taches qui sortent du fond, à huit tailles pour le capteur ; pour les
   scans, chercher aussi les traits dans douze directions.
2. Mesurer taille, forme, contraste, netteté et texture autour.
3. Faire une somme pondérée de ces mesures : c'est le score.

Pas de réseau de neurones : les poids tiennent dans `reglages.json`, faciles à porter en C.
Aucun code de RawTonic n'a été repris.

## Relancer

Python 3.12, environ 720 Mo de photos dans `data/`, jamais poussées.

```bash
python3 -m venv .venv
.venv/bin/pip install -r requirements.txt pytest
python3 telecharger.py
.venv/bin/python -m pytest
.venv/bin/python mesurer.py controle
```

Autres commandes :

```bash
.venv/bin/python detecter.py photo.NEF scan.jpg --sensibilite 0.5 --sortie defauts.json
.venv/bin/python voir_marquage.py        # dessine le marquage dans data/marquage/
.venv/bin/python mesurer.py controle --processus 1   # une photo à la fois
.venv/bin/python verite_scans.py         # recalcule verite_scans.json
.venv/bin/python regler.py               # recalcule reglages.json (réglage seulement)
```

## Pistes

- Relire le marquage des RAW, puis compléter la vérité des scans sur quelques images :
  sans cela, on ne sait pas de combien le programme se trompe vraiment.
- Comparer plusieurs photos du même boîtier : une poussière de capteur reste à la même
  place, un nuage non.
