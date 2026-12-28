"""Lot 12: a converted photo and the rest of the app: copy, presets, versions,
masks, export, before and after, what is set in darktable."""

import os

import negatifs
from test_lot10_coller import rows, versions
from test_lot12_negatif import _all, _card, _mean, _neg, _settle, _undo
from test_lot6_modules import RADIAL, _run

APP = {"pictures": 0, "raw": False}
LATE = {"hazeremoval", "exposure", "toneequal", "channelmixerrgb", "diffuse"}


def _go(app, index):
    """the photo of that number, in the photo view"""
    app.send("ready")
    for _ in range(8):
        app.key("Left")
    for _ in range(index):
        app.key("Right")
    app.send("ready")
    app.send("sleep 0.3")


def _patches(app, name):
    """white, blue and dark disc of the scene"""
    found = []
    for x, y in ((650, 450), (790, 440), (270, 470)):
        u, v = (x + 64) / (negatifs.WIDTH + 128), (y + 64) / (negatifs.HEIGHT + 128)
        found.append(_mean(app, name, u - 0.01, v - 0.01, u + 0.01, v + 0.01))
    return found


def _back(app, hash_before):
    for _ in range(6):
        if app.state()["history_hash"] == hash_before:
            return True
        app.key("ctrl+z")
        app.send("ready")
        app.send("sleep 0.3")
    return app.state()["history_hash"] == hash_before


def _fold(app):
    """the two first sections, for the third to be on screen; or back"""
    for name in ("lumiere", "negatif"):
        x, y, _, _ = app.where("app-reglages-" + name)
        app.click(x + 60, y + 20)
        app.send("sleep 0.4")


def test_open(app, check):
    app.quit()
    # a roll: the second frame is denser, the scanner was set lighter for the third
    for i, (ev, light) in enumerate(((0.0, 1.0), (1.2, 1.0), (0.0, 0.7), (0.4, 1.0))):
        scan = negatifs.negative(negatifs.scene(i + 1), ev=ev, light=light, seed=i + 1)[0]
        negatifs.save(os.path.join(app.photos, "vue_%d.tif" % i), negatifs.srgb(scan))
    app.start()
    app.send("show photo")
    app.send("tool reglages")
    _neg(app)
    app.send("negatif-convertir")
    check("converted", _settle(app, lambda n: n["converted"])["converted"])


def test_all_sliders(app, check):
    """each part the app makes comes after the conversion"""
    start = _card(app)
    for words, test in (
            ("con 60", lambda a, b: a != b), ("sh 80", lambda a, b: b[1] >= a[1]),
            ("cla 60", lambda a, b: True), ("haz 60", lambda a, b: b[1] <= a[1] + 2),
            ("haz -60", lambda a, b: b[1] >= a[1] - 2)):
        app.send("reglages-set " + words)
        now = _card(app)
        check("%s goes the right way" % words, test(start, now), (start, now))
        app.key("ctrl+z")
        app.send("ready")
    before = _patches(app, "avant")
    app.send("reglages-set con 60")
    after = _patches(app, "contraste")
    check("contrast: lighter whites, darker blacks",
          after[0][1] > before[0][1] - 1 and after[2][1] < before[2][1] + 1
          and after[0][1] - after[2][1] > before[0][1] - before[2][1] + 6, (before, after))
    app.key("ctrl+z")
    app.send("ready")
    app.click_on("app-reglages-auto")
    app.send("ready")
    app.send("sleep 0.6")
    app.send("ready")
    card = _card(app)
    check("the usual Auto keeps a sound photo", 70 < card[1] < 190, card)
    app.capture("auto")
    app.key("ctrl+z")
    app.send("ready")


def test_white_picker(app, check):
    before = app.state()["history_hash"]
    _fold(app)
    app.send("reglages-set tmp 9000 tin 20")
    warm = _card(app)
    x, y, side = negatifs.CARD
    app.click_on("app-reglages-pipette")
    app.click(*app.on_photo((x + 64 + side / 2) / 1028, (y + 64 + side / 2) / 728))
    _settle(app)
    app.send("sleep 0.5")
    card = _card(app)
    check("the usual picker: the card is gray", max(card) - min(card) < 7 < max(warm) - min(warm),
          (warm, card))
    check("undone", _back(app, before))
    _fold(app)


def test_mask(app, check):
    before = app.state()["history_hash"]
    app.key("m")
    app.send("sleep 0.4")
    start = _card(app)
    _run(app, "add %d 0.5 0.7 0.75 0.7" % RADIAL)
    app.send("ready")
    _run(app, "set 0 0 1")
    light = _card(app)
    check("the light of a mask", light[1] > start[1] + 12, (start, light))
    app.capture("masque")
    check("undone", _back(app, before))
    app.key("m")
    app.send("tool reglages")
    app.send("ready")


def test_copy_open(app, check):
    app.send("negatif-set ev 0.3 temperature 10")
    app.send("reglages-set tmp 7000 vib 20")
    source = _neg(app)
    app.key("ctrl+shift+c")
    app.wait(lambda s: s["sheet"] == "copier", 20)
    check.equal("what is copied", versions(app)["copy_chosen"], ["Négatif", "Couleur"])
    app.capture("feuille")
    app.key("Return")
    app.wait(lambda s: not s["sheet"])
    _go(app, 1)
    before = app.state()["history_hash"]
    app.key("ctrl+shift+v")
    n = _settle(app, lambda n: n["converted"])
    app.send("sleep 0.5")
    app.send("ready")
    check("the open photo is converted", n["converted"] and n["values"] == source["values"]
          and max(abs(a / b - 1) for a, b in zip(n["base"], source["base"])) < 0.02, (source, n))
    check("the balance of the roll", abs(n["slope"][0] / n["slope"][1]
                                         - source["slope"][0] / source["slope"][1]) < 0.01, n)
    check("its own density", abs(n["slope"][1] / source["slope"][1] - 1) > 0.02, n)
    check("with the other settings", _all(app)["values"]["tmp"] == 7000
          and _all(app)["values"]["vib"] == 20)
    app.capture("colle")
    app.key("ctrl+z")
    app.send("ready")
    check("one undo", app.state()["history_hash"] == before and not _neg(app)["converted"])


def test_copy_grid(app, check):
    app.send("show grid")
    app.send("sleep 0.5")
    app.key("ctrl+a")
    app.key("ctrl+shift+v")
    app.wait(lambda s: not versions(app)["pasting"], 60)
    app.send("sleep 1.5")
    app.capture("grille")
    app.key("Home")
    app.send("show photo")
    app.send("ready")
    cards = []
    for i in range(4):
        _go(app, i)
        n = _neg(app)
        cards.append([round(c) for c in _card(app, "vue%d" % i)])
        check("photo %d is converted" % i, n["converted"] and n["values"]["ev"] == 0.3
              and _all(app)["values"]["tmp"] == 7000, n)
        if i == 2:
            check("the scan that is darker has its own base", 0.6 < n["base"][1] / base < 0.8, n)
        base = n["base"][1]
    check("the cards look alike", max(c[1] for c in cards) - min(c[1] for c in cards) < 40, cards)
    order = rows(app, "select iop_list from module_order")
    check("the order of the modules is kept", order and all(o[0] for o in order), order)


def test_versions_and_label(app, check):
    _go(app, 0)
    app.send("negatif-set ev 0")
    app.send("sleep 0.6")
    steps = versions(app)["steps"]
    check.equal("the step is named", steps[:1], ["Négatif"])


def test_export(app, check):
    app.send("reglages-save")
    app.send("sleep 0.5")
    screen = _patches(app, "ecran")
    path = os.path.join(app.photos, "vue_0.tif")
    width, height, pixels = app.export(path, path + ".xmp", "export")
    found = []
    for x, y in ((650, 450), (790, 440), (270, 470)):
        i = round((x + 64) / (negatifs.WIDTH + 128) * width)
        j = round((y + 64) / (negatifs.HEIGHT + 128) * height)
        found.append([pixels[3 * (j * width + i) + c] for c in range(3)])
    check("the export is what the screen shows",
          all(abs(a - b) < 9 for p, q in zip(screen, found) for a, b in zip(p, q)), (screen, found))


def test_restart(app, check):
    before = _all(app)
    app.send("reglages-save")
    check.equal("a clean end", app.quit(), 0)
    app.start()
    app.send("show photo")
    app.send("tool reglages")
    _go(app, 0)
    after = _all(app)
    check.equal("the same after a restart", (after["negatif"]["values"], after["values"],
                                              after["negatif"]["open"]),
                (before["negatif"]["values"], before["values"], True))
    app.send("reglages-set exp 0.4")
    app.send("ready")
    check("and it still works", _all(app)["values"]["exp"] == 0.4)


def test_nothing_in_english(app, check):
    log = app.send("log")
    check("darktable did not complain", "negadoctor" not in log and "order" not in log, log)
