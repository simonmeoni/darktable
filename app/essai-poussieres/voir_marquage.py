"""Dessine le marquage des RAW sur les photos, dans data/marquage/ (jamais poussé).

Rouge : poussière sûre. Jaune : douteuse. Bleu : piège (oiseau, pare-brise).
"""

import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as nd

from detecter import lire_lumiere

ICI = Path(__file__).resolve().parent
COULEURS = {"sur": (255, 40, 40), "douteux": (255, 210, 0), "piege": (60, 140, 255)}


def principal():
    sortie = ICI / "data" / "marquage"
    sortie.mkdir(parents=True, exist_ok=True)
    photos = json.loads((ICI / "marquage_raw.json").read_text())["photos"]
    for nom, marques in photos.items():
        log = np.log2(np.maximum(lire_lumiere(ICI / "data" / "raw" / nom), 1e-4))
        relief = nd.gaussian_filter(log, 1) - nd.gaussian_filter(log, 60)
        gris = np.uint8(np.clip(0.5 + relief / 0.6, 0, 1) * 255)
        image = Image.fromarray(gris).convert("RGB")
        dessin, echelle = ImageDraw.Draw(image), image.width / 1000
        for classe, couleur in COULEURS.items():
            for m in marques[classe]:
                x, y, r = m["x"] * echelle, m["y"] * echelle, m["r"] * echelle + 6
                dessin.ellipse((x - r, y - r, x + r, y + r), outline=couleur, width=2)
        image.save(sortie / f"{nom}.jpg", quality=88)
        print(sortie / f"{nom}.jpg")


if __name__ == "__main__":
    principal()
