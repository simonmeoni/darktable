"""Lot 12: the section "Négatif" under the hand of a person."""

import os

import negatifs

APP = {"pictures": 1, "raw": False}
NAMES = ("0_couleur.tif", "1_gris.tif", "2_unie.tif")


def _all(app):
    app.send("ready")
    return app.state()["tools"]["reglages"]["reglages"]


def _neg(app):
    return _all(app)["negatif"]


def _settle(app, test=lambda n: True, timeout=30):
    app.wait(lambda s: not s["tools"]["reglages"]["reglages"]["negatif"]["busy"]
             and test(s["tools"]["reglages"]["reglages"]["negatif"]), timeout)
    return _neg(app)


def _show(app, name):
    app.send("ready")
    for _ in range(10):
        now = app.state()["photo"]
        if name in str(app.state().get("file", now)):
            return
        app.key("Right")
        app.send("ready")


def _mean(app, name, u0, v0, u1, v1):
    """mean color of a part of the photo shown, 0 to 1"""
    app.send("ready")
    a, b = app.on_photo(u0, v0), app.on_photo(u1, v1)
    pixels = app.pixels(name, a[0], a[1], b[0] - a[0], b[1] - a[1])
    return [sum(p[c] for p in pixels) / len(pixels) for c in range(3)]


def _card(app, name="carte"):
    x, y, side = negatifs.CARD
    width, height = negatifs.WIDTH + 128, negatifs.HEIGHT + 128
    return _mean(app, name, (x + 64 + 12) / width, (y + 64 + 12) / height,
                 (x + 64 + side - 12) / width, (y + 64 + side - 12) / height)


def _undo(app):
    app.key("ctrl+z")
    return _neg(app)


def test_open(app, check):
    app.quit()
    save = lambda name, picture: negatifs.save(os.path.join(app.photos, name), picture)
    save(NAMES[0], negatifs.srgb(negatifs.negative(negatifs.scene())[0]))
    save(NAMES[1], negatifs.srgb(negatifs.negative(negatifs.scene(), color=False)[0]))
    save(NAMES[2], negatifs.scene() * 0 + 0.5)
    app.start()
    app.send("show photo")
    app.send("tool reglages")
    n = _neg(app)
    check("nothing is converted, the section is folded", not n["converted"] and not n["open"], n)
    app.capture("replie")


def test_convert(app, check):
    before = app.state()["history_hash"]
    x, y, width, height = app.where("app-reglages-negatif")
    app.click(x + 60, y + 20)
    app.send("sleep 0.3")
    app.capture("avant")
    dark = _card(app)
    app.click_on("app-negatif-convertir")
    n = _settle(app, lambda n: n["converted"])
    check("one click converts", n["converted"] and n["open"] and not n["elsewhere"], n)
    check("a color film", n["color"])
    check.equal("no doubt with its edge", n["doubt"], "")
    app.capture("apres")
    card = _card(app)
    check("the card is a middle gray", 85 < card[1] < 170 and max(card) - min(card) < 22, card)
    check("and it was orange", dark[0] > dark[2] + 40, dark)
    n = _undo(app)
    check("one undo", not n["converted"] and app.state()["history_hash"] == before, n)
    app.key("ctrl+shift+z")
    check("and again", _neg(app)["converted"])


def test_sliders(app, check):
    start = _card(app)
    for key, value, test in (
            ("ev", 0.7, lambda a, b: b[1] > a[1] + 8),
            ("ev", -0.7, lambda a, b: b[1] < a[1] - 8),
            ("temperature", 60, lambda a, b: b[0] - b[2] > a[0] - a[2] + 8),
            ("teinte", 60, lambda a, b: b[0] + b[2] - 2 * b[1] > a[0] + a[2] - 2 * a[1] + 8)):
        app.send("negatif-set %s %s" % (key, value))
        now = _card(app)
        check("%s %s goes the right way" % (key, value), test(start, now), (start, now))
        n = _undo(app)
        check("one undo for %s" % key, n["values"][key] == 0 and n["converted"], n)
    # what the other sliders do: the photo is a positive for them
    for key, value, test in (
            ("exp", 0.7, lambda a, b: b[1] > a[1] + 8),
            ("tmp", 9000, lambda a, b: b[0] - b[2] > a[0] - a[2] + 8),
            ("tin", 60, lambda a, b: b[0] + b[2] - 2 * b[1] > a[0] + a[2] - 2 * a[1] + 8)):
        app.send("reglages-set %s %s" % (key, value))
        now = _card(app)
        check("the usual %s too" % key, test(start, now), (start, now))
        app.key("ctrl+z")
        app.send("ready")
    check("back where it was", max(abs(a - b) for a, b in zip(start, _card(app))) < 1)


def test_hand(app, check):
    x, y, width, height = app.where("app-negatif-ev")
    app.drag(round(x + 7 + 0.5 * (width - 14)), y + height - 10,
             round(x + 7 + 0.7 * (width - 14)), y + height - 10, steps=20)
    n = _neg(app)
    check("a slider under the hand", 0.4 < n["values"]["ev"] < 1.2, n["values"])
    app.click(round(x + 7 + 0.3 * (width - 14)), y + height - 35, repeat=2)
    check.equal("a double click: zero", _neg(app)["values"]["ev"], 0)
    app.click(x + width - 12, y + 10)
    app.key("ctrl+a")
    app.xdotool("type", "--", "0,5")
    app.key("Return")
    check.equal("typed", _neg(app)["values"]["ev"], 0.5)
    for _ in range(3):
        app.send("sleep 0.6")
        n = _undo(app)
    check("three undos", n["values"]["ev"] == 0 and n["converted"], n)


def test_pickers(app, check):
    base = _neg(app)["base"]
    app.click_on("app-negatif-bord")
    check.equal("the picker is on", _neg(app)["picking"], 1)
    app.click(*app.on_photo(52 / 1028, 0.5))
    n = _settle(app, lambda n: not n["picking"])
    check("the same film where it is bare", n["picking"] == 0
          and max(abs(a / b - 1) for a, b in zip(n["base"], base)) < 0.05, (base, n["base"]))
    app.send("negatif-set temperature 40")
    warm = _card(app)
    app.click_on("app-negatif-gris")
    x, y, side = negatifs.CARD
    app.click(*app.on_photo((x + 64 + side / 2) / 1028, (y + 64 + side / 2) / 728))
    n = _settle(app, lambda n: not n["picking"])
    card = _card(app)
    check("the card is made gray", max(card) - min(card) < 6 < max(warm) - min(warm), (warm, card))
    app.capture("gris")
    n = _undo(app)
    check.equal("one undo", n["values"]["temperature"], 40)


def test_film_auto_revert(app, check):
    x, y, width, height = app.where("app-negatif-film")
    app.click(x + 3 * width // 4, y + height // 2)
    n = _settle(app, lambda n: not n["color"])
    check("black and white", not n["color"] and n["values"]["temperature"] == 0, n)
    app.capture("nb")
    check("what is left of the colors is told", "N&B" in n["doubt"], n["doubt"])
    app.click_on("app-reglages-nb") if app.where("app-reglages-nb") else app.send("reglages-set bw 1")
    card = _card(app)
    check("the usual N&B takes them", max(card) - min(card) < 4, card)
    app.key("ctrl+z")
    app.send("ready")
    app.click_on("app-negatif-auto")
    n = _settle(app)
    check("auto: the film stays", not n["color"], n)
    x, y, width, height = app.where("app-reglages-negatif")
    app.click(x + width - 23, y + 20)
    app.move(x - 100, y)
    n = _neg(app)
    check("the eye", n["off"] and n["converted"], n)
    seen = _card(app)
    check("shows the negative", seen[0] > seen[2] + 40, seen)
    app.click(x + width - 23, y + 20)
    app.move(x - 100, y)
    check("and the positive again", not _neg(app)["off"])
    app.click_on("app-negatif-revenir")
    n = _neg(app)
    check("the negative again", not n["converted"], n)
    check("and the undo of that", _undo(app)["converted"])


def test_others(app, check):
    app.key("Right")
    app.send("ready")
    n = _neg(app)
    check("another photo is not converted", not n["converted"] and not n["open"], n)
    x, y, width, height = app.where("app-reglages-negatif")
    app.click(x + 60, y + 20)
    app.send("sleep 0.3")
    app.click_on("app-negatif-convertir")
    n = _settle(app, lambda n: n["converted"])
    check("the film is black and white", n["converted"] and not n["color"], n)
    app.capture("film-nb")
    app.key("Right")
    app.send("ready")
    before = app.state()["history_hash"]
    x, y, width, height = app.where("app-reglages-negatif")
    app.click(x + 60, y + 20)
    app.send("sleep 0.3")
    app.click_on("app-negatif-convertir")
    n = _settle(app)
    app.capture("unie")
    check("an even photo is told, nothing changes", not n["converted"]
          and app.state()["history_hash"] == before, n)
