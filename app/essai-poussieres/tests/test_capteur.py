import numpy as np
import pytest
from scipy import ndimage as nd
from synthese import ciel, oiseau, poussiere

from detecter import detecter_capteur


def proches(defauts, x, y, tolerance):
    return [d for d in defauts if np.hypot(d["x"] - x, d["y"] - y) <= tolerance]


@pytest.mark.parametrize("rayon", [2, 4, 8, 14])
def test_trouve_une_poussiere_de_chaque_taille(rayon):
    im = ciel()
    poussiere(im, 500, 300, rayon, 0.12)
    trouves = proches(detecter_capteur(im), 500, 300, max(3, rayon / 2))
    assert len(trouves) == 1
    assert rayon / 2 <= trouves[0]["rayon"] <= rayon * 2.2


def test_position_et_nombre():
    im = ciel()
    places = [(100, 100), (900, 150), (400, 600), (1100, 700), (650, 350)]
    for x, y in places:
        poussiere(im, x, y, 6, 0.1)
    defauts = detecter_capteur(im)
    assert all(proches(defauts, x, y, 3) for x, y in places)
    assert len(defauts) == len(places)


def test_rien_sur_un_ciel_bruite():
    assert detecter_capteur(ciel(bruit=0.03)) == []


def test_ignore_les_oiseaux():
    im = ciel()
    oiseau(im, 300, 300, 40)
    oiseau(im, 800, 500, 24)
    assert detecter_capteur(im) == []


def test_ignore_les_points_clairs():
    im = ciel()
    poussiere(im, 500, 300, 6, -0.15)
    assert detecter_capteur(im) == []


def test_ignore_une_zone_de_texture():
    im = ciel()
    alea = np.random.default_rng(4)
    feuillage = nd.gaussian_filter(alea.normal(0, 1, (400, 1200)), 4)
    im[400:] *= np.exp(0.5 * feuillage / feuillage.std()).astype(np.float32)
    assert len(detecter_capteur(im)) <= 1


def test_la_sensibilite_ajoute_sans_retirer():
    im = ciel()
    for i, perte in enumerate((0.015, 0.02, 0.03, 0.05, 0.1)):
        poussiere(im, 150 + 200 * i, 400, 6, perte)
    lots = [detecter_capteur(im, s) for s in (0.1, 0.5, 0.9)]
    places = [{(d["x"], d["y"]) for d in lot} for lot in lots]
    assert places[0] <= places[1] <= places[2]
    assert len(places[0]) < len(places[2])


def test_le_score_suit_le_contraste():
    im = ciel()
    poussiere(im, 300, 400, 6, 0.04)
    poussiere(im, 900, 400, 6, 0.15)
    d = detecter_capteur(im)
    faible, fort = (proches(d, x, 400, 3)[0]["score"] for x in (300, 900))
    assert 0 < faible < fort <= 1
