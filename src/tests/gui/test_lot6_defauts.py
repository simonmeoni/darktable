"""Lot 6: what the first check of the finished lot had found wrong. The frame of
the photo changes after a zone was found, searches come one upon the other, the
file of the zones is lost."""

import glob
import math
import os
import time

import cv2
import numpy as np

import test_lot6_trouver as trouver
from test_lot6_masques import _slide, _state, _tile, _wait
from test_lot6_modules import HEIGHT, SATURATION, WIDTH, _export, _open, _run
from test_lot6_peau import SKINS, _energy, _face, _light, _peau, _set, _until

APP = {"pictures": 1, "raw": False}
KINDS = (("ciel", trouver.SKY_TILE), ("sujet", trouver.SUBJECT_TILE), ("fond", trouver.BACKGROUND_TILE),
         ("objet", trouver.OBJECT_TILE))


def _photo(app):
    return os.path.join(app.photos, "0_essai.png")


def _array(image):
    width, height, data = image
    return np.frombuffer(bytes(data), np.uint8).reshape(height, width, 3).astype(int)


def _gap(a, b):
    return np.abs(a - b).max(axis=2) if a.shape == b.shape else np.full((1, 1), 999)


def _tool(app, key):
    app.key(key)
    app.send("sleep 0.6")


def _view(app, u, v):
    x, y, width, height = app.state()["shown"]
    return round(x + u * width), round(y + v * height)


def _crop(app, start, end):
    _tool(app, "c")
    app.drag(*_view(app, *start), *_view(app, *end), steps=12)
    app.send("ready")


def _straighten(app):
    _tool(app, "c")
    x, y, width, height = app.where("app-recadrer-redresser")
    app.click(round(x + 7 + 0.7 * (width - 14)), y + height - 10)
    app.send("ready")


def _whole(app):
    _tool(app, "c")
    app.click_on("app-recadrer-zero")
    app.send("ready")


def _make(app, tile, ball=(0.5, 0.65)):
    _tool(app, "m")
    _tile(app, tile)
    if tile == trouver.OBJECT_TILE:
        app.click(*app.on_photo(*ball))
    trouver._found(app, 1)
    _run(app, "set 0 0 -2")
    app.send("ready")


def _clean(app):
    """a new file under an old name keeps what was done to the first"""
    for _ in _state(app)["masks"]:
        _run(app, "remove 0")
    if _peau(app)["skin"]:
        _tool(app, "t")
        app.click_on("app-peau-effacer")
        app.send("sleep 0.3")
    app.send("ready")


def _fresh(app, scene):
    _open(app, _photo(app), scene)
    _clean(app)


def test_frame(app, check):
    """a zone found in a crop or on a tilted photo is the one of the whole photo"""
    for name, tile in KINDS:
        _fresh(app, trouver._scene)
        _run(app, "model %d" % trouver.READY)
        plain = _array(_export(app, "cadre-" + name))
        _make(app, tile)
        whole = _array(_export(app, "cadre-%s-entier" % name, again=True))
        check("%s: it does something" % name, (_gap(whole, plain) > 20).mean() > 0.03)
        _clean(app)
        for way, frame, ball in (("crop", lambda: _crop(app, (0, 0), (0.35, 0.1)), (0.23, 0.6)),
                                 ("tilted", lambda: _straighten(app), (0.5, 0.65))):
            frame()
            _make(app, tile, ball)
            _whole(app)
            again = _array(_export(app, "cadre-%s-%s" % (name, way), again=True))
            gap = _gap(again, whole)
            check("%s, %s: as if it was made on the whole photo" % (name, way), gap.max() <= 1,
                  (int(gap.max()), float((gap > 1).mean())))
            _tool(app, "m")
            _clean(app)
        if _export.same:
            check("  same pixels in the 5.8.0", _export.same[-1][1][0] <= 1, _export.same)


def test_frame_of_the_skin(app, check):
    _fresh(app, _face(SKINS["claire"]))
    plain = _light(_export(app, "demi"))
    _crop(app, (1, 0.5), (0.5, 0.5))
    _tool(app, "t")
    _set(app, "lisser", 0.8)
    s = _until(app, lambda t: t["skin"] and t["values"][0] > 50)
    check("found on half a face", s["skin"], s)
    _whole(app)
    soft = _light(_export(app, "demi-entier", again=True))
    sides = []
    for part in (np.s_[270:340, 350:430], np.s_[270:340, 470:550]):
        band = [cv2.GaussianBlur(i, (0, 0), 3) - cv2.GaussianBlur(i, (0, 0), 9) for i in (soft, plain)]
        sides.append(float(band[0][part].std() / band[1][part].std()))
    check("both cheeks are smoothed", max(sides) < 0.65, sides)


def _large(app):
    """a photo whose search takes some time"""
    app.quit()
    y, x = np.mgrid[0:4000, 0:6000].astype(np.float32) / 4000 * HEIGHT
    x += (WIDTH - x.max()) / 2
    image = np.empty((4000, 6000, 3), np.float32)
    image[:] = (0.85, 0.65, 0.45)
    image[y > 480] = (0.2, 0.4, 0.3)
    image[np.hypot((x - 450) / 110, (y - 330) / 140) < 1] = (0.60, 0.72, 0.90)
    image[np.hypot((x - 450) / 32, (y - 410) / 11) < 1] = (0.42, 0.40, 0.83)
    image *= 1 + np.random.default_rng(3).normal(size=(4000, 6000, 1)).astype(np.float32) * 0.03
    for old in glob.glob(app.photos + "/0_essai*"):
        os.unlink(old)
    for name in ("0_essai.png", "0_essai_b.png"):
        cv2.imwrite(os.path.join(app.photos, name), (np.clip(image, 0, 1) * 255).astype(np.uint8))
    app.start()
    app.send("show photo")
    app.send("ready")
    _clean(app)


def _quiet(app):
    for _ in range(100):
        if not _peau(app)["finding"]:
            break
        app.send("sleep 0.3")
    app.send("sleep 0.3")


def test_one_after_the_other(app, check):
    _large(app)
    _run(app, "slow 2500")
    _run(app, "model %d" % trouver.READY)
    _tool(app, "m")
    _tile(app, trouver.SKY_TILE)
    _tile(app, trouver.SKY_TILE)
    _tile(app, trouver.SUBJECT_TILE)
    check("something is looked for", _state(app)["finding"])
    _quiet(app)
    check.equal("both are made, each once", [m["name"] for m in _state(app)["masks"]], ["Ciel", "Sujet"])
    app.key("ctrl+z")
    app.send("sleep 0.5")
    check.equal("each is a step", [m["name"] for m in _state(app)["masks"]], ["Ciel"])
    _clean(app)


def test_another_photo(app, check):
    _tile(app, trouver.SKY_TILE)
    first = app.state()["photo"]
    app.key("Right")
    app.wait(lambda s: s["photo"] != first, 5)
    _tile(app, trouver.SKY_TILE)
    _quiet(app)
    check.equal("the click on this photo counts", [m["name"] for m in _state(app)["masks"]], ["Ciel"])
    app.key("Left")
    app.wait(lambda s: s["photo"] == first, 5)
    app.send("ready")
    app.send("sleep 0.5")
    check.equal("nothing on the one that was left", _state(app)["masks"], [])


def test_tool_left(app, check):
    _tile(app, trouver.SKY_TILE)
    finding = _state(app)["finding"]
    app.key("t")
    app.send("sleep 0.4")
    app.capture("arretee")
    _quiet(app)
    check("no mask that nobody sees come", finding and _state(app)["masks"] == [], _state(app)["masks"])


def test_skin_and_undo(app, check):
    before = app.state()["history_hash"]
    x, y, width, height = app.where("app-peau-lisser")
    app.click(x + round(0.8 * width), y + height - 10)
    app.send("sleep 0.9")
    finding = _peau(app)["finding"]
    app.capture("attente")
    app.key("ctrl+z")
    app.send("sleep 0.3")
    s = _peau(app)
    check("an undo gives the search up", finding and not s["finding"], (finding, s))
    _quiet(app)
    app.send("sleep 1")
    check.equal("and nothing comes after", (_peau(app)["skin"], app.state()["history_hash"]), (False, before))
    app.click_on("app-peau-zone")
    s = _until(app, lambda t: t["skin"])
    app.send("sleep 1")
    check("the zone alone does not smooth", s["skin"] and _peau(app)["values"][0] == 0, _peau(app))
    app.key("ctrl+z")
    app.send("sleep 0.5")
    check("one step for the zone", not _peau(app)["skin"])
    _run(app, "slow 4000")
    # left for the masks and back before the end
    app.click(x + round(0.8 * width), y + height - 10)
    app.send("sleep 0.9")
    check("it is being looked for", _peau(app)["finding"])
    app.key("m")
    app.send("sleep 0.5")
    check("not any more", not _peau(app)["finding"])
    app.send("sleep 5")
    _run(app, "slow 0")
    app.key("t")
    app.send("sleep 0.5")
    check("given up with the tool", not _peau(app)["skin"])
    app.click_on("app-peau-zone")
    _until(app, lambda t: t["skin"])
    app.send("sleep 1")
    check("what was asked then is forgotten", _peau(app)["values"][0] == 0, _peau(app))


def _lose_file(app):
    app.send("ready")
    app.send("reglages-save")
    app.quit()
    for f in glob.glob(app.photos + "/*.dtdata"):
        os.unlink(f)
    app.start()
    app.send("show photo")
    app.send("ready")


def test_lost_file(app, check):
    for name, tile in KINDS[:1] + KINDS[2:]:
        for inverted in (False, True):
            label = name + (" inversé" if inverted else "")
            _fresh(app, trouver._scene)
            _run(app, "model %d" % trouver.READY)
            plain = _array(_export(app, "perdu"))
            _make(app, tile)
            _run(app, "set 0 %d -80" % SATURATION)
            if inverted:
                _run(app, "invert 0")
            made = _array(_export(app, "perdu-avant", again=True))
            _lose_file(app)
            _run(app, "model %d" % trouver.READY)
            lost = _array(_export(app, "perdu-sans", again=True))
            check("%s: without its file it does nothing" % label, _gap(lost, plain).max() <= 1,
                  int(_gap(lost, plain).max()))
            if _export.same:
                check("  nor in the 5.8.0", _export.same[-1][1][0] <= 1, _export.same)
            _tool(app, "m")
            x, y, width, height = app.where("app-masques-choix-0")
            app.click(x + 20, y + height // 2)
            app.send("sleep 0.4")
            check("  it is told", app.where("app-masques-perdue") is not None)
            if inverted:
                app.capture("perdu-" + name)
            before = _state(app)["masks"]
            app.click_on("app-masques-refaire")
            app.send("sleep 0.5")
            _quiet(app)
            check("  made again", not app.where("app-masques-perdue"))
            check.equal("  the same mask", _state(app)["masks"], before)
            again = _array(_export(app, "perdu-refait", again=True))
            check("  the same pixels", _gap(again, made).max() <= 1, int(_gap(again, made).max()))


def test_lost_skin(app, check):
    _fresh(app, _face(SKINS["claire"]))
    _tool(app, "t")
    _set(app, "lisser", 0.8)
    _until(app, lambda t: t["skin"] and t["values"][0] > 50)
    made = _array(_export(app, "peau-avant"))
    _lose_file(app)
    _tool(app, "t")
    check("it is told", app.where("app-peau-perdue") is not None)
    app.capture("peau-perdue")
    app.click_on("app-peau-refaire")
    app.send("sleep 0.5")
    _quiet(app)
    check("made again", not app.where("app-peau-perdue"))
    again = _array(_export(app, "peau-refaite", again=True))
    check("the same pixels", _gap(again, made).max() <= 1, int(_gap(again, made).max()))


def test_black_and_white(app, check):
    def gray(rand):
        color = _face(SKINS["claire"])(rand)
        return lambda x, y: [sum(color(x, y)) / 3] * 3
    _fresh(app, gray)
    _tool(app, "t")
    app.click_on("app-peau-zone")
    s = _until(app, lambda t: t["none"])
    check("no skin, and what to do is told", s["none"] and app.where("app-peau-aucune") is not None, s)
    app.capture("noir-et-blanc")
    app.click_on("app-peau-ajouter")
    app.send("sleep 0.4")
    app.drag(*app.on_photo(0.42, 0.5), *app.on_photo(0.58, 0.5), steps=10)
    s = _until(app, lambda t: t["skin"])
    check("it can be painted", s["skin"] and not app.where("app-peau-aucune"), s)
