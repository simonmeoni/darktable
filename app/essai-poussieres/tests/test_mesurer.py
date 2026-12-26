import numpy as np

from mesurer import compter_capteur, compter_scan


def test_compte_capteur():
    marques = {
        "sur": [{"x": 100, "y": 100, "r": 5}, {"x": 300, "y": 100, "r": 5}],
        "douteux": [{"x": 500, "y": 100, "r": 5}],
        "piege": [{"x": 700, "y": 100, "r": 8}],
    }
    # Image de 2000 px de large : un millième vaut 2 px.
    defauts = [{"x": x, "y": 200, "rayon": 8} for x in (202, 1000, 1400, 1800)]
    c = compter_capteur(defauts, marques, largeur=2000)
    assert (c["vrais"], c["trouves"], c["fausses"], c["sur_douteux"]) == (2, 1, 2, 1)


def test_compte_scan():
    etiquettes = np.zeros((50, 50), np.int32)
    etiquettes[5:9, 5:9] = 1
    etiquettes[20:24, 20:24] = 2
    etiquettes[40:44, 40:44] = 3
    contrastes = np.array([12.0, 30.0, 3.0])
    zones = np.zeros((50, 50), np.int32)
    zones[6:8, 6:8] = 1
    zones[41, 41] = 2
    zones[30, 5] = 3
    c = compter_scan(zones, etiquettes, contrastes, seuil=7)
    assert (c["vrais"], c["trouves"], c["fausses"], c["sur_faibles"]) == (2, 1, 1, 1)


def test_deux_alertes_sur_un_defaut_ne_comptent_qu_une_fois():
    etiquettes = np.zeros((20, 20), np.int32)
    etiquettes[5:15, 5:7] = 1
    zones = np.zeros((20, 20), np.int32)
    zones[5:7, 5:7] = 1
    zones[12:14, 5:7] = 2
    c = compter_scan(zones, etiquettes, np.array([20.0]), seuil=7)
    assert (c["vrais"], c["trouves"], c["fausses"]) == (1, 1, 0)
