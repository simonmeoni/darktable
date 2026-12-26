import numpy as np
import pytest
from synthese import en_rgb, film, grain_en, poil

from detecter import detecter_scan, finesse_locale, flou


def au_point(defauts, x, y, marge=3):
    return [
        d
        for d in defauts
        if d["boite"][0] - marge <= x <= d["boite"][2] + marge
        and d["boite"][1] - marge <= y <= d["boite"][3] + marge
    ]


@pytest.mark.parametrize("ecart", [70, -60])
@pytest.mark.parametrize("rayon", [1.5, 3, 6])
def test_trouve_une_tache(rayon, ecart):
    im = film()
    grain_en(im, 400, 300, rayon, ecart)
    trouves = au_point(detecter_scan(en_rgb(im)), 400, 300)
    assert len(trouves) == 1
    assert trouves[0]["type"] == "tache"
    assert trouves[0]["polarite"] == ("clair" if ecart > 0 else "sombre")


@pytest.mark.parametrize("ecart", [50, -50])
def test_trouve_un_poil_en_un_seul_morceau(ecart):
    im = film()
    masque = poil(im, 300, 200, 160, 0.01, 2.5, ecart)
    defauts = detecter_scan(en_rgb(im))
    assert len(defauts) == 1
    x0, y0, x1, y1 = defauts[0]["boite"]
    lignes, colonnes = np.argwhere(masque).T
    assert defauts[0]["type"] == "trait"
    assert defauts[0]["polarite"] == ("clair" if ecart > 0 else "sombre")
    assert abs(x0 - colonnes.min()) <= 6 and abs(x1 - colonnes.max()) <= 6
    assert abs(y0 - lignes.min()) <= 6 and abs(y1 - lignes.max()) <= 6


@pytest.mark.parametrize("ecart", [35, -35])
def test_trouve_une_rayure_fine(ecart):
    im = film()
    im[50:650, 520:522] += ecart
    defauts = detecter_scan(en_rgb(im))
    assert defauts and all(d["type"] == "trait" for d in defauts)
    couvert = sum(d["boite"][3] - d["boite"][1] for d in defauts)
    assert couvert >= 0.8 * 600


@pytest.mark.parametrize("grain", [2, 6, 12])
def test_ne_prend_pas_le_grain_pour_des_defauts(grain):
    assert len(detecter_scan(en_rgb(film(grain=grain, graine=5)))) <= 1


def test_ignore_les_bords_d_objets():
    im = film()
    im[200:500, 300:700] -= 60
    assert detecter_scan(en_rgb(im)) == []


def test_la_sensibilite_ajoute_sans_retirer():
    im = film()
    for i, ecart in enumerate((18, 24, 30, 45, 80)):
        grain_en(im, 150 + 150 * i, 350, 3, ecart)
    lots = [detecter_scan(en_rgb(im), s) for s in (0.1, 0.5, 0.9)]
    nombres = [len(lot) for lot in lots]
    assert nombres[0] <= nombres[1] <= nombres[2]
    assert nombres[0] < nombres[2]
    for petit, grand in ((lots[0], lots[1]), (lots[1], lots[2])):
        assert all(au_point(grand, d["x"], d["y"]) for d in petit)


def test_la_finesse_reste_valide_malgre_les_arrondis():
    hasard = np.random.default_rng(0)
    detail = (10 ** hasard.uniform(-12, 4, (200, 200))).astype(np.float32)
    detail[:, 100:] = 0
    assert flou(detail, 3).min() < 0
    assert np.isfinite(finesse_locale(detail)).all()
