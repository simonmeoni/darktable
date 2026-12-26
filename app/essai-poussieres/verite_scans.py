"""Déduit les vrais défauts d'un scan en le comparant à sa version _restored.

Hors des retouches, les deux images sont identiques à 1 à 3 niveaux près. Une
retouche est donc une zone où l'écart atteint 4 niveaux. Mais le restaurateur a
parfois repeint du simple grain : on ne garde comme vrais défauts que les
retouches dont le contraste dépasse SEUIL fois le grain local.

SEUIL vient des seuls scans de réglage : si l'on remplace le grain par du grain
pris 9 pixels plus loin, 95 % de ces fausses retouches restent sous 6,8.
"""

import json
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from typing import NamedTuple, cast

import numpy as np
from PIL import Image
from scipy import ndimage as nd

ICI = Path(__file__).resolve().parent
ECART_MIN = 4
AIRE_MIN = 8
SEUIL = 7.0
HUIT_VOISINS = np.ones((3, 3), bool)


class Verite(NamedTuple):
    etiquettes: np.ndarray  # 0 hors retouche, sinon numéro de la retouche
    contrastes: np.ndarray  # contraste de la retouche n en case n - 1


def lire(chemin):
    return np.asarray(Image.open(chemin).convert("RGB"))


def grain_local(canal):
    detail = np.abs(
        nd.uniform_filter(canal, 3) - nd.uniform_filter(nd.uniform_filter(canal, 3), 15)
    )
    mediane = nd.median_filter(detail[::4, ::4], 11)
    pleine = np.kron(mediane, np.ones((4, 4), np.float32))[
        : canal.shape[0], : canal.shape[1]
    ]
    return np.maximum(1.4826 * pleine, 1)


def verite(original, restaure):
    a, b = original.astype(np.float32), restaure.astype(np.float32)
    change = np.abs(a - b).max(2) >= ECART_MIN
    zones, nombre = cast(
        tuple[np.ndarray, int],
        nd.label(nd.binary_dilation(change, HUIT_VOISINS), HUIT_VOISINS),
    )
    if nombre == 0:
        return Verite(zones, np.zeros(0, np.float32))
    ecart = np.zeros(change.shape, np.float32)
    for c in range(3):
        ecart = np.maximum(
            ecart,
            np.abs(nd.uniform_filter(a[..., c] - b[..., c], 3))
            / grain_local(b[..., c]),
        )
    aires = np.bincount(zones.ravel(), weights=change.ravel(), minlength=nombre + 1)
    pics = np.asarray(nd.maximum(ecart, zones, np.arange(nombre + 1)), np.float32)
    garde = aires >= AIRE_MIN
    garde[0] = False
    numeros = np.where(garde, np.cumsum(garde), 0).astype(np.int32)
    return Verite(numeros[zones], pics[garde])


def verite_du_fichier(fichier):
    chemin = ICI / "data" / fichier
    return verite(lire(chemin), lire(chemin.with_name(chemin.stem + "_restored.jpg")))


def decrire(fichier):
    v = verite_du_fichier(fichier)
    boites = nd.find_objects(v.etiquettes)
    return fichier, [
        [s[1].start, s[0].start, s[1].stop, s[0].stop, round(float(c), 1)]
        for s, c in zip(boites, v.contrastes, strict=True)
    ]


def principal():
    lots = json.loads((ICI / "separation.json").read_text())
    scans = lots["reglage"]["scans"] + lots["controle"]["scans"]
    with ProcessPoolExecutor(4) as groupe:
        resultats = dict(groupe.map(decrire, scans))
    blocs = []
    for fichier, retouches in resultats.items():
        vrais = sum(r[4] >= SEUIL for r in retouches)
        print(f"{fichier} : {vrais} vrais défauts sur {len(retouches)} retouches")
        lignes = ",\n".join(f"   {json.dumps(r)}" for r in retouches)
        blocs.append(f'  "{fichier}": [\n{lignes}\n  ]')
    aide = "x0, y0, x1, y1, contraste ; vrai défaut si contraste >= seuil"
    (ICI / "verite_scans.json").write_text(
        f'{{\n "aide": "{aide}",\n "seuil": {SEUIL},\n "scans": {{\n'
        + ",\n".join(blocs)
        + "\n }\n}\n"
    )


if __name__ == "__main__":
    principal()
