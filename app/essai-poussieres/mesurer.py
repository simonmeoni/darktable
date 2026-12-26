"""Compare les défauts trouvés à la vérité, photo par photo.

python mesurer.py reglage
python mesurer.py controle      # à ne lancer qu'une fois le réglage fini
"""

import argparse
import json
import time
from concurrent.futures import ProcessPoolExecutor
from functools import partial
from pathlib import Path

import numpy as np
from scipy import ndimage as nd

import detecter
from verite_scans import SEUIL, verite

ICI = Path(__file__).resolve().parent
TOLERANCE = 3.0  # en millièmes de la largeur
MARGE = 5  # la zone vraie est élargie de 2 pixels de chaque côté


def verdicts_capteur(points, marques):
    """Pour des points en millièmes : 1 vrai, 0 douteux, -1 faux ; et marques trouvées."""
    points = np.asarray(points, float).reshape(-1, 2)
    verdicts = np.full(len(points), -1)
    trouvees = 0
    for classe, valeur in (("douteux", 0), ("piege", -1), ("sur", 1)):
        for m in marques[classe]:
            pres = np.hypot(points[:, 0] - m["x"], points[:, 1] - m["y"]) <= max(
                m["r"], TOLERANCE
            )
            verdicts[pres] = valeur
            trouvees += bool(classe == "sur" and pres.any())
    return verdicts, trouvees


def compter_capteur(defauts, marques, largeur):
    points = [(d["x"] * 1000 / largeur, d["y"] * 1000 / largeur) for d in defauts]
    verdicts, trouvees = verdicts_capteur(points, marques)
    return {
        "vrais": len(marques["sur"]),
        "trouves": trouvees,
        "fausses": int((verdicts == -1).sum()),
        "sur_douteux": int((verdicts == 0).sum()),
    }


def verdicts_scan(zones, etiquettes, contrastes, seuil=SEUIL):
    """Par zone : 1 vrai, 0 retouche trop faible, -1 faux ; et paires (zone, vrai défaut)."""
    fort = np.concatenate([[False], np.asarray(contrastes) >= seuil])
    verdicts = np.full(int(zones.max(initial=0)) + 1, -1)
    dedans = zones > 0
    faibles = nd.maximum_filter(np.where(fort[etiquettes], 0, etiquettes), MARGE)
    verdicts[np.unique(zones[dedans & (faibles > 0)])] = 0
    vrais = nd.maximum_filter(np.where(fort[etiquettes], etiquettes, 0), MARGE)
    touche = dedans & (vrais > 0)
    paires = np.unique(np.stack([zones[touche], vrais[touche]], 1), axis=0).astype(int)
    verdicts[paires[:, 0]] = 1
    return verdicts[1:], paires


def compter_scan(zones, etiquettes, contrastes, seuil=SEUIL):
    verdicts, paires = verdicts_scan(zones, etiquettes, contrastes, seuil)
    return {
        "vrais": int((np.asarray(contrastes) >= seuil).sum()),
        "trouves": len(np.unique(paires[:, 1])),
        "fausses": int((verdicts == -1).sum()),
        "sur_faibles": int((verdicts == 0).sum()),
    }


def mesurer_raw(fichier, sensibilite):
    marques = json.loads((ICI / "marquage_raw.json").read_text())["photos"][
        Path(fichier).name
    ]
    photo = detecter.analyser_fichier(ICI / "data" / fichier, "capteur", sensibilite)
    compte = compter_capteur(photo["defauts"], marques, photo["largeur"])
    return {"fichier": fichier, **compte, "secondes": photo["secondes"]}


def mesurer_scan(fichier, sensibilite):
    chemin = ICI / "data" / fichier
    debut = time.perf_counter()
    original = detecter.lire_rgb(chemin)
    _, zones = detecter.analyser_scan(original, sensibilite)
    secondes = time.perf_counter() - debut
    restaure = detecter.lire_rgb(chemin.with_name(chemin.stem + "_restored.jpg"))
    v = verite(original, restaure)
    return {
        "fichier": fichier,
        **compter_scan(zones, v.etiquettes, v.contrastes),
        "fausses_sur_propre": len(detecter.detecter_scan(restaure, sensibilite)),
        "secondes": round(secondes, 2),
    }


def tableau(lignes):
    titres = list(lignes[0])
    print("| " + " | ".join(titres) + " |\n|" + "---|" * len(titres))
    for r in lignes:
        print("| " + " | ".join(str(r[t]) for t in titres) + " |")


def principal():
    p = argparse.ArgumentParser(description="Compare les défauts trouvés à la vérité.")
    p.add_argument("lot", choices=("reglage", "controle"))
    p.add_argument("--sensibilite", type=detecter.sensibilite_valide, default=0.5)
    p.add_argument("--processus", type=int, default=4, help="1 pour des temps fiables")
    o = p.parse_args()
    lot = json.loads((ICI / "separation.json").read_text())[o.lot]
    with ProcessPoolExecutor(o.processus) as groupe:
        raws = list(
            groupe.map(partial(mesurer_raw, sensibilite=o.sensibilite), lot["raw"])
        )
        scans = list(
            groupe.map(partial(mesurer_scan, sensibilite=o.sensibilite), lot["scans"])
        )

    def total(lignes, cle):
        return sum(r[cle] for r in lignes)

    tableau(raws)
    print(
        f"\nCapteur : {total(raws, 'trouves')} poussières trouvées sur {total(raws, 'vrais')}, "
        f"{total(raws, 'fausses')} fausses alertes, au pire {max(r['fausses'] for r in raws)} "
        f"par photo, {np.median([r['secondes'] for r in raws]):.1f} s par photo.\n"
    )
    tableau(scans)
    propres = [r["fausses_sur_propre"] for r in scans]
    print(
        f"\nScans : {total(scans, 'trouves')} défauts trouvés sur {total(scans, 'vrais')}, "
        f"{total(scans, 'fausses')} fausses alertes ; scans propres : de {min(propres)} à "
        f"{max(propres)} fausses alertes, médiane {np.median(propres):.0f} ; "
        f"{np.median([r['secondes'] for r in scans]):.1f} s par photo."
    )


if __name__ == "__main__":
    principal()
