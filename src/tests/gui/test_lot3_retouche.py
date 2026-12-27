"""lot 3, retouching by hand: click, paint, move, compare, remove, undo.

The defects are drawn on a picture made here, so where they are is known."""

import os
import re
import subprocess
import time

APP = {"pictures": 1}
WIDTH, HEIGHT = 3000, 2000
DUSTS = ((600, 500), (1500, 900), (2300, 1400))
HAIR = ((1000, 1500), (1200, 1450), (1400, 1530))


def _defects(path):
    """a sky with grain, three dusts and a hair"""
    draw = ["-fill", "rgb(60,60,62)", "-stroke", "none"]
    for x, y in DUSTS:
        draw += ["-draw", "circle %d,%d %d,%d" % (x, y, x + 9, y)]
    draw += ["-fill", "none", "-stroke", "rgb(60,60,62)", "-strokewidth", "8", "-draw",
             "polyline " + " ".join("%d,%d" % p for p in HAIR)]
    subprocess.run(["convert", "-size", "%dx%d" % (WIDTH, HEIGHT), "-seed", "7",
                    "gradient:rgb(150,170,200)-rgb(190,190,195)", "-attenuate", "0.12",
                    "+noise", "Gaussian", *draw, "-blur", "0x1", "-depth", "8", path], check=True)


def _retouche(app):
    return app.state()["tools"]["retouche"]


def _settle(app):
    app.send("sleep 0.15")
    app.send("ready")
    app.send("sleep 0.1")


def _view(app, x, y):
    """a pixel of the original, in the window"""
    zx, zy, _, _ = app.state()["zones"]["photo"]
    vx, vy, _ = eval(app.send("retouche view %r %r" % (x / WIDTH, y / HEIGHT)))
    return zx + vx, zy + vy


def _click(app, x, y):
    app.click(*map(round, _view(app, x, y)))


def _dark(app, x, y, name="patch"):
    """how much darker than its surroundings a place is, as shown"""
    cx, cy = map(round, _view(app, x, y))
    app.move(app.size()[0] // 2, 3)
    app.send("sleep 0.1")
    pixels = app.pixels(name, cx - 12, cy - 12, 25, 25)
    gray = [sum(p) / 3 for p in pixels]
    middle = [gray[25 * (12 + j) + 12 + i] for i in (-1, 0, 1) for j in (-1, 0, 1)]
    edge = gray[:25] + gray[-25:]
    return sum(edge) / len(edge) - sum(middle) / 9


def _photo(app):
    """the photo as shown, without the marks nor the pointer"""
    app.move(app.size()[0] // 2, 3)
    app.send("sleep 0.1")
    x, y, w, h = app.state()["shown"]
    return app.pixels("photo", x + 4, y + 4, w - 8, h - 120)


def test_open(app, check):
    # nothing else to look at than this one: it comes first
    path = os.path.join(app.photos, "0_defauts.png")
    app.quit()
    _defects(path)
    app.start()
    app.send("show photo")
    app.send("ready")
    if not app.state().get("file", "0_defauts").startswith("0_defauts"):
        check("the picture with the defects", False, app.state().get("file"))
    app.key("t")
    app.send("sleep 0.4")
    _settle(app)
    app.capture("ouvert")
    check("the panel", app.where("app-retouche-tiles") and app.where("app-retouche-size"))
    check("nothing of darktable's module", not app.where("app-module-retouch"))
    check.equal("no correction", _retouche(app)["count"], 0)
    check("no card yet", not app.where("app-retouche-card"))


def test_click(app, check):
    before = _dark(app, *DUSTS[0])
    check("the dust is seen", before > 25, before)
    start = time.time()
    _click(app, *DUSTS[0])
    _settle(app)
    r = _retouche(app)
    check.equal("one correction, chosen", (r["count"], r["chosen"] > 0), (1, True))
    c = r["corrections"][0]
    x, y = c["points"][0] * WIDTH, c["points"][1] * HEIGHT
    scale = app.state()["shown"][2] / WIDTH
    check("where the click was, within a pixel of the screen",
          abs(x - DUSTS[0][0]) * scale < 1 and abs(y - DUSTS[0][1]) * scale < 1, (x, y))
    check("a source was found", c["auto"] and not c["doubt"], c)
    check("the card", app.where("app-retouche-card"))
    app.capture("clic")
    app.key("h")
    after = _dark(app, *DUSTS[0])
    app.key("h")
    check("the dust is gone", abs(after) < 6, (before, after))


def test_paint(app, check):
    app.key("Escape")
    check.equal("Escape lets it go", _retouche(app)["chosen"] > 0, False)
    before = _dark(app, *HAIR[1])
    points = [tuple(map(round, _view(app, *p))) for p in HAIR]
    app.xdotool("mousemove", *points[0], "mousedown", 1)
    for a, b in zip(points, points[1:]):
        for i in range(1, 9):
            app.xdotool("mousemove", a[0] + (b[0] - a[0]) * i // 8, a[1] + (b[1] - a[1]) * i // 8)
            time.sleep(0.02)
    app.send("sleep 0.1")
    app.capture("trait")
    app.xdotool("mouseup", 1)
    _settle(app)
    r = _retouche(app)
    check.equal("two corrections", r["count"], 2)
    check("a stroke, along the hair", len(r["corrections"][1]["points"]) >= 8, r["corrections"][1])
    app.capture("trait-fait")
    app.key("h")
    after = _dark(app, *HAIR[1])
    app.key("h")
    check("the hair is gone", abs(after) < 6, (before, after))


def test_undo(app, check):
    app.key("ctrl+z")
    _settle(app)
    check.equal("one step for the stroke", _retouche(app)["count"], 1)
    app.key("ctrl+z")
    _settle(app)
    check.equal("one for the click", _retouche(app)["count"], 0)
    check("the dust is back", _dark(app, *DUSTS[0]) > 25)
    app.key("ctrl+shift+z", "ctrl+shift+z")
    _settle(app)
    check.equal("both again", _retouche(app)["count"], 2)


def test_move(app, check):
    _click(app, *DUSTS[0])
    _settle(app)
    r = _retouche(app)
    check.equal("a click on a mark chooses it", (r["count"], r["chosen"]), (2, r["corrections"][0]["id"]))
    c = r["corrections"][0]
    x, y = map(round, _view(app, *DUSTS[0]))
    app.drag(x, y, x + 60, y + 20)
    _settle(app)
    moved = _retouche(app)["corrections"][0]
    dx, dy = [(moved["points"][i] - c["points"][i]) for i in (0, 1)]
    sx, sy = [(moved["source"][i] - c["source"][i]) for i in (0, 1)]
    check("the correction moves, its source with it",
          dx > 0.01 and abs(dx - sx) < 1e-5 and abs(dy - sy) < 1e-5, (dx, dy, sx, sy))
    app.key("h")
    check("the dust is seen again", _dark(app, *DUSTS[0]) > 25)
    app.key("h")
    app.key("ctrl+z")
    _settle(app)
    check.equal("one step brings it back", _retouche(app)["corrections"][0], c)
    app.key("h")
    check("the photo too", abs(_dark(app, *DUSTS[0])) < 6)
    app.key("h")

    sx, sy = map(round, _view(app, c["source"][0] * WIDTH, c["source"][1] * HEIGHT))
    app.drag(sx, sy, sx - 30, sy + 40)
    _settle(app)
    moved = _retouche(app)["corrections"][0]
    check.equal("the white disc: the correction stays", moved["points"], c["points"])
    check("the source goes", moved["source"][1] - c["source"][1] > 0.01, (c, moved))
    check("by hand now", not moved["auto"])
    app.key("ctrl+z")
    _settle(app)
    check.equal("one step", _retouche(app)["corrections"][0]["source"], c["source"])


def test_other_source(app, check):
    first = _retouche(app)["corrections"][0]
    seen = [first["source"]]
    for _ in range(3):
        app.key("slash")
        _settle(app)
        seen.append(_retouche(app)["corrections"][0]["source"])
    check.equal("each one is new", len({tuple(s) for s in seen}), 4)
    app.key("ctrl+z", "ctrl+z", "ctrl+z")
    _settle(app)
    check.equal("three steps back", _retouche(app)["corrections"][0]["source"], first["source"])


def test_card(app, check):
    before = _retouche(app)["corrections"][0]
    x, y, w, h = app.where("app-retouche-chosen-opacity")
    app.drag(x + w - 8, y + h - 10, x + w // 2, y + h - 10)
    _settle(app)
    c = _retouche(app)["corrections"][0]
    check("half the opacity", 0.4 < c["values"][2] < 0.6, c["values"])
    app.key("ctrl+z")
    _settle(app)
    check.equal("one step", _retouche(app)["corrections"][0]["values"], before["values"])
    x, y, w, h = app.where("app-retouche-chosen-size")
    app.click(x + w * 6 // 10, y + h - 10)
    _settle(app)
    c = _retouche(app)["corrections"][0]
    check("larger", c["values"][0] > 1.5 * before["values"][0], (before["values"], c["values"]))
    app.key("ctrl+z")
    _settle(app)
    check.equal("one step too", _retouche(app)["corrections"][0], before)

    x, y, w, h = app.where("app-retouche-tiles")
    app.click(x + w * 5 // 6, y + h // 2)
    _settle(app)
    check.equal("cloned now", _retouche(app)["corrections"][0]["tool"], 2)
    app.click(x + w // 6, y + h // 2)
    _settle(app)
    check.equal("erased now", _retouche(app)["corrections"][0]["tool"], 0)
    app.key("ctrl+z", "ctrl+z")
    _settle(app)
    check.equal("as before", _retouche(app)["corrections"][0]["tool"], before["tool"])


def test_remove(app, check):
    app.key("BackSpace")
    _settle(app)
    r = _retouche(app)
    check.equal("removed", (r["count"], r["chosen"] > 0), (1, False))
    check("the dust is back", _dark(app, *DUSTS[0]) > 25)
    app.key("ctrl+z")
    _settle(app)
    check.equal("and undone", _retouche(app)["count"], 2)


def test_wheel(app, check):
    x, y = map(round, _view(app, 1500, 600))
    app.move(x, y)
    r = _retouche(app)
    app.xdotool("keydown", "alt", "click", 4, "click", 4, "keyup", "alt")
    app.xdotool("keydown", "shift", "click", 5, "keyup", "shift")
    app.send("sleep 0.2")
    s = _retouche(app)
    check("Option: the size", s["size"] > r["size"], (r["size"], s["size"]))
    check("Maj: the softness", s["soft"] < r["soft"], (r["soft"], s["soft"]))
    app.capture("pinceau")
    app.xdotool("keydown", "alt", "click", 5, "click", 5, "keyup", "alt")
    app.xdotool("keydown", "shift", "click", 4, "keyup", "shift")


def test_shapes_stay_out_of_other_tools(app, check):
    app.key("e")
    _settle(app)
    check("closed", "retouche" not in str(app.state().get("open")))
    app.key("t")
    _settle(app)
    check.equal("still there", _retouche(app)["count"], 2)
