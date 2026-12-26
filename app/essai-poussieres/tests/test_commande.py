import json
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from synthese import ciel, en_rgb, film, grain_en, poussiere

COMMANDE = [sys.executable, str(Path(__file__).resolve().parent.parent / "detecter.py")]


def lancer(*arguments):
    return subprocess.run(
        [*COMMANDE, *map(str, arguments)], capture_output=True, text=True, check=False
    )


def test_ecrit_un_json_complet(tmp_path):
    im = film()
    grain_en(im, 400, 300, 3, 80)
    Image.fromarray(en_rgb(im)).save(tmp_path / "scan.png")
    r = lancer(tmp_path / "scan.png", "--sortie", tmp_path / "s.json")
    assert r.returncode == 0, r.stderr
    [photo] = json.loads((tmp_path / "s.json").read_text())["photos"]
    assert (photo["largeur"], photo["hauteur"], photo["mode"]) == (1000, 700, "scan")
    assert photo["secondes"] > 0
    [defaut] = photo["defauts"]
    assert set(defaut) == {
        "type", "polarite", "x", "y", "rayon", "longueur", "boite", "contraste", "score",
    }  # fmt: skip
    assert abs(defaut["x"] - 400) < 2 and abs(defaut["y"] - 300) < 2


def test_mode_capteur_sur_la_sortie_standard(tmp_path):
    im = ciel()
    poussiere(im, 500, 300, 6, 0.2)
    srvb = np.where(im <= 0.0031308, im * 12.92, 1.055 * im ** (1 / 2.4) - 0.055)
    Image.fromarray(en_rgb(srvb * 255)).save(tmp_path / "ciel.png")
    r = lancer(tmp_path / "ciel.png", "--mode", "capteur", "--sensibilite", "0.6")
    assert r.returncode == 0, r.stderr
    [photo] = json.loads(r.stdout)["photos"]
    assert photo["mode"] == "capteur" and photo["sensibilite"] == 0.6
    assert len(photo["defauts"]) == 1


def test_fichier_illisible(tmp_path):
    (tmp_path / "faux.jpg").write_text("rien")
    r = lancer(tmp_path / "faux.jpg")
    assert r.returncode == 1
    assert "faux.jpg" in r.stderr and "Traceback" not in r.stderr


def test_refuse_une_sensibilite_hors_bornes(tmp_path):
    assert lancer(tmp_path / "x.jpg", "--sensibilite", "3").returncode == 2
