"""Calcule reglages.json sur les seules photos de réglage.

Le score est une régression logistique. Pour choisir le seuil sans se flatter,
chaque photo est notée par un modèle qui ne l'a pas vue (ni sa pellicule).
"""

import json
import os
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from scipy.optimize import minimize

import detecter
from mesurer import verdicts_capteur, verdicts_scan
from verite_scans import SEUIL, verite

ICI = Path(__file__).resolve().parent
SEUILS = np.round(
    np.concatenate([np.arange(0.02, 0.1, 0.01), np.arange(0.1, 0.96, 0.05)]), 2
)
REGULARITE = {"capteur": 3.0, "scan": 1.0}
POIDS_PIEGE = 5  # un oiseau pèse autant que cinq autres faux candidats
POUSSIERES_MAX = 12  # au-delà, les poussières d'une même photo se partagent ce poids


def entrainer(lots, regularite):
    x = np.concatenate([lot["x"] for lot in lots])
    y = np.concatenate([lot["y"] for lot in lots])
    w = np.concatenate([lot["w"] for lot in lots])
    moyennes, ecarts = x.mean(0), np.maximum(x.std(0), 1e-6)
    x = np.clip((x - moyennes) / ecarts, -5, 5)
    signe = np.where(y, 1.0, -1.0)

    def cout(b):
        marge = signe * (x @ b[:-1] + b[-1])
        erreur = -w * signe / (1 + np.exp(np.clip(marge, -50, 50)))
        valeur = (w * np.logaddexp(0, -marge)).sum() + (
            b[:-1] ** 2
        ).sum() / 2 / regularite
        return valeur, np.append(x.T @ erreur + b[:-1] / regularite, erreur.sum())

    b = minimize(cout, np.zeros(x.shape[1] + 1), jac=True, method="L-BFGS-B",
                 options={"maxiter": 5000}).x  # fmt: skip
    return {
        "moyennes": [round(float(v), 5) for v in moyennes],
        "ecarts": [round(float(v), 5) for v in ecarts],
        "poids": [round(float(v), 4) for v in b[:-1]],
        "biais": round(float(b[-1]), 4),
    }


def preparer_raw(fichier):
    marques = json.loads((ICI / "marquage_raw.json").read_text())["photos"][
        Path(fichier).name
    ]
    lumiere = detecter.lire_lumiere(ICI / "data" / fichier)
    x, details = detecter.candidats_capteur(lumiere)
    points = np.array([(d["x"], d["y"]) for d in details]) * 1000 / lumiere.shape[1]
    v, _ = verdicts_capteur(points, marques)
    pieges, _ = verdicts_capteur(
        points, {"sur": marques["piege"], "douteux": [], "piege": []}
    )
    w = np.where(pieges == 1, POIDS_PIEGE, 1.0)
    vrais = v == 1
    w[vrais] = min(vrais.sum(), POUSSIERES_MAX) / max(vrais.sum(), 1)
    garde = v != 0
    lot = {"x": x[garde], "y": vrais[garde], "w": w[garde]}
    return {"groupe": fichier, "lot": lot, "tout": x, "verdicts": v, "points": points,
            "marques": marques, "vrais": len(marques["sur"])}  # fmt: skip


def preparer_scan(fichier):
    chemin = ICI / "data" / fichier
    original = detecter.lire_rgb(chemin)
    restaure = detecter.lire_rgb(chemin.with_name(chemin.stem + "_restored.jpg"))
    verites = verite(original, restaure)
    zones, x, _ = detecter.candidats_scan(original)
    v, paires = verdicts_scan(zones, verites.etiquettes, verites.contrastes)
    _, propre, _ = detecter.candidats_scan(restaure)
    garde = v != 0
    lot = {
        "x": np.concatenate([x[garde], propre]),
        "y": np.concatenate([v[garde] == 1, np.zeros(len(propre), bool)]),
        "w": np.ones(garde.sum() + len(propre)),
    }
    return {"groupe": Path(fichier).name.split("_")[0], "lot": lot, "tout": x, "verdicts": v,
            "paires": paires, "propre": propre,
            "vrais": int((verites.contrastes >= SEUIL).sum())}  # fmt: skip


def trouves(photo, scores, seuil):
    pris = scores >= seuil
    fausses = int((pris & (photo["verdicts"] == -1)).sum())
    if "points" in photo:
        return verdicts_capteur(photo["points"][pris], photo["marques"])[1], fausses
    paires = photo["paires"]
    return len(np.unique(paires[pris[paires[:, 0] - 1], 1])), fausses


def regler(nom, photos, acceptable):
    """Choisit le seuil qui trouve le plus de défauts parmi ceux que `acceptable` admet."""
    croises = []
    for photo in photos:
        autres = [p["lot"] for p in photos if p["groupe"] != photo["groupe"]]
        modele = entrainer(autres, REGULARITE[nom])
        propre = (
            detecter.noter(photo["propre"], modele)
            if "propre" in photo
            else np.zeros(0)
        )
        croises.append((detecter.noter(photo["tout"], modele), propre))
    vrais = sum(p["vrais"] for p in photos)
    choix = None
    print(
        f"\n{nom} : seuil, trouvés sur {vrais}, fausses alertes, pire photo, scans propres"
    )
    for seuil in SEUILS:
        lignes = [
            trouves(p, s, seuil) for p, (s, _) in zip(photos, croises, strict=True)
        ]
        n, fausses = (sum(c) for c in zip(*lignes, strict=True))
        pire = max(f for _, f in lignes)
        propre = np.median([(s >= seuil).sum() for _, s in croises])
        print(f"  {seuil:.2f}  {n:5d}  {fausses:5d}  {pire:4d}  {propre:5.0f}")
        if choix is None and acceptable(n, fausses, pire):
            choix = float(seuil)
    return {**entrainer([p["lot"] for p in photos], REGULARITE[nom]), "seuil": choix}


def principal():
    lot = json.loads((ICI / "separation.json").read_text())["reglage"]
    with ProcessPoolExecutor(min(5, os.cpu_count() or 1)) as groupe:
        raws = groupe.map(preparer_raw, lot["raw"])
        scans = groupe.map(preparer_scan, lot["scans"])
        raws, scans = list(raws), list(scans)
    reglages = {
        "capteur": regler("capteur", raws, lambda n, f, pire: pire <= 3),
        "scan": regler("scan", scans, lambda n, f, pire: f <= n / 5),
    }
    for nom, noms in (
        ("capteur", detecter.MESURES_CAPTEUR),
        ("scan", detecter.MESURES_SCAN),
    ):
        reglages[nom] = {"mesures": noms, **reglages[nom]}
    (ICI / "reglages.json").write_text(json.dumps(reglages, indent=1) + "\n")


if __name__ == "__main__":
    principal()
