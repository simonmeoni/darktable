"""lot 3, what follows a gesture at once: undo, redo, the next photo, an export,
quitting. A retouch turned off in darktable. Hidden marks. A rectangle that begins
beside the photo."""

import glob
import os
import re

from test_lot3_scan import DUSTS, _at, _bright, _click, _off, _r, _scan, _settle, _whites

APP = {"pictures": 2}


def _values(app):
    r = _r(app)
    return [c["values"] for c in r["corrections"]]


def _open(app):
    app.send("show photo")
    app.send("ready")
    if not app.where("app-retouche-tiles"):
        app.key("t")
    _settle(app)


def test_open(app, check):
    app.quit()
    _scan(os.path.join(app.photos, "0_scan.tif"))
    app.start()
    _open(app)
    check.equal("no correction", _r(app)["count"], 0)


def _undo(app):
    app.xdotool("key", "--clearmodifiers", "ctrl+z")


def _undo_button(app):
    x, y, w, h = app.where("app-undo")
    app.xdotool("mousemove", x + w // 2, y + h // 2, "click", 1)


def _key(app):
    app.xdotool("key", "--clearmodifiers", "bracketright")


def _wheel(app):
    app.xdotool("keydown", "alt", "click", 4, "click", 4, "keyup", "alt")


def test_undo_at_once(app, check):
    _click(app, *DUSTS[1][:2])
    _settle(app)
    before = _values(app), app.state()["history_hash"]
    for name, step in (("]", _key), ("wheel", _wheel)):
        for how, undo in (("Cmd Z", _undo), ("the button", _undo_button)):
            for wait in (0, 0.05, 0.3):
                what = "%s, %s after %.2f s: " % (name, how, wait)
                app.move(*_at(app, *DUSTS[1][:2]))
                step(app)
                app.send("sleep %r" % wait)
                undo(app)
                app.send("sleep 0.9")
                _settle(app)
                check.equal(what + "that step alone is undone",
                            (_values(app), app.state()["history_hash"]), before)
                app.key("ctrl+shift+z")
                _settle(app)
                check(what + "redo has it", _values(app)[0][0] > before[0][0][0] * 1.02, _values(app))
                app.key("ctrl+z")
                _settle(app)
                check.equal(what + "and back", _values(app), before[0])


def test_undo_in_the_middle_of_a_move(app, check):
    before = app.state()["history_hash"]
    x, y = _at(app, *DUSTS[1][:2])
    app.xdotool("mousemove", x, y, "mousedown", 1)
    for i in range(1, 8):
        app.xdotool("mousemove", x + 6 * i, y)
        app.send("sleep 0.03")
    _undo(app)
    app.send("sleep 0.2")
    app.xdotool("mousemove", x + 60, y + 20, "mouseup", 1)
    _settle(app)
    check.equal("the move alone", app.state()["history_hash"], before)


def _larger(app, radius):
    r = _r(app)
    return r["count"] == 1 and r["corrections"][0]["values"][0] > radius * 1.02


def test_leaving_at_once(app, check):
    def step():
        radius = _values(app)[0][0]
        app.move(*_at(app, *DUSTS[1][:2]))
        app.send("sleep 0.1")
        _key(app)
        return radius
    radius = step()
    photo = app.state()["photo"]
    app.xdotool("key", "Right")
    app.wait(lambda s: s["photo"] != photo)
    app.send("ready")
    _settle(app)
    check.equal("the next photo has none", _r(app)["count"], 0)
    app.key("Left")
    app.wait(lambda s: s["photo"] == photo)
    app.send("ready")
    _settle(app)
    check("] then the next photo: it is kept", _larger(app, radius), _values(app))

    _click(app, *DUSTS[1][:2])
    _settle(app)
    radius = step()
    app.xdotool("key", "g")
    app.wait(lambda s: s["view"] == "grid")
    app.send("ready")
    _open(app)
    check("] then the grid: it is kept", _larger(app, radius), _values(app))

    _click(app, *DUSTS[1][:2])
    _settle(app)
    radius = step()
    app.click_on("app-export")
    app.send("sleep 0.1")
    check("] then Exporter: it is in the history", _larger(app, radius), _values(app))
    app.key("Escape")
    _undo(app)
    _settle(app)
    check.equal("and undone alone", [round(v[0], 6) for v in _values(app)], [round(radius, 6)])

    radius = step()
    app.quit()
    app.start()
    _open(app)
    check("] then quit: it is kept", _larger(app, radius), _values(app))


def test_hidden_marks(app, check):
    """with them hidden nobody sees which one is chosen"""
    _click(app, *DUSTS[1][:2])
    _settle(app)
    if not _r(app)["chosen"]:
        _click(app, *DUSTS[1][:2])
        _settle(app)
    app.key("h")
    before = _values(app), _r(app)["size"]
    app.move(*_at(app, 1000, 1200))
    app.send("sleep 0.1")
    _key(app)
    app.send("sleep 0.9")
    _settle(app)
    check.equal("] far from it: it stays as it is", _values(app), before[0])
    check("the brush is larger", _r(app)["size"] > before[1], (before[1], _r(app)["size"]))
    app.key("h")


def test_rectangle_from_beside(app, check):
    count = _r(app)["count"]
    x, y, _, _ = app.state()["zones"]["photo"]
    a, b = (x + 25, y + 300), _at(app, 1000, 2700)
    app.xdotool("mousemove", *a, "keydown", "alt", "mousedown", 1)
    for i in range(1, 7):
        app.xdotool("mousemove", a[0] + (b[0] - a[0]) * i // 6, a[1] + (b[1] - a[1]) * i // 6)
    app.send("sleep 0.1")
    app.capture("rectangle")
    app.xdotool("mouseup", 1, "keyup", "alt")
    _settle(app)
    check.equal("what is in it goes", (count, _r(app)["count"]), (1, 0))
    app.key("ctrl+z")
    _settle(app)
    check.equal("one step", _r(app)["count"], count)


def test_turned_off_in_darktable(app, check):
    _click(app, *DUSTS[2][:2])
    _settle(app)
    app.key("g")
    app.send("ready")
    app.send("sleep 0.8")
    app.quit()
    path = os.path.join(app.photos, "0_scan.tif.xmp")
    with open(path) as f:
        text = f.read()
    text = re.sub(r'(operation="retouch"\s+darktable:enabled=)"1"', r'\1"0"', text)
    text = re.sub(r'\s*darktable:history_(basic|current|auto)_hash="[^"]*"', "", text)
    with open(path, "w") as f:
        f.write(text)
    for library in glob.glob(os.path.join(app.home, ".config", "darktable", "library.db*")):
        os.unlink(library)
    app.start()
    _open(app)
    before = app.state()["history_hash"]
    app.move(*_at(app, 1000, 1200))
    app.send("sleep 0.2")
    said = app.send("text app-retouche-off")
    check("said in the panel", "Retouche désactivée" in said, said)
    check("the dust is there", _bright(app, DUSTS[2]) > 60)
    app.capture("desactivee")
    app.key("h")
    app.send("sleep 0.3")
    hidden = _whites(app, DUSTS[2], 14)
    app.key("h")
    app.send("sleep 0.3")
    check.equal("no ring", _whites(app, DUSTS[2], 14), hidden)
    check.equal("opening it changed nothing", app.state()["history_hash"], before)

    app.click_on("app-retouche-on")
    _settle(app)
    check("Activer: it is gone", _bright(app, DUSTS[2]) < 25, _bright(app, DUSTS[2]))
    check.equal("both are there", _r(app)["count"], 2)
    check("the line is gone", not app.where("app-retouche-off"))
    app.key("ctrl+z")
    _settle(app)
    check.equal("one step", app.state()["history_hash"], before)
    check("said again", app.where("app-retouche-off"))

    other = DUSTS[4]
    _click(app, *other[:2])
    _settle(app)
    check.equal("a click makes one", _r(app)["count"], 3)
    check("that is seen", _bright(app, other) < 25, _bright(app, other))
    check("and the others are back", _bright(app, DUSTS[2]) < 25, _bright(app, DUSTS[2]))
    app.key("ctrl+z")
    _settle(app)
    check.equal("one step too", app.state()["history_hash"], before)

    # on one that is there but turned off: the dust is seen, a click removes it
    _click(app, *DUSTS[2][:2])
    _settle(app)
    check.equal("not a second one", _r(app)["count"], 2)
    check("a click on its dust", _bright(app, DUSTS[2]) < 25, _bright(app, DUSTS[2]))
    app.key("ctrl+z")
    _settle(app)
    app.click_on("app-retouche-reset")
    _settle(app)
    check.equal("all removed", _r(app)["count"], 0)
    check("nothing is said", not app.where("app-retouche-off"))
