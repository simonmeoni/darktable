"""Lot 6: the skin. A drawn face, with pores (fine), spots and blotches (coarse)
stands for a portrait. What the smoothing does is measured on exports, by the
size of the detail."""

import json
import math
import os

import cv2
import numpy as np

from test_lot6_masques import _at, _pixels
from test_lot6_modules import HEIGHT, WIDTH, _export, _hash, _open, _run, _undo

APP = {"pictures": 1}
SMOOTH, SIZE, TEXTURE = range(3)
SKINS = {"claire": (0.90, 0.72, 0.60), "mate": (0.58, 0.38, 0.26), "foncee": (0.25, 0.15, 0.105)}
SPOTS = [(400, 300), (500, 310), (450, 180)]


def _face(skin):
    def scene(rand):
        noise = np.random.default_rng(6)
        blotches = cv2.GaussianBlur(noise.normal(size=(HEIGHT, WIDTH)), (0, 0), 5)
        blotches *= 0.035 / blotches.std()
        pores = noise.normal(size=(HEIGHT, WIDTH)) * 0.03

        def color(x, y):
            if math.hypot((x - 405) / 26, (y - 235) / 12) < 1 or math.hypot((x - 495) / 26, (y - 235) / 12) < 1:
                pupil = min(math.hypot(x - 405, y - 235), math.hypot(x - 495, y - 235)) < 9
                return (0.1, 0.08, 0.07) if pupil else (0.85, 0.84, 0.83)
            light = 1 + pores[y, x]
            if math.hypot((x - 450) / 40, (y - 375) / 13) < 1:
                return [c * light for c in (min(1, skin[0] * 0.92), skin[1] * 0.55, skin[2] * 0.72)]
            if math.hypot((x - 450) / 130, (y - 285) / 170) < 1:
                spot = min(math.hypot(x - a, y - b) for a, b in SPOTS)
                light *= 1 + blotches[y, x] - 0.18 * math.exp(-(spot / 5) ** 2)
                return [c * light for c in skin]
            if math.hypot((x - 450) / 175, (y - 250) / 200) < 1 and y < 380:
                return [0.10 * (1 + 0.5 * math.sin(x * 0.9 + y * 0.15))] * 3
            return [c * light for c in (0.35, 0.40, 0.48)]
        return color
    return scene


def _peau(app, more=""):
    return json.loads(app.send("peau " + more))


def _until(app, test, timeout=30):
    for _ in range(int(timeout / 0.3)):
        state = _peau(app)
        if test(state):
            return state
        app.send("sleep 0.3")
    return state


def _set(app, name, share):
    x, y, width, height = app.where("app-peau-" + name)
    app.click(x + round(share * width), y + height - 10)
    app.send("sleep 0.9")


def _light(image):
    width, height, data = image
    a = np.frombuffer(bytes(data), np.uint8).reshape(height, width, 3)
    return cv2.cvtColor(a, cv2.COLOR_RGB2GRAY).astype(np.float32)


def _energy(light, small, large):
    """of the detail between those sizes, on the cheeks and the forehead"""
    band = (light if small == 0 else cv2.GaussianBlur(light, (0, 0), small)) \
        - cv2.GaussianBlur(light, (0, 0), large)
    parts = [band[270:340, 350:430], band[270:340, 470:550], band[150:200, 400:500]]
    return float(np.concatenate([p.ravel() for p in parts]).std())


def _outside(a, b):
    """the greatest gap where there is no skin at all"""
    gap = np.abs(a - b)
    y, x = np.mgrid[0:a.shape[0], 0:a.shape[1]]
    far = np.hypot((x - 450) / 145, (y - 285) / 185) > 1
    eyes = (np.hypot((x - 405) / 20, (y - 235) / 8) < 1) | (np.hypot((x - 495) / 20, (y - 235) / 8) < 1)
    mouth = np.hypot((x - 450) / 33, (y - 375) / 8) < 1
    return float(gap[far].max()), float(gap[eyes].max()), float(gap[mouth].mean())


def test_smoothing(app, check):
    for name, skin in SKINS.items():
        _open(app, os.path.join(app.photos, "0_essai.png"), _face(skin))
        app.key("t")
        app.send("sleep 0.6")
        start = _hash(app)
        plain = _light(_export(app, name))
        check.equal("no zone at first", _peau(app)["skin"], False)
        _set(app, "lisser", 0.8)
        s = _until(app, lambda t: t["skin"] and t["values"][SMOOTH] > 50)
        check("%s: the skin is found by the first move" % name, s["skin"] and s["ours"], s)
        check("  the settings of the start", s["values"][1:] == [40, 75], s)
        if name == "claire":
            app.capture("lisse")
        soft = _light(_export(app, name + "-lisse", again=True))
        kept = _energy(soft, 0, 1.2) / _energy(plain, 0, 1.2)
        spots = _energy(soft, 3, 9) / _energy(plain, 3, 9)
        check("  the texture is there", kept > 0.8, kept)
        check("  the spots are softer", spots < 0.65, spots)
        far, eyes, mouth = _outside(plain, soft)
        check("  nothing around", far <= 1, far)
        check("  nor the eyes and the mouth", eyes <= 3 and mouth < 1.5, (eyes, mouth))
        print("         %s: fine detail %.0f %%, spots %.0f %%" % (name, 100 * kept, 100 * spots))
        if _export.same:
            check("  same pixels in the 5.8.0", _export.same[-1][1][0] <= 1, _export.same[-1])
        check("  undone in one step", _undo(app, start) == start and not _peau(app)["skin"])
        # darktable writes the file of the photo in the background, and may be
        # closed before
        app.send("reglages-save")


def test_sliders(app, check):
    _set(app, "lisser", 0.8)
    _until(app, lambda t: t["skin"])
    plain = _light(_export(app, "milieu"))
    _set(app, "texture", 0.02)
    s = _until(app, lambda t: t["values"][TEXTURE] < 10)
    bare = _light(_export(app, "sans-texture"))
    check("the texture goes with its slider", _energy(bare, 0, 1.2) < 0.7 * _energy(plain, 0, 1.2), s)
    _set(app, "texture", 0.98)
    large = []
    for share, test in ((0.02, lambda t: t["values"][SIZE] < 10), (0.98, lambda t: t["values"][SIZE] > 90)):
        _set(app, "taches", share)
        _until(app, test)
        large.append(_energy(_light(_export(app, "taches-%d" % (100 * share))), 5, 12))
    check("larger spots are softened too", large[1] < 0.6 * large[0], large)


def test_zone(app, check):
    app.send("ready")
    without = _pixels(app, "sans-zone")
    app.click_on("app-peau-zone")
    app.send("sleep 1")
    app.send("ready")
    with_it = _pixels(app, "zone")
    gaps = [sum(abs(a - b) for a, b in zip(_at(with_it, x / WIDTH, y / HEIGHT), _at(without, x / WIDTH, y / HEIGHT)))
            for x, y in ((390, 310), (450, 200), (405, 235), (450, 375), (100, 300))]
    check("it is shown on the skin only", _peau(app)["shown"] and min(gaps[:2]) > 60 and max(gaps[2:]) < 20, gaps)
    app.click_on("app-peau-ajouter")
    app.send("sleep 0.4")
    app.drag(*app.on_photo(0.1, 0.9), *app.on_photo(0.3, 0.9), steps=10)
    more = _until(app, lambda t: t["areas"] == 2 and t["share"] > 0)
    check("the brush adds", more["areas"] == 2 and 0.05 < more["share"] < 0.35, more)
    app.click_on("app-peau-enlever")
    app.send("sleep 0.4")
    app.drag(*app.on_photo(0.4, 0.5), *app.on_photo(0.6, 0.5), steps=10)
    less = _until(app, lambda t: t["areas"] == 3 and 0 < t["share"] < more["share"] - 0.005)
    check("and takes away", less["areas"] == 3 and less["share"] < more["share"] - 0.005, less)
    app.capture("zone-corrigee")
    app.key("Escape")
    check.equal("Escape puts the brush down", _peau(app)["mode"], 0)
    _slide_to_zero(app)
    s = _until(app, lambda t: t["values"][SMOOTH] == 0)
    check.equal("at 0 the zone stays", (s["values"][SMOOTH], s["areas"]), (0, 3))
    app.click_on("app-peau-zone")
    app.send("sleep 0.8")
    s = _until(app, lambda t: t["share"] > 0)
    check("and may be shown", s["shown"] and abs(s["share"] - less["share"]) < 0.02, (s, less))
    app.capture("zone-a-zero")
    app.click_on("app-peau-zone")
    drawn = int(_run(app, "locks 300"))
    check("the zone is drawn while a pipe takes its locks", drawn > 0, drawn)
    app.click_on("app-peau-effacer")
    app.send("sleep 0.5")
    check.equal("all is gone", _peau(app)["skin"], False)


def _slide_to_zero(app):
    x, y, width, height = app.where("app-peau-lisser")
    app.drag(x + width // 2, y + height - 10, x - 30, y + height - 10)
    app.send("sleep 0.9")


def test_spots_by_hand(app, check):
    before = app.state()["tools"]["retouche"]["count"]
    check("no search without one", not app.where("app-peau-chercher"))
    app.click_on("app-peau-choisir")
    for x, y in SPOTS:
        app.click(*app.on_photo(x / WIDTH, y / HEIGHT))
    s = _peau(app)
    check.equal("three chosen", (s["marks"], s["checked"]), (3, 3))
    app.click(*app.on_photo(SPOTS[0][0] / WIDTH, SPOTS[0][1] / HEIGHT))
    check.equal("a click unchecks", _peau(app)["checked"], 2)
    app.capture("boutons")
    app.click_on("app-peau-corriger")
    app.send("sleep 0.6")
    check.equal("two corrections", app.state()["tools"]["retouche"]["count"], before + 2)
    check.equal("nothing left to do", _peau(app)["marks"], 0)


def test_always_keep(app, check):
    places = [(x / WIDTH, y / HEIGHT) for x, y in SPOTS]
    line = "search " + " ".join("%.5f %.5f 0.012 %d" % (u, v, i > 0) for i, (u, v) in enumerate(places))
    _peau(app, line)
    app.send("sleep 0.3")
    app.click_on("app-peau-chercher")
    s = _until(app, lambda t: t["marks"] == 3)
    check.equal("a doubtful one is proposed, not checked", (s["marks"], s["checked"]), (3, 2))
    x, y = app.on_photo(*places[0])
    app.click(x, y, button=3)
    app.send("sleep 0.5")
    app.capture("menu")
    app.key("Return")
    s = _until(app, lambda t: t["kept"] == 1, 5)
    check.equal("always kept", (s["kept"], s["marks"]), (1, 2))
    app.click_on("app-peau-annuler")
    app.send("ready")
    app.send("reglages-save")
    app.quit()
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    app.send("sleep 0.6")
    check.equal("still after a restart", _peau(app)["kept"], 1)
    app.capture("garde")
    _peau(app, line)
    app.send("sleep 0.3")
    app.click_on("app-peau-chercher")
    s = _until(app, lambda t: t["marks"] == 2)
    app.send("sleep 0.5")
    check.equal("never proposed again", _peau(app)["marks"], 2)
    app.click_on("app-peau-annuler")
    _peau(app, "search")


def test_no_skin(app, check):
    def wall(rand):
        return lambda x, y: (0.35, 0.40, 0.48 + 0.02 * rand.random())
    _open(app, os.path.join(app.photos, "0_essai.png"), wall)
    app.key("t")
    app.send("sleep 0.6")
    app.click_on("app-peau-zone")
    s = _until(app, lambda t: t["none"])
    check("it says so", s["none"] and app.where("app-peau-aucune") is not None, s)
    app.capture("pas-de-peau")
    check.equal("nothing was made", s["skin"], False)
