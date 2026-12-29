"""Lot 6: what the app finds by itself. The sky is calculated. The subject, the
background and an object need a model: a stub stands for it here, that takes for
one thing what has the color of the point asked about."""

import math
import os

from test_lot6_masques import _at, _pixels, _slide, _state, _tile, _undo, _wait
from test_lot6_modules import HEIGHT, WIDTH, _difference, _export, _mean, _open, _run

APP = {"pictures": 1}
PIXELS = 5
SUBJECT_TILE, SKY_TILE, BACKGROUND_TILE, OBJECT_TILE = range(4)
SUBJECT, SKY, OBJECT = range(3)
NONE, MISSING, READY = range(3)


def _scene(rand):
    """a red ball in a field, under a sky with a cloud"""
    def color(x, y):
        grain = 0.02 * (rand.random() - 0.5)
        if math.hypot(x - 450, y - 380) < 90:
            c = (0.75, 0.18, 0.15)
        elif y > 300 + 25 * math.sin(x / 80):
            t = 0.06 * math.sin(x / 3) * math.sin(y / 4)
            c = (0.30 + t, 0.40 + t, 0.20 + t)
        else:
            t = y / HEIGHT
            cloud = max(0, 1 - math.hypot((x - 250) / 110, (y - 120) / 40)) ** 0.5
            c = [a + (0.93 - a) * cloud for a in (0.30 + 0.5 * t, 0.50 + 0.4 * t, 0.85)]
        return [v + grain for v in c]
    return color


def _found(app, count, timeout=40):
    """the masks, once there are that many and nothing is looked for"""
    return _wait(app, lambda t: len(t["masks"]) == count and not t["finding"], timeout)


def _zone(app, name):
    """red where the zone is: the gap with the photo without it"""
    app.send("ready")
    with_it = _pixels(app, name)
    app.click_on("app-masques-zone")
    without = _pixels(app, name + "-sans")
    app.click_on("app-masques-zone")

    def shown(u, v):
        return sum(abs(a - b) for a, b in zip(_at(with_it, u, v), _at(without, u, v))) > 40
    return shown


def test_sky_without_model(app, check):
    _open(app, os.path.join(app.photos, "0_essai.png"), _scene)
    _run(app, "model %d" % NONE)
    app.key("m")
    app.send("sleep 0.4")
    _tile(app, SKY_TILE)
    s = _found(app, 1)
    check("a mask", len(s["masks"]) == 1)
    area = s["masks"][0]["areas"][0]
    check.equal("the sky", (s["masks"][0]["name"], area["kind"], area["found"]), ("Ciel", PIXELS, SKY))
    check.equal("nothing in hand", s["tool"], -1)
    shown = _zone(app, "ciel")
    check("over the sky and the cloud", shown(0.7, 0.2) and shown(0.28, 0.2) and shown(0.1, 0.4))
    check("not over the ground nor the ball", not shown(0.1, 0.8) and not shown(0.5, 0.65))
    plain = _export(app, "ciel-vide")
    _slide(app, "exposition", 0.2)
    _wait(app, lambda t: t["masks"][0]["values"][0] < -1)
    dark = _export(app, "ciel-sombre", again=True)
    top = [_mean(i, 0.6, 0.1, 0.9, 0.3) for i in (plain, dark)]
    bottom = [_mean(i, 0.05, 0.75, 0.3, 0.95) for i in (plain, dark)]
    check("the sky is darker", sum(top[1]) < 0.7 * sum(top[0]), top)
    check("not the ground", max(abs(a - b) for a, b in zip(*bottom)) < 1.0, bottom)
    if _export.same:
        check("same pixels in the 5.8.0", _export.same[-1][1][0] <= 1, _export.same)


def test_no_model_in_this_app(app, check):
    before = _state(app)["masks"]
    app.move(700, 20)
    app.send("sleep 0.6")
    x, y, width, height = app.where("app-masques-outils")
    light = []
    for tile in (SKY_TILE, SUBJECT_TILE, 2, 3, 4):
        pixels = app.pixels("tuiles", x + width * (tile % 3) // 3 + 4, y + height * (tile // 3) // 3 + 4,
                            width // 3 - 12, height // 3 - 12)
        light.append(max(map(sum, pixels)))
    check("sky and brush are lit", min(light[0], light[4]) > 450, light)
    check("subject, background and object are not", max(light[1:4]) < 350, light)
    _tile(app, SUBJECT_TILE)
    app.send("sleep 0.3")
    check("a click does nothing", not _state(app)["model_asked"])
    app.move(x + width // 6 + 3, y + height // 6)
    app.send("sleep 1.5")
    app.screenshot("sans-modele-bulle")
    check.equal("the bubble says why", app.send("tooltip app-masques-sujet"),
                "Cette version de l’app a été faite sans Sujet, Fond et Objet")
    app.key("s")
    app.send("sleep 0.3")
    check("the key says so too", app.where("app-masques-modele-texte") is not None)
    check("nothing to download", not app.where("app-masques-modele-telecharger"))
    app.capture("sans-modele")
    check.equal("no mask, no guess", _state(app)["masks"], before)


def test_download(app, check):
    before = _state(app)["masks"]
    _run(app, "model %d" % MISSING)
    _tile(app, SUBJECT_TILE)
    app.send("sleep 0.8")
    check("a button", app.where("app-masques-modele-telecharger") is not None)
    app.capture("modele")
    app.send("sleep 1.5")
    s = _state(app)
    check.equal("nothing begins by itself", (s["model"], s["masks"]), (MISSING, before))
    app.click_on("app-masques-modele-telecharger")
    app.send("sleep 0.4")
    app.capture("telechargement")
    s = _found(app, 2)
    check.equal("the model is there, and what was asked for is done",
                (s["model"], [m["name"] for m in s["masks"]]), (READY, ["Ciel", "Sujet"]))
    check("the message is gone", not app.where("app-masques-modele-texte"))
    shown = _zone(app, "sujet")
    check("over the ball", shown(0.5, 0.63) and shown(0.45, 0.6))
    check("not around it", not shown(0.7, 0.2) and not shown(0.1, 0.8))


def test_background(app, check):
    _tile(app, BACKGROUND_TILE)
    s = _found(app, 3)
    check.equal("its name", s["masks"][2]["name"], "Fond")
    shown = _zone(app, "fond")
    check("around the ball", shown(0.7, 0.2) and shown(0.1, 0.8) and not shown(0.5, 0.63))


def test_object(app, check):
    app.key("s")
    check.equal("S takes it", _state(app)["tool"], OBJECT_TILE)
    masks = _state(app)["masks"]
    app.click(*app.on_photo(0.5, 0.65))
    s = _found(app, 4)
    check.equal("its name", s["masks"][3]["name"], "Objet")
    shown = _zone(app, "objet")
    check("the ball", shown(0.5, 0.63) and not shown(0.1, 0.8) and not shown(0.7, 0.2))
    check.equal("one step takes it away", _undo(app, masks), masks)


def test_combined(app, check):
    """the sky, less what is painted on it: like any other area"""
    x, y, width, height = app.where("app-masques-choix-0")
    app.click(x + 20, y + height // 2)
    app.send("sleep 0.3")
    app.click_on("app-masques-soustraire")
    app.key("s")
    app.click(*app.on_photo(0.5, 0.65))
    s = _wait(app, lambda t: len(t["masks"][0]["areas"]) == 2 and not t["finding"], 30)
    area = s["masks"][0]["areas"][1]
    check("the object goes with the chosen mask", area["inverse"] and area["factor"] and area["found"] == OBJECT)
    check.equal("no other mask", len(s["masks"]), 3)


def test_failed_download(app, check):
    _run(app, "model %d fail" % MISSING)
    masks = _state(app)["masks"]
    _tile(app, BACKGROUND_TILE)
    app.send("sleep 0.8")
    app.click_on("app-masques-modele-telecharger")
    app.send("sleep 2")
    app.capture("echec")
    s = _state(app)
    check.equal("nothing has changed", (s["model"], s["masks"], s["model_asked"]), (MISSING, masks, True))
    app.key("Escape")


def test_kept(app, check):
    """found again after the app is closed: the pixels are beside the photo"""
    masks = _state(app)["masks"]
    app.send("ready")
    before = _export(app, "avant")
    app.quit()
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("m")
    app.send("sleep 0.5")
    check.equal("the same masks", [m["areas"] for m in _state(app)["masks"]], [m["areas"] for m in masks])
    after = _export(app, "apres")
    check("the same pixels", _difference(before[2], after[2])[0] <= 1)
