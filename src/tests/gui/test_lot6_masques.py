"""Lot 6: the panel "Masques" and the masks made by hand on the photo."""

import os

from test_lot6_modules import _open

APP = {"pictures": 1}
BRUSH, LINEAR, RADIAL, LIGHT, COLOR, PIXELS = range(6)
# the tiles: subject, sky, background and object come first
FIRST = 4
EXPOSURE, CONTRAST, HIGHLIGHTS, SHADOWS, TEMPERATURE, SATURATION, TEXTURE, CLARITY = range(8)


def _state(app):
    return app.state()["tools"]["masques"]


def _wait(app, test, timeout=8):
    return app.wait(lambda s: test(s["tools"]["masques"]), timeout)["tools"]["masques"]


def _undo(app, masks, times=1):
    """to those masks: an undo may write the order of the modules with other
    numbers, so the hash of the history says nothing"""
    for _ in range(times):
        app.key("ctrl+z")
    return _wait(app, lambda t: t["masks"] == masks, 4)["masks"]


def _tile(app, index):
    """three in a row"""
    x, y, width, height = app.where("app-masques-outils")
    column, row, rows = index % 3, index // 3, 3
    app.click(round(x + width * (column + 0.5) / 3), round(y + height * (row + 0.5) / rows))


def _drag(app, a, b, steps=10):
    app.drag(*app.on_photo(*a), *app.on_photo(*b), steps=steps)


def _slide(app, name, at, steps=10):
    """the handle of a slider, from where it is to at, 0 to 1"""
    x, y, width, height = app.where("app-masques-" + name)
    app.click(round(x + 7 + at * (width - 14)), y + height - 10)


def _pixels(app, name):
    """without the marks: the pointer and the handles away"""
    app.send("ready")
    app.move(700, 20)
    app.send("sleep 0.3")
    x, y, width, height = app.state()["shown"]
    pixels = app.pixels(name, round(x), round(y), round(width), round(height))
    return round(width), round(height), pixels


def _at(image, u, v, size=6):
    width, height, pixels = image
    cx, cy = int(u * width), int(v * height)
    found = [pixels[y * width + x] for y in range(cy - size, cy + size)
             for x in range(cx - size, cx + size)]
    return [sum(p[c] for p in found) / len(found) for c in range(3)]


def test_empty(app, check):
    _open(app, os.path.join(app.photos, "0_essai.png"))
    app.key("m")
    app.send("sleep 0.4")
    check("the panel says what to do", app.where("app-masques-vide") is not None)
    check("no list yet", not app.where("app-masques-liste"))
    check("no settings yet", not app.where("app-masques-reglages"))
    check("the icon has no dot", not _state(app)["masks"])
    app.capture("vide")


def test_linear(app, check):
    before = _pixels(app, "avant")
    app.key("l")
    check.equal("L takes the gradient", _state(app)["tool"], FIRST + LINEAR)
    app.screenshot("message")
    _drag(app, (0.5, 0.2), (0.5, 0.6))
    s = _wait(app, lambda t: t["masks"])
    check.equal("a mask", [m["name"] for m in s["masks"]], ["Dégradé droit"])
    n = s["masks"][0]["areas"][0]["numbers"]
    check("from where to where", max(abs(a - b) for a, b in zip(n, (0.5, 0.2, 0.5, 0.6))) < 0.01, n)
    check("it is chosen", s["chosen"] == s["masks"][0]["id"])
    check.equal("the tool is put down", s["tool"], -1)
    check("its zone is shown", s["zone"])
    app.send("ready")
    share = _state(app)["share"]
    check("the top of the photo is in it", 0.33 < share < 0.47, share)
    image = _pixels(app, "droit")
    a, b = _at(before, 0.9, 0.1), _at(image, 0.9, 0.1)
    check("red where it is full", b[0] - a[0] > 40 and b[1] - a[1] < 15, (a, b))
    a, b = _at(before, 0.9, 0.8), _at(image, 0.9, 0.8)
    check("nothing where it ends", max(abs(p - q) for p, q in zip(a, b)) < 2, (a, b))


def test_handles(app, check):
    start = _state(app)["masks"]
    _drag(app, (0.5, 0.6), (0.5, 0.9))
    n = _state(app)["masks"][0]["areas"][0]["numbers"]
    check("the end follows its handle", abs(n[3] - 0.9) < 0.01 and abs(n[1] - 0.2) < 0.01, n)
    _drag(app, (0.5, 0.55), (0.6, 0.45))
    n = _state(app)["masks"][0]["areas"][0]["numbers"]
    check("the middle moves all of it", abs(n[0] - 0.6) < 0.01 and abs(n[1] - 0.1) < 0.01
          and abs(n[3] - 0.8) < 0.01, n)
    app.screenshot("poignees")
    check.equal("one undo for each", _undo(app, start, 2), start)
    app.key("h")
    _drag(app, (0.5, 0.6), (0.5, 0.9))
    check.equal("hidden, they are not caught", _state(app)["masks"], start)
    app.key("h")


def test_settings(app, check):
    start = _state(app)["masks"]
    before = _pixels(app, "avant-reglage")
    _slide(app, "exposition", 0.25)
    s = _wait(app, lambda t: t["masks"][0]["values"][EXPOSURE] < -1)
    value = s["masks"][0]["values"][EXPOSURE]
    check("the exposure of the mask", -2.2 < value < -1.8, value)
    check("the zone steps aside", not s["zone"])
    image = _pixels(app, "assombri")
    a, b = _at(before, 0.9, 0.85), _at(image, 0.9, 0.85)
    check("the rest of the photo stays", max(abs(p - q) for p, q in zip(a, b)) < 2, (a, b))
    check("darker inside", sum(_at(image, 0.9, 0.12)) < 0.75 * sum(_at(before, 0.9, 0.12)))
    check.equal("one undo", _undo(app, start), start)
    # a drag over the whole rail, as fast as a hand
    _state(app)
    x, y, width, height = app.where("app-masques-exposition")
    app.drag(x + width // 2, y + height - 10, x + 20, y + height - 10, steps=40)
    app.send("ready")
    s = _state(app)
    check("the slider answers in less than 100 ms", s["slowest_write"] < 100, s["slowest_write"])
    print("    write %.1f ms, shown after %.0f ms" % (s["slowest_write"], s["slowest_shown"]))
    check.equal("one undo for the whole drag", _undo(app, start), start)
    # what is made at the first move of another setting
    _slide(app, "saturation", 0.1)
    s = _wait(app, lambda t: t["masks"][0]["values"][SATURATION] < 0)
    print("    first move of a setting: %.1f ms" % s["slowest_write"])
    check.equal("one undo with the module it needs", _undo(app, start), start)


def test_brush(app, check):
    app.key("b")
    check.equal("nothing is chosen for a new mask", _state(app)["chosen"], 0)
    _drag(app, (0.2, 0.3), (0.45, 0.3), steps=20)
    s = _wait(app, lambda t: len(t["masks"]) == 2)
    check.equal("a second mask", [m["name"] for m in s["masks"]], ["Dégradé droit", "Pinceau"])
    check.equal("the brush stays in hand", s["tool"], FIRST + BRUSH)
    app.send("ready")
    first = _state(app)["share"]
    _drag(app, (0.2, 0.7), (0.45, 0.7), steps=20)
    s = _wait(app, lambda t: t["masks"][1]["areas"][0]["strokes"] == 2)
    check.equal("a second stroke goes with the first", len(s["masks"]), 2)
    app.send("ready")
    second = _state(app)["share"]
    check("and makes the zone larger", second > 1.6 * first > 0, (first, second))
    app.click_on("app-masques-gomme")
    check("the eraser", _state(app)["erasing"])
    _drag(app, (0.15, 0.7), (0.5, 0.7), steps=20)
    _wait(app, lambda t: t["masks"][1]["areas"][0]["strokes"] == 3)
    app.send("ready")
    third = _state(app)["share"]
    check("takes it away", third < 1.25 * first, (first, second, third))
    app.capture("pinceau")
    app.click_on("app-masques-gomme")
    size = _state(app)["size"]
    app.move(*app.on_photo(0.5, 0.5))
    app.key("bracketright")
    check("] makes it larger", _state(app)["size"] > size)
    app.key("Escape")
    s = _state(app)
    check("Escape puts it down, the mask stays chosen", s["tool"] == -1 and s["chosen"], s["tool"])


def test_combine(app, check):
    app.click_on("app-masques-soustraire")
    check.equal("then a tool is to be chosen", _state(app)["combine"], 1)
    app.capture("soustraire")
    app.key("r")
    _drag(app, (0.3, 0.3), (0.4, 0.4))
    s = _wait(app, lambda t: len(t["masks"][1]["areas"]) == 2)
    area = s["masks"][1]["areas"][1]
    check("a round gradient taken from the brush",
          area["kind"] == RADIAL and area["factor"] and area["inverse"], area)
    n = area["numbers"]
    check("as traced", abs(n[2] - 0.15) < 0.01 and abs(n[3] - 0.1) < 0.01, n)
    app.send("ready")
    before = _state(app)["share"]
    app.screenshot("rond")
    app.click_on("app-masques-inverser")
    s = _wait(app, lambda t: t["masks"][1]["inverted"])
    app.send("ready")
    after = _state(app)["share"]
    check("inverted: the rest", abs(before + after - 1) < 0.02, (before, after))
    app.click_on("app-masques-inverser")
    _wait(app, lambda t: not t["masks"][1]["inverted"])
    # the right handle turns it
    _drag(app, (0.4, 0.3), (0.3, 0.45))
    n = _state(app)["masks"][1]["areas"][1]["numbers"]
    check("a handle turns and stretches it", abs(n[5] - 90) < 1 and abs(n[2] - 0.15) < 0.01, n)


def test_light_and_color(app, check):
    app.key("Escape")
    check.equal("Escape: nothing is chosen", _state(app)["chosen"], 0)
    _tile(app, FIRST + LIGHT)
    s = _wait(app, lambda t: len(t["masks"]) == 3)
    check.equal("a range of light", s["masks"][2]["areas"][0]["numbers"][:2], [60, 100])
    app.send("ready")
    light = _state(app)["share"]
    check("the light part of it", 0.05 < light < 0.7, light)
    app.capture("lumiere")
    _slide(app, "de", 0.2)
    _wait(app, lambda t: t["masks"][2]["areas"][0]["numbers"][0] < 30)
    app.send("ready")
    check("wider", _state(app)["share"] > light + 0.1, (light, _state(app)["share"]))
    app.key("Escape")
    _tile(app, FIRST + COLOR)
    check.equal("the color is to be clicked", _state(app)["tool"], FIRST + COLOR)
    # the fifth of nine colors
    app.click(*app.on_photo(4.5 / 9, 0.6))
    s = _wait(app, lambda t: len(t["masks"]) == 4, 30)
    check.equal("a range of color", [a["kind"] for a in s["masks"][-1]["areas"]], [COLOR])
    app.send("ready")
    share = _state(app)["share"]
    check("about one of the nine", 0.06 < share < 0.25, share)
    image = _pixels(app, "couleur")
    app.click_on("app-masques-zone")
    plain = _pixels(app, "couleur-sans")
    for i, inside in ((4, True), (1, False), (7, False), (8, False)):
        u = (i + 0.5) / 9
        gap = _at(image, u, 0.7)[0] - _at(plain, u, 0.7)[0]
        check("color %d is %s" % (i, "in it" if inside else "not"), gap > 25 if inside else gap < 8, gap)


def test_width(app, check):
    x, _, width, _ = app.state()["zones"]["right"]
    for name in ("outils", "carte", "supprimer-0", "exposition"):
        place = app.where("app-masques-" + name)
        check("%s fits in the panel" % name, place[0] >= x and place[0] + place[2] <= x + width, place)


def test_list(app, check):
    names = [m["name"] for m in _state(app)["masks"]]
    check.equal("the list", names, ["Dégradé droit", "Pinceau", "Lumière", "Couleur"])
    app.click_on("app-masques-choix-1")
    s = _state(app)
    check.equal("a click chooses", s["chosen"], s["masks"][1]["id"])
    app.click_on("app-masques-oeil-1")
    check("its eye", _wait(app, lambda t: t["masks"][1]["off"])["masks"][1]["off"])
    app.capture("liste")
    app.click_on("app-masques-oeil-1")
    _wait(app, lambda t: not t["masks"][1]["off"])
    app.click_on("app-masques-nom")
    app.key("ctrl+a")
    app.xdotool("type", "--delay", "20", "Mon visage")
    app.key("Return")
    s = _wait(app, lambda t: t["masks"][1]["name"] == "Mon visage")
    check.equal("a new name", s["masks"][1]["name"], "Mon visage")
    check("the keyboard is back to the photo", app.state()["focus"] != "GtkEntry", app.state()["focus"])
    start = _state(app)["masks"]
    app.click_on("app-masques-supprimer-1")
    s = _wait(app, lambda t: len(t["masks"]) == 3)
    check.equal("one is gone", [m["name"] for m in s["masks"]], ["Dégradé droit", "Lumière", "Couleur"])
    check.equal("and comes back", _undo(app, start), start)
    check.equal("with its name", _state(app)["masks"][1]["name"], "Mon visage")
    app.click_on("app-masques-choix-0")
    app.click_on("app-masques-couleur-2")
    app.send("sleep 0.3")
    image = _pixels(app, "bleu")
    check("the zone in blue", _state(app)["zone"] and _at(image, 0.9, 0.1)[2] > _at(image, 0.9, 0.1)[0])
    app.click_on("app-masques-couleur-0")


def test_other_photo(app, check):
    masks = _state(app)["masks"]
    app.key("Right")
    app.send("ready")
    s = _state(app)
    check.equal("the next photo has none", (s["masks"], s["chosen"]), ([], 0))
    app.key("Left")
    app.send("ready")
    check.equal("the first one still has them", _state(app)["masks"], masks)


def test_tilted_and_cropped(app, check):
    """a raw, tilted and cropped: the mask is where it was traced"""
    app.key("Right")
    app.send("ready")
    app.key("c")
    app.send("sleep 0.5")
    x, y, width, height = app.where("app-recadrer-redresser")
    app.click(x + round(0.6 * width), y + height - 10)
    app.send("ready")
    app.key("m")
    app.send("ready")
    app.send("sleep 0.5")
    app.key("r")
    _drag(app, (0.3, 0.7), (0.4, 0.76))
    s = _wait(app, lambda t: t["masks"])
    check("a round gradient", s["masks"] and s["masks"][0]["areas"][0]["kind"] == RADIAL)
    app.send("ready")
    app.key("h")
    image = _pixels(app, "tourne")
    app.click_on("app-masques-zone")
    plain = _pixels(app, "tourne-sans")
    gaps = []
    for u, v in ((0.3, 0.7), (0.5, 0.7), (0.3, 0.55), (0.1, 0.1), (0.8, 0.9)):
        a, b = _at(image, u, v, 3), _at(plain, u, v, 3)
        gaps.append(sum(abs(p - q) for p, q in zip(a, b)))
    check("red where it was traced, and nowhere else", gaps[0] > 60 and max(gaps[1:]) < 6, gaps)
    _state(app)
    x, y, width, height = app.where("app-masques-exposition")
    app.drag(x + width // 2, y + height - 10, x + 30, y + height - 10, steps=20)
    app.send("ready")
    s = _state(app)
    print("    raw: write %.1f ms, shown after %.0f ms" % (s["slowest_write"], s["slowest_shown"]))
    check("the slider answers in less than 100 ms", 0 < s["slowest_write"] < 100, s["slowest_write"])
    dark = _pixels(app, "tourne-sombre")
    gaps = [sum(_at(plain, u, v, 3)) - sum(_at(dark, u, v, 3)) for u, v in ((0.3, 0.7), (0.8, 0.9))]
    check("so does its setting", gaps[0] > 30 and abs(gaps[1]) < 6, gaps)
    app.key("h")
