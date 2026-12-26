"""Trouve les poussières et défauts d'une photo, et les écrit en JSON.

    python detecter.py photo.NEF scan.jpg --sensibilite 0.5 --sortie defauts.json

Deux recherches, toutes deux en calcul classique :
- capteur (fichiers RAW) : ombres rondes et douces, toujours plus sombres ;
- scan (JPEG, PNG, TIFF) : taches, poils et rayures, clairs ou sombres.

Chacune relève des candidats, mesure leur taille, forme, contraste et texture,
puis en tire un score par une simple somme pondérée. Les poids sont dans
reglages.json, calculés par regler.py sur les seules photos de réglage.
"""

import argparse
import json
import sys
import time
from pathlib import Path
from typing import cast

import numpy as np
from PIL import Image
from scipy import ndimage as nd

ICI = Path(__file__).resolve().parent
RAW = {
    ".3fr", ".arw", ".cr2", ".cr3", ".dng", ".iiq", ".nef", ".nrw",
    ".orf", ".pef", ".raf", ".raw", ".rw2", ".srw",
}  # fmt: skip
GRIS = np.array([0.299, 0.587, 0.114], np.float32)
HUIT_VOISINS = np.ones((3, 3), bool)
LARGEUR_CAPTEUR = 2400
ETENDUE_SENSIBILITE = 6.0  # en logit, entre une sensibilité de 0 et de 1

# ---------------------------------------------------------------- score


def charger_reglages():
    return json.loads((ICI / "reglages.json").read_text())


def noter(mesures, modele):
    """Somme pondérée des mesures centrées et réduites, ramenée entre 0 et 1."""
    if len(mesures) == 0:
        return np.zeros(0)
    x = (mesures - np.array(modele["moyennes"])) / np.array(modele["ecarts"])
    somme = np.clip(x, -5, 5) @ np.array(modele["poids"]) + modele["biais"]
    return 1 / (1 + np.exp(-np.clip(somme, -50, 50)))


def seuil_de_score(modele, sensibilite):
    base = np.log(modele["seuil"] / (1 - modele["seuil"]))
    return 1 / (1 + np.exp(-(base + (0.5 - sensibilite) * ETENDUE_SENSIBILITE)))


# ---------------------------------------------------------------- outils


def flou(image, cote):
    return nd.uniform_filter(image, cote)


def reduire(image, k):
    if k == 1:
        return image
    h, l = image.shape[0] // k * k, image.shape[1] // k * k
    return image[:h, :l].reshape(h // k, k, l // k, k).mean((1, 3))


def agrandir(petite, forme, k):
    grande = np.repeat(np.repeat(petite, k, 0), k, 1)
    manque = [(0, max(0, f - g)) for f, g in zip(forme, grande.shape, strict=True)]
    return np.pad(grande, manque, mode="edge")[: forme[0], : forme[1]]


def fond_median(image, k, cote):
    petit = nd.median_filter(reduire(image, k), cote)
    return flou(agrandir(petit, image.shape, k), k + 1)


def finesse_locale(detail):
    # L'arrondi du filtre glissant peut rendre une moyenne nulle un peu négative.
    return np.sqrt(np.maximum(flou(detail, 3), 0) / np.maximum(flou(detail, 41), 1e-3))


def forme_de(x, y, poids_total, somme):
    """Longueur et largeur du rectangle équivalent, à partir des moments."""
    cx, cy = somme(x) / poids_total, somme(y) / poids_total
    sxx = somme(x * x) / poids_total - cx**2 + 1 / 12
    syy = somme(y * y) / poids_total - cy**2 + 1 / 12
    sxy = somme(x * y) / poids_total - cx * cy
    t = np.sqrt(((sxx - syy) / 2) ** 2 + sxy**2)
    grand, petit = (sxx + syy) / 2 + t, np.maximum((sxx + syy) / 2 - t, 1 / 12)
    return cx, cy, np.sqrt(12 * grand), np.sqrt(12 * petit)


# ---------------------------------------------------------------- scan

SCAN_HAUT, SCAN_BAS = 5.0, 3.0  # contraste d'un candidat, en grains locaux
DEPASSEMENT_MIN = 0.02  # part du contraste qui sort de la plage du fond voisin
TRAIT_MIN, TRAIT_BAS, TRAIT_AIRE = 12.0, 1.2, 40
MESURES_SCAN = [
    "contraste_grain", "contraste", "aire", "allongement", "diagonale", "epaisseur",
    "remplissage", "activite_41", "activite_121", "finesse", "nettete", "pente_fond",
    "relief_fond", "ecart_couleur", "fond", "valeur", "grain", "grain_relatif", "oppose",
    "oppose_relatif", "voisin_relatif", "part_haute", "anneau", "nettete_voisine",
    "valeur_min", "valeur_max", "voisin", "trait", "trait_relatif", "fond_signe",
    "valeur_signee", "depassement",
]  # fmt: skip


def reponse_traits(z, demi=15, angles=12):
    """Moyenne de z le long de segments orientés : (plus forte, plus faible)."""
    q = reduire(np.clip(z, -6, 6), 2)
    h, l = q.shape
    large = np.pad(q, demi)
    fort, faible = np.full(q.shape, -9.0, np.float32), np.full(q.shape, 9.0, np.float32)
    for a in range(angles):
        c, s = np.cos(np.pi * a / angles), np.sin(np.pi * a / angles)
        total = np.zeros_like(q)
        for k in range(-demi, demi + 1):
            i, j = demi + round(k * s), demi + round(k * c)
            total += large[i : i + h, j : j + l]
        total /= 2 * demi + 1
        np.maximum(fort, total, out=fort)
        np.minimum(faible, total, out=faible)
    echantillon = fort[::5, ::5]
    bruit = 1.4826 * np.median(np.abs(echantillon - np.median(echantillon)))
    bruit = max(float(bruit), 0.02)
    return agrandir(fort / bruit, z.shape, 2), agrandir(faible / bruit, z.shape, 2)


def candidats_scan(rgb):
    """Rend (zones numérotées, mesures, description de chaque candidat)."""
    x = rgb.astype(np.float32)
    gris = x @ GRIS
    image = flou(gris, 3)
    fond = fond_median(image, 2, 9)
    ecart = image - fond
    petit = 1.4826 * nd.median_filter(np.abs(ecart)[::6, ::6], 11)
    grain = np.maximum(flou(agrandir(petit, image.shape, 6), 7), 0.7)
    # Un écart qui tient dans la plage du fond voisin n'est que le flou d'un bord.
    ecart = image - np.clip(
        image, nd.minimum_filter(fond, 5), nd.maximum_filter(fond, 5)
    )
    z = ecart / grain
    couleurs = np.stack([flou(x[..., c], 3) for c in range(3)], -1)
    ecarts = np.stack(
        [couleurs[..., c] - fond_median(couleurs[..., c], 4, 5) for c in range(3)], -1
    )
    actif = (np.abs(z) > SCAN_BAS).astype(np.float32)
    actif41, actif121 = flou(actif, 41) * 41**2, flou(actif, 121) * 121**2
    detail = (gris - image) ** 2
    finesse = finesse_locale(detail)
    pente = np.hypot(nd.sobel(image, 0), nd.sobel(image, 1)) / 8
    fond_doux = flou(fond, 9)
    pente_fond = np.hypot(nd.sobel(fond_doux, 0), nd.sobel(fond_doux, 1)) / 8
    relief = np.sqrt(np.maximum(flou(fond * fond, 41) - flou(fond, 41) ** 2, 0)) / grain
    absolu = np.abs(ecart)
    anneau = (flou(absolu, 25) * 625 - flou(absolu, 9) * 81) / 544
    trait_fort, trait_faible = reponse_traits(z)
    grain_photo = float(np.median(grain))

    zones = np.zeros(gris.shape, np.int32)
    mesures, details, total = [], [], 0
    for signe in (1, -1):
        zs = z * signe
        trait, inverse = (
            (trait_fort, -trait_faible) if signe > 0 else (-trait_faible, trait_fort)
        )
        long = (trait > TRAIT_MIN) & (zs > TRAIT_BAS)
        lot, n = cast(
            tuple[np.ndarray, int], nd.label((zs > SCAN_BAS) | long, HUIT_VOISINS)
        )
        garde = np.zeros(n + 1, bool)
        garde[np.unique(lot[zs > SCAN_HAUT])] = True
        garde |= np.bincount(lot[long], minlength=n + 1) >= TRAIT_AIRE
        garde[0] = False
        n = int(garde.sum())
        if n == 0:
            continue
        lot = np.where(garde, np.cumsum(garde), 0)[lot]
        dedans = lot > 0
        num = lot[dedans] - 1
        ys, xs = np.nonzero(dedans)

        def somme(valeurs, num=num, n=n):
            return np.bincount(num, valeurs, n)

        def plus_grand(carte, num=num, n=n, dedans=dedans):
            r = np.full(n, -np.inf)
            np.maximum.at(r, num, carte[dedans])
            return r

        aire = np.bincount(num, minlength=n).astype(float)
        pic, hauteur = plus_grand(zs), np.maximum(plus_grand(ecart * signe), 0.1)
        cx, cy, longueur, largeur = forme_de(
            xs.astype(float), ys.astype(float), aire, somme
        )
        boites = np.array(
            [
                [b[1].start, b[0].start, b[1].stop, b[0].stop]
                for b in nd.find_objects(lot)
            ]
        )
        diagonale = np.hypot(boites[:, 2] - boites[:, 0], boites[:, 3] - boites[:, 1])
        au_pic = np.flatnonzero(zs[dedans] == pic[num])
        _, premiers = np.unique(num[au_pic], return_index=True)
        p = ys[au_pic[premiers]], xs[au_pic[premiers]]
        haut = zs[dedans] > pic[num] / 2
        aire_haute = np.maximum(somme(haut), 1)
        teinte = np.stack(
            [somme(ecarts[..., c][dedans] * haut) / aire_haute for c in range(3)], 1
        )
        ecart_couleur = np.ptp(teinte, axis=1) / np.maximum(np.abs(teinte.mean(1)), 1)
        nettete = np.maximum(plus_grand(pente), 1e-3) / np.maximum(hauteur, 1)
        oppose = nd.maximum_filter(-zs, 21)[p]
        voisin = nd.maximum_filter(np.where(dedans, 0, zs), 41)[p]
        hors = np.where(
            nd.binary_dilation(dedans, HUIT_VOISINS, iterations=2), 0, pente
        )[::2, ::2]
        coin = (
            np.minimum(p[0] // 2, hors.shape[0] - 1),
            np.minimum(p[1] // 2, hors.shape[1] - 1),
        )
        nettete_voisine = (
            nd.maximum_filter(hors, 15)[coin] / np.maximum(hauteur, 1) / nettete
        )
        m_trait, m_inverse = plus_grand(trait), np.maximum(plus_grand(inverse), 0.5)
        # Un vrai défaut sort de la plage du fond voisin ; un bord d'objet y reste.
        extreme = signe * nd.maximum_filter(signe * fond, 21)[p]
        depassement = np.clip(signe * (image[p] - extreme) / hauteur, -1, 1)
        clarte, valeur = fond[p] / 255, (fond[p] + signe * hauteur) / 255
        voisinage = np.maximum(actif41[p] - np.minimum(aire, 41**2), 0)
        voisinage_large = np.maximum(actif121[p] - np.minimum(aire, 121**2), 0)
        mesures.append(
            np.stack(
                [
                    np.log(pic), np.log(hauteur), np.log(aire), np.log(longueur / largeur),
                    np.log(diagonale), np.log(aire / diagonale), aire / (longueur * largeur),
                    np.log1p(voisinage), np.log1p(voisinage_large),
                    np.log1p(plus_grand(finesse)), np.log1p(nettete),
                    np.log1p(somme(pente_fond[dedans]) / aire / grain[p]), np.log1p(relief[p]),
                    np.log1p(ecart_couleur), clarte, valeur, grain[p], grain[p] / grain_photo,
                    np.log1p(np.maximum(oppose, 0)), np.log1p(np.maximum(oppose, 0) / pic),
                    np.log1p(voisin / pic), aire_haute / aire, anneau[p] / hauteur,
                    nettete_voisine, couleurs[p].min(1) / 255, couleurs[p].max(1) / 255,
                    np.log1p(voisin), np.log(np.maximum(m_trait, 0.5)),
                    np.log(np.maximum(m_trait, 0.5) / m_inverse), clarte * signe, valeur * signe,
                    depassement,
                ],
                1,
            )
        )  # fmt: skip
        for i in range(n):
            epaisseur = aire[i] / max(diagonale[i], 1)
            allonge = diagonale[i] >= 12 and diagonale[i] >= 4 * epaisseur
            details.append(
                {
                    "type": "trait" if allonge else "tache",
                    "polarite": "clair" if signe > 0 else "sombre",
                    "x": round(float(cx[i]), 1),
                    "y": round(float(cy[i]), 1),
                    "rayon": round(float(np.sqrt(aire[i] / np.pi)), 1),
                    "longueur": round(float(diagonale[i]), 1),
                    "boite": [int(v) for v in boites[i]],
                    "contraste": round(float(signe * hauteur[i]), 1),
                }
            )
        zones[dedans] = num + 1 + total
        total += n
    if not mesures:
        return zones, np.zeros((0, len(MESURES_SCAN))), details
    tout = np.concatenate(mesures)
    sort = tout[:, MESURES_SCAN.index("depassement")] > DEPASSEMENT_MIN
    numeros = np.concatenate([[0], np.where(sort, np.cumsum(sort), 0)]).astype(np.int32)
    return (
        numeros[zones],
        tout[sort],
        [d for d, s in zip(details, sort, strict=True) if s],
    )


# ---------------------------------------------------------------- capteur

RAYONS = (1.5, 2.2, 3.2, 4.6, 6.6, 9.5, 13.5, 19.0)  # en pixels, pour 2400 px de large
CAPTEUR_Z, CAPTEUR_CREUX = 5.0, 0.004
MESURES_CAPTEUR = [
    "contraste_bruit", "contraste", "contraste_anneau", "texture", "voisin", "allongement",
    "remplissage", "irregularite", "pente", "taille", "bruit_anneau", "profondeur", "platitude",
    "bord", "contraste_carre", "taille_carre", "allongement_carre",
]  # fmt: skip


def creux_par_taille(log):
    """Maximums locaux de « anneau moins centre », pour chaque rayon."""
    lignes = []
    for rayon in RAYONS:
        k = max(1, int(rayon / 3))
        q, r = reduire(log, k), rayon / k
        creux = nd.gaussian_filter(q, r * 1.6) - nd.gaussian_filter(q, r * 0.6)
        pas = 2 * max(1, int(r))
        bruit = 1.4826 * nd.median_filter(np.abs(creux)[::pas, ::pas], 9)
        z = creux / np.maximum(agrandir(bruit, q.shape, pas), 1e-4)
        sommet = creux == nd.maximum_filter(creux, 2 * int(np.ceil(r)) + 1)
        y, x = np.nonzero(sommet & (z > CAPTEUR_Z) & (creux > CAPTEUR_CREUX))
        lignes.append(
            np.stack(
                [z[y, x], creux[y, x], x * k + k // 2, y * k + k // 2, 0 * x + rayon], 1
            )
        )
    tous = np.concatenate(lignes)
    return tous[np.argsort(-tous[:, 1], kind="stable")]


def sans_doublons(candidats):
    """Garde la plus forte réponse à chaque endroit, toutes tailles confondues."""
    pas, voisins = 20, range(-1, 2)
    grille, gardes = {}, []
    for c in candidats:
        cx, cy = int(c[2] // pas), int(c[3] // pas)
        proches = (
            g
            for i in voisins
            for j in voisins
            for g in grille.get((cx + i, cy + j), ())
        )
        if all(np.hypot(c[2] - g[2], c[3] - g[3]) >= max(c[4], g[4]) for g in proches):
            gardes.append(c)
            grille.setdefault((cx, cy), []).append(c)
    return gardes


def mesurer_creux(log, doux, bruit, candidat):
    """Retire un fond plan ajusté sur l'anneau, puis mesure la forme du creux."""
    z, _, x, y, r = candidat
    x, y = int(x), int(y)
    h, l = log.shape
    cote = int(np.ceil(4 * r)) + 2
    y0, y1, x0, x1 = (
        max(0, y - cote),
        min(h, y + cote + 1),
        max(0, x - cote),
        min(l, x + cote + 1),
    )
    if r < 6:
        vue = doux[y0:y1, x0:x1]
    else:
        a, b = max(0, y0 - 4), max(0, x0 - 4)
        vue = nd.gaussian_filter(log[a : y1 + 4, b : x1 + 4], r / 6)[y0 - a :, x0 - b :]
        vue = vue[: y1 - y0, : x1 - x0]
    yy, xx = np.mgrid[y0:y1, x0:x1]
    u, v = (xx - x) / r, (yy - y) / r
    d = np.hypot(xx - x, yy - y)
    anneau = (d > 2.2 * r) & (d <= 4 * r)
    base = np.stack([np.ones(anneau.sum()), u[anneau], v[anneau]], 1)
    valeurs = vue[anneau]
    plan = np.linalg.lstsq(base, valeurs, rcond=None)[0]
    reste = np.abs(valeurs - base @ plan)
    sages = reste < 2.5 * 1.4826 * np.median(reste) + 1e-5
    plan = np.linalg.lstsq(base[sages], valeurs[sages], rcond=None)[0]
    creux = plan[0] + plan[1] * u + plan[2] * v - vue
    autour = creux[anneau]
    bruit_anneau = 1.4826 * np.median(np.abs(autour)) + 1e-5
    fondeur = float(creux[d <= max(1, r * 0.4)].mean())
    if fondeur <= 0:
        return None
    lot, _ = cast(tuple[np.ndarray, int], nd.label(creux > fondeur / 2))
    if lot[y - y0, x - x0] == 0:
        return None
    tache = lot == lot[y - y0, x - x0]
    aire = float(tache.sum())
    cx, cy, longueur, largeur = forme_de(
        xx[tache].astype(float), yy[tache].astype(float), aire, np.sum
    )
    rayon = float(np.sqrt(aire / np.pi))
    couronne = (d > rayon * 0.5) & (d <= rayon * 1.1 + 0.5)
    huitieme = (
        np.floor((np.arctan2(yy - y, xx - x) + np.pi) / (np.pi / 4)).astype(int) % 8
    )
    profils = [creux[couronne & (huitieme == i)] for i in range(8)]
    secteurs = np.array([p.mean() if len(p) else 0 for p in profils])
    contraste, taille = np.log(fondeur), np.log(rayon * 1000 / l)
    allongement = longueur / largeur
    mesures = [
        np.log(z), contraste, np.log(fondeur / bruit_anneau), np.log(autour.std() / fondeur + 1e-4),
        np.log(np.abs(autour).max() / fondeur + 1e-4), allongement,
        aire / (np.pi / 4 * longueur * largeur * 4 / 3), np.log(secteurs.std() / fondeur + 0.02),
        np.hypot(plan[1], plan[2]) / fondeur, taille, np.log(bruit_anneau / bruit + 0.05), plan[0],
        creux[d <= rayon * 0.7].std() / fondeur, float(min(x, y, l - x, h - y) / l < 0.004),
        contraste**2, taille**2, allongement**2,
    ]  # fmt: skip
    detail = {
        "type": "tache",
        "polarite": "sombre",
        "x": round(float(cx), 1),
        "y": round(float(cy), 1),
        "rayon": round(rayon, 1),
        "longueur": round(float(longueur), 1),
        "boite": [int(xx[tache].min()), int(yy[tache].min()),
                  int(xx[tache].max()) + 1, int(yy[tache].max()) + 1],
        "contraste": round(-fondeur, 4),
    }  # fmt: skip
    return mesures, detail


def candidats_capteur(lumiere):
    """`lumiere` est linéaire ; les contrastes sont en diaphragmes (log2)."""
    log = np.log2(np.maximum(lumiere, 1e-4)).astype(np.float32)
    fin = (log - nd.gaussian_filter(log, 1.0))[::3, ::3]
    bruit = max(1.4826 * float(np.median(np.abs(fin))), 1e-5)
    doux = nd.gaussian_filter(log, 0.7)
    trouves = [
        mesurer_creux(log, doux, bruit, c) for c in sans_doublons(creux_par_taille(log))
    ]
    trouves = [t for t in trouves if t]
    mesures = np.array([t[0] for t in trouves]).reshape(-1, len(MESURES_CAPTEUR))
    return mesures, [t[1] for t in trouves]


# ---------------------------------------------------------------- recherche


def choisir(mesures, details, modele, sensibilite):
    scores = noter(mesures, modele)
    gardes = np.flatnonzero(scores >= seuil_de_score(modele, sensibilite))
    return gardes, [{**details[i], "score": round(float(scores[i]), 3)} for i in gardes]


def analyser_scan(rgb, sensibilite=0.5, modele=None):
    """Rend (défauts, zones) ; zones vaut n + 1 sur les pixels du défaut n."""
    zones, mesures, details = candidats_scan(rgb)
    gardes, defauts = choisir(
        mesures, details, modele or charger_reglages()["scan"], sensibilite
    )
    numeros = np.zeros(len(details) + 1, np.int32)
    numeros[gardes + 1] = np.arange(1, len(gardes) + 1)
    return defauts, numeros[zones]


def detecter_scan(rgb, sensibilite=0.5):
    return analyser_scan(rgb, sensibilite)[0]


def detecter_capteur(lumiere, sensibilite=0.5, modele=None):
    mesures, details = candidats_capteur(lumiere)
    return choisir(
        mesures, details, modele or charger_reglages()["capteur"], sensibilite
    )[1]


# ---------------------------------------------------------------- lecture


def lire_rgb(chemin):
    with Image.open(chemin) as image:
        return np.asarray(image.convert("RGB"))


def lire_lumiere(chemin):
    """Lumière linéaire, dans le sens du capteur, ramenée vers 2400 px de large."""
    if Path(chemin).suffix.lower() in RAW:
        import rawpy

        try:
            with rawpy.imread(str(chemin)) as brut:
                image = brut.postprocess(
                    half_size=True, use_camera_wb=True, no_auto_bright=True,
                    gamma=(1, 1), output_bps=16, user_flip=0,
                )  # fmt: skip
        except rawpy.LibRawError as erreur:
            raise OSError(str(erreur)) from erreur
        lumiere = image.astype(np.float32).mean(2) / 65535
    else:
        s = lire_rgb(chemin).astype(np.float32) / 255
        lumiere = np.where(s <= 0.04045, s / 12.92, ((s + 0.055) / 1.055) ** 2.4).mean(
            2
        )
    return reduire(lumiere, max(1, round(lumiere.shape[1] / LARGEUR_CAPTEUR)))


def analyser_fichier(chemin, mode="auto", sensibilite=0.5):
    debut = time.perf_counter()
    if mode == "auto":
        mode = "capteur" if Path(chemin).suffix.lower() in RAW else "scan"
    if mode == "capteur":
        image = lire_lumiere(chemin)
        defauts = detecter_capteur(image, sensibilite)
    else:
        image = lire_rgb(chemin)
        defauts = detecter_scan(image, sensibilite)
    return {
        "fichier": str(chemin),
        "mode": mode,
        "sensibilite": sensibilite,
        "largeur": image.shape[1],
        "hauteur": image.shape[0],
        "secondes": round(time.perf_counter() - debut, 2),
        "defauts": sorted(defauts, key=lambda d: -d["score"]),
    }


def sensibilite_valide(texte):
    valeur = float(texte)
    if not 0 <= valeur <= 1:
        raise argparse.ArgumentTypeError("la sensibilité va de 0 à 1")
    return valeur


def principal():
    p = argparse.ArgumentParser(
        description="Trouve les poussières et défauts sur des photos."
    )
    p.add_argument("photos", nargs="+")
    p.add_argument("--mode", choices=("auto", "capteur", "scan"), default="auto")
    p.add_argument(
        "--sensibilite", type=sensibilite_valide, default=0.5, help="de 0 à 1"
    )
    p.add_argument("--sortie", help="fichier JSON (sinon, sortie standard)")
    o = p.parse_args()
    photos, echecs = [], 0
    for chemin in o.photos:
        try:
            photos.append(analyser_fichier(chemin, o.mode, o.sensibilite))
        except (OSError, ValueError) as erreur:
            print(f"{chemin} : lecture impossible ({erreur})", file=sys.stderr)
            echecs += 1
    texte = json.dumps({"photos": photos}, indent=1, ensure_ascii=False)
    if o.sortie:
        Path(o.sortie).write_text(texte + "\n")
    else:
        print(texte)
    return 1 if echecs else 0


if __name__ == "__main__":
    sys.exit(principal())
