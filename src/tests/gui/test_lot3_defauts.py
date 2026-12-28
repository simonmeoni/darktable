"""lot 3, what a second look found: steps of undo made fast, a view that moves
during a stroke, Escape, shapes made in darktable, a source chosen by hand."""

import base64
import glob
import os
import re
import struct
import time
import zlib

from test_lot3_retouche import (DUSTS, HAIR, HEIGHT, WIDTH, _click, _dark, _defects, _retouche,
                                _settle, _view)

APP = {"pictures": 1}
GAPS = (0.0, 0.05, 0.12, 0.2, 0.3, 0.4)


def _hash(app):
    return app.state()["history_hash"]


def _fast(app, *keys, gap=0.0, to=None):
    """to: the history awaited. Then a little longer, to see it stay there"""
    for key in keys:
        app.xdotool("key", key)
        time.sleep(gap)
    if to:
        app.wait(lambda s: s["history_hash"] == to, 3)
    app.send("sleep 0.15")


def test_open(app, check):
    app.quit()
    _defects(os.path.join(app.photos, "0_defauts.png"))
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    app.send("sleep 0.4")
    _settle(app)
    check.equal("no correction", _retouche(app)["count"], 0)


def test_corrections_made_fast(app, check):
    """each click is a step, however close they are"""
    start = _hash(app)
    places = [tuple(map(round, _view(app, *d))) for d in DUSTS]
    for x, y in places:
        app.xdotool("mousemove", x, y, "click", 1)
        time.sleep(0.1)
    _settle(app)
    check.equal("three corrections", _retouche(app)["count"], 3)
    three = _hash(app)
    for left in (2, 1, 0):
        app.key("ctrl+z")
        check.equal("Cmd Z leaves %d" % left, _retouche(app)["count"], left)
    check.equal("as at the start", _hash(app), start)
    _fast(app, *["ctrl+shift+z"] * 3, to=three)
    check.equal("Cmd Maj Z three times", (_retouche(app)["count"], _hash(app)), (3, three))


def test_other_source_fast(app, check):
    _click(app, *DUSTS[1])
    _settle(app)
    hashes = [_hash(app)]
    for _ in range(3):
        app.xdotool("key", "slash")
        hashes.append(_hash(app))
    check.equal("three other sources", len(set(hashes)), 4)
    for i in (2, 1, 0):
        app.key("ctrl+z")
        check.equal("Cmd Z after /, %d left" % i, _hash(app), hashes[i])


def test_undo_and_redo_at_any_speed(app, check):
    _fast(app, "ctrl+z", "ctrl+z")
    _settle(app)
    check.equal("one correction left", _retouche(app)["count"], 1)
    hashes = [_hash(app)]
    for d in DUSTS[1:]:
        _click(app, *d)
        hashes.append(_hash(app))
    for gap in GAPS:
        wrong = []
        for i in range(20):
            _fast(app, "ctrl+z", "ctrl+z", gap=gap, to=hashes[0])
            if _hash(app) != hashes[0]:
                wrong.append((i, "undo", hashes.index(_hash(app)) if _hash(app) in hashes else "?"))
            _fast(app, "ctrl+shift+z", "ctrl+shift+z", gap=gap, to=hashes[2])
            if _hash(app) != hashes[2]:
                wrong.append((i, "redo", hashes.index(_hash(app)) if _hash(app) in hashes else "?"))
            if wrong:
                break
        check.equal("20 rounds, %.2f s apart" % gap, wrong, [])
        _fast(app, "ctrl+shift+z", "ctrl+shift+z", "ctrl+shift+z")


def test_opening_and_leaving_is_no_step(app, check):
    before = _hash(app)
    app.key("e")
    app.key("t")
    _settle(app)
    check.equal("the same history", _hash(app), before)
    for left in (2, 1, 0):
        _fast(app, "ctrl+z")
        check.equal("Cmd Z leaves %d" % left, _retouche(app)["count"], left)


def test_escape_while_painting(app, check):
    before = _hash(app)
    a, b = [tuple(map(round, _view(app, *p))) for p in HAIR[:2]]
    app.xdotool("mousemove", *a, "mousedown", 1, "mousemove", a[0] + 10, a[1], "mousemove", *b)
    app.send("sleep 0.1")
    app.xdotool("key", "Escape")
    app.xdotool("mousemove", b[0] + 15, b[1] + 15)
    app.xdotool("mouseup", 1)
    _settle(app)
    check("still in the photo, the tool open", app.where("app-retouche-size"))
    check.equal("nothing was added", (_retouche(app)["count"], _hash(app)), (0, before))
    # and only that: the next one works, the chosen one stays chosen
    _click(app, *DUSTS[0])
    _settle(app)
    chosen = _retouche(app)["chosen"]
    app.xdotool("mousemove", *a, "mousedown", 1, "mousemove", a[0] + 10, a[1], "mousemove", *b)
    app.xdotool("key", "Escape")
    app.xdotool("mouseup", 1)
    _settle(app)
    r = _retouche(app)
    check.equal("the chosen one stays", (r["count"], r["chosen"]), (1, chosen))
    app.key("ctrl+z")


def _far(stroke, line):
    """how far the points of a stroke are at most from a line, in pixels"""
    worst = 0
    for x, y in zip(stroke[::2], stroke[1::2]):
        x, y = x * WIDTH, y * HEIGHT
        best = 1e9
        for (ax, ay), (bx, by) in zip(line, line[1:]):
            dx, dy = bx - ax, by - ay
            t = max(0, min(1, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy)))
            best = min(best, ((x - ax - t * dx) ** 2 + (y - ay - t * dy) ** 2) ** 0.5)
        worst = max(worst, best)
    return worst


def test_zoom_in_the_middle_of_a_stroke(app, check):
    line = ((1000, 1500), (1400, 1530))
    middle = tuple((a + b) / 2 for a, b in zip(*line))

    def paint(change, back=None):
        def go(a, b):
            for i in range(1, 9):
                p = [a[k] + (b[k] - a[k]) * i / 8 for k in (0, 1)]
                app.xdotool("mousemove", *map(round, _view(app, *p)))
        app.xdotool("mousemove", *map(round, _view(app, *line[0])), "mousedown", 1)
        go(line[0], middle)
        change()
        app.send("sleep 0.3")
        go(middle, line[1])
        app.capture("zoom-en-cours")
        app.xdotool("mouseup", 1)
        _settle(app)
        if back:
            back()
            _settle(app)
        c = _retouche(app)["corrections"][-1]
        ends = [abs(c["points"][k] * (WIDTH, HEIGHT)[k] - line[0][k]) for k in (0, 1)] + \
               [abs(c["points"][k - 2] * (WIDTH, HEIGHT)[k] - line[1][k]) for k in (0, 1)]
        far = max(_far(c["points"], line), *ends)
        app.key("ctrl+z")
        _settle(app)
        return far

    far = paint(lambda: app.xdotool("key", "z"), lambda: app.key("z"))
    check("Z during a stroke: it stays on the photo", far < 6, far)
    far = paint(lambda: app.xdotool("click", 4, "click", 4),
                lambda: (app.key("z"), app.key("z") if app.state()["detail"] else None))
    check("the wheel too", far < 6, far)
    if app.state()["detail"]:
        app.key("z")
    _settle(app)


def test_a_source_by_hand_stays(app, check):
    _click(app, *DUSTS[0])
    _settle(app)
    c = _retouche(app)["corrections"][0]
    sx, sy = map(round, _view(app, c["source"][0] * WIDTH, c["source"][1] * HEIGHT))
    app.drag(sx, sy, sx - 30, sy + 40)
    _settle(app)
    hand = _retouche(app)["corrections"][0]
    check("by hand", not hand["auto"], hand)
    x, y = map(round, _view(app, *DUSTS[0]))
    app.drag(x, y, x + 20, y)
    app.key("slash")
    _settle(app)
    check("/ takes one of the app", _retouche(app)["corrections"][0]["auto"])
    app.key("ctrl+z", "ctrl+z")
    _settle(app)
    check.equal("undone: by hand again", _retouche(app)["corrections"][0], hand)
    x, y, w, h = app.where("app-retouche-size")
    app.click(x + w * 6 // 10, y + h - 10)
    _settle(app)
    larger = _retouche(app)["corrections"][0]
    check("larger", larger["values"][0] > hand["values"][0], larger)
    check.equal("its source stays", (larger["source"], larger["auto"]), (hand["source"], False))
    app.key("ctrl+z", "ctrl+z")
    _settle(app)
    check.equal("the one of the app again", _retouche(app)["corrections"][0], c)
    app.key("ctrl+z")


def test_all_that_is_circled_goes(app, check):
    """a dust hardly smaller than the brush, with the default softness"""
    side = min(WIDTH, HEIGHT)
    for _ in range(40):
        app.send("sleep 0.02")
        x, y = map(round, _view(app, 1500, 600))
        size = _retouche(app)["size"]
        radius = (0.0004 + 0.0996 * (size / 100) ** 2) * side
        if radius < 13:
            break
        app.xdotool("mousemove", x, y, "keydown", "alt", "click", 5, "keyup", "alt")
    _click(app, *DUSTS[1])
    _settle(app)
    c = _retouche(app)["corrections"][0]
    # fitted to the dust: its softness goes first, its outer edge moves a little
    edge = c["values"][0] * (1 + c["values"][1]) * side
    check("a brush of %.1f px for a dust of 9" % radius,
          abs(edge / (1.35 * radius) - 1) < 0.2, c["values"])
    app.key("h")
    app.key("z")
    _settle(app)
    rest = max(abs(_dark(app, DUSTS[1][0] + dx, DUSTS[1][1] + dy))
               for dx, dy in ((0, 0), (8, 0), (-8, 0), (0, 8), (0, -8), (6, 6), (-6, 6)))
    app.capture("anneau")
    check("no ring is left", rest < 10, rest)
    app.key("z")
    app.key("h")
    app.key("ctrl+z")
    _settle(app)


def test_a_drag_with_space_is_no_sweep(app, check):
    """needs the change of app_commands.c"""
    app.key("space")
    _settle(app)
    x, y, w, h = app.state()["zones"]["photo"]
    x, y = x + w // 2, y + h // 2
    # the first screen is a corner: the photo cannot go further
    app.xdotool("mousemove", x, y, "keydown", "space", "mousedown", 1)
    for i in range(1, 6):
        app.xdotool("mousemove", x + 20 * i, y + 20 * i)
    # long enough for the keyboard to repeat Space
    app.send("sleep 0.8")
    app.xdotool("mouseup", 1, "keyup", "space")
    app.send("sleep 0.2")
    check.equal("the same screen", _retouche(app)["step"], 1)
    app.key("space")
    check.equal("Space alone: the next one", _retouche(app)["step"], 2)


def test_the_map_goes_with_the_whole_photo(app, check):
    app.key("space")
    _settle(app)

    def corner():
        app.move(app.size()[0] // 2, 3)
        app.send("sleep 0.2")
        zx, zy, zw, zh = app.state()["zones"]["photo"]
        return app.pixels("carte", zx + zw - 112, zy + zh - 80, 98, 66)

    white = sum(min(p) > 235 for p in corner())
    check("the map, during the sweep", white > 20, white)
    app.key("z")
    _settle(app)
    check("the whole photo", not app.state()["detail"])
    white = sum(min(p) > 235 for p in corner())
    check.equal("no map", white, 0)
    check.equal("and the sweep begins again", _retouche(app)["step"], 0)


def _decoded(text):
    return zlib.decompress(base64.b64decode(text[4:])) if text.startswith("gz") \
        else bytes.fromhex(text)


def _shapes(text):
    """the last state of each shape of a sidecar: name, points, source"""
    shapes = {}
    for item in re.findall(r"<rdf:li\b[^>]*?/>", text, re.S):
        a = dict(re.findall(r'darktable:(\w+)="([^"]*)"', item))
        if "mask_points" in a and a["mask_type"] != "12":
            shapes[int(a["mask_id"])] = (a["mask_name"], _decoded(a["mask_points"]), a["mask_src"])
    return shapes


def test_a_shape_of_darktable_keeps_what_it_has(app, check):
    points = [tuple(map(round, _view(app, *p))) for p in HAIR]
    app.xdotool("mousemove", *points[0], "mousedown", 1)
    for p in ((points[0][0] + 12, points[0][1]), points[1], points[2]):
        app.xdotool("mousemove", *p)
        time.sleep(0.05)
    app.xdotool("mouseup", 1)
    _settle(app)
    app.key("g")
    app.send("ready")
    app.send("sleep 0.5")
    app.quit()
    path = os.path.join(app.photos, "0_defauts.png.xmp")
    with open(path) as f:
        text = f.read()
    # as darktable makes them: a width, a density and handles for each point
    brush = b"".join(struct.pack("<10fi", x, y, x - .012, y - .03, x + .02, y + .005, b0, b1, .6, h, 2)
                     for x, y, b0, b1, h in ((.3, .2, .004, .005, .5), (.35, .24, .012, .011, .5),
                                             (.42, .2, .02, .021, .5), (.5, .22, .006, .006, .5)))

    def theirs(match):
        item = match.group(0)
        if 'mask_type="12"' in item or "mask_points" not in item:
            return item
        item = re.sub(r'mask_points="[^"]*"', 'mask_points="%s"' % brush.hex(), item)
        item = re.sub(r'mask_nb="\d+"', 'mask_nb="4"', item)
        return re.sub(r'mask_name="[^"]*"', 'mask_name="mon pinceau"', item)
    text = re.sub(r"<rdf:li\b[^>]*?/>", theirs, text, flags=re.S)
    text = re.sub(r'\s*darktable:history_(basic|current|auto)_hash="[^"]*"', "", text)
    with open(path, "w") as f:
        f.write(text)
    for library in glob.glob(os.path.join(app.home, ".config", "darktable", "library.db*")):
        os.unlink(library)
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    _settle(app)
    r = _retouche(app)
    check.equal("read", (r["count"], len(r["corrections"][0]["points"])), (1, 8))

    _click(app, .3 * WIDTH, .2 * HEIGHT)
    _settle(app)
    check("chosen", _retouche(app)["chosen"] > 0)

    def change(name, part):
        before = _hash(app)
        x, y, w, h = app.where(name)
        app.click(x + round(w * part), y + h - 10)
        _settle(app)
        app.key("ctrl+z")
        check.equal("Cmd Z: exactly as before", _hash(app), before)
        app.key("ctrl+shift+z")
        _settle(app)
        app.key("g")
        app.send("ready")
        app.send("sleep 0.5")
        with open(path) as f:
            (shape,) = _shapes(f.read()).values()
        app.key("d")
        app.send("ready")
        _settle(app)
        return shape

    name, after, _ = change("app-retouche-opacity", 0.5)
    c = _retouche(app)["corrections"][0]
    check("half the opacity", 0.4 < c["values"][2] < 0.6, c["values"])
    check.equal("the shape to the byte, and its name", (after, name), (brush, "mon pinceau"))

    _click(app, .3 * WIDTH, .2 * HEIGHT)
    _settle(app)
    name, after, _ = change("app-retouche-size", 0.55)
    old, new = [list(struct.iter_unpack("<10fi", b)) for b in (brush, after)]
    ratios = [n[i] / o[i] for o, n in zip(old, new) for i in (6, 7)]
    check("another size: each width in the same proportion",
          max(ratios) - min(ratios) < 1e-4 and abs(ratios[0] - 1) > 0.05, ratios)
    check.equal("the rest to the byte", [n[:6] + n[8:] for n in new], [o[:6] + o[8:] for o in old])
    check.equal("its name", name, "mon pinceau")

    _click(app, .3 * WIDTH, .2 * HEIGHT)
    _settle(app)
    name, after, _ = change("app-retouche-tiles", 5 / 6)
    check.equal("cloned now", _retouche(app)["corrections"][0]["tool"], 2)
    check.equal("another tool keeps the name", name, "mon pinceau")

    # effacer and corriger differ by the name alone
    _click(app, .3 * WIDTH, .2 * HEIGHT)
    _settle(app)
    x, y, w, h = app.where("app-retouche-tiles")
    app.click(x + w // 2, y + h // 2)
    _settle(app)
    check.equal("heals again", _retouche(app)["corrections"][0]["tool"], 1)
    check("still chosen", _retouche(app)["chosen"] > 0)
    before = _hash(app)
    app.click(x + w // 6, y + h // 2)
    _settle(app)
    check.equal("no empty step", _hash(app), before)
