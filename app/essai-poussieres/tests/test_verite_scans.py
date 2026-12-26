import numpy as np
from synthese import en_rgb, film, grain_en

from verite_scans import SEUIL, verite


def paire():
    propre = film(300, 400, grain=4, graine=3)
    sale = propre.copy()
    grain_en(sale, 100, 80, 3, 90)
    grain_en(sale, 300, 200, 4, -70)
    return propre, sale


def test_trouve_les_retouches_visibles():
    propre, sale = paire()
    v = verite(en_rgb(sale), en_rgb(propre))
    assert len(v.contrastes) == 2
    assert (v.contrastes >= SEUIL).all()
    assert v.etiquettes[80, 100] > 0 and v.etiquettes[200, 300] > 0


def test_ignore_les_ecarts_de_compression():
    propre, _ = paire()
    bruit = np.random.default_rng(1).integers(-3, 4, propre.shape)
    v = verite(en_rgb(propre + bruit), en_rgb(propre))
    assert len(v.contrastes) == 0


def test_du_grain_remplace_par_du_grain_reste_sous_le_seuil():
    propre, sale = paire()
    autre = film(300, 400, grain=4, graine=9)
    sale[140:150, 40:50] = autre[140:150, 40:50]
    v = verite(en_rgb(sale), en_rgb(propre))
    n = v.etiquettes[140:150, 40:50].max()
    assert n > 0
    assert v.contrastes[n - 1] < SEUIL
