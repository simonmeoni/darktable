"""Lot 6: a mask that the app found is made again on another photo, for the paste
of the settings. The sheet that asks for it is not here: the probe does."""

import math
import os

from test_lot6_masques import _at, _pixels, _state, _tile, _undo, _wait
from test_lot6_modules import HEIGHT, LINEAR, _open, _photo, _run

APP = {"pictures": 1, "raw": False}
SKY_TILE, BACKGROUND_TILE = 1, 2
READY, MISSING = 2, 1


def _scene(horizon, ball):
    def scene(rand):
        def color(x, y):
            grain = 0.02 * (rand.random() - 0.5)
            if math.hypot(x - ball[0], y - ball[1]) < 70:
                c = (0.75, 0.18, 0.15)
            elif y > horizon:
                t = 0.06 * math.sin(x / 3) * math.sin(y / 4)
                c = (0.30 + t, 0.40 + t, 0.20 + t)
            else:
                c = (0.30 + 0.5 * y / HEIGHT, 0.50 + 0.4 * y / HEIGHT, 0.85)
            return [v + grain for v in c]
        return color
    return scene


def _other(app):
    """the other photo of the app, that was drawn here too"""
    now = app.state()["photo"]
    app.key("Right")
    app.wait(lambda s: s["photo"] != now, 5)
    app.send("ready")


def _remade(app):
    for _ in range(100):
        answer = [int(n) for n in _run(app, "remade").split()]
        if answer[0] >= 0:
            break
        app.send("sleep 0.3")
    return answer


def test_made_again(app, check):
    app.quit()
    _photo(os.path.join(app.photos, "photo_01.png"), _scene(150, (700, 450)))
    app.start()
    _open(app, os.path.join(app.photos, "0_essai.png"), _scene(380, (450, 480)))
    _run(app, "model %d" % READY)
    app.key("m")
    app.send("sleep 0.4")
    check.equal("nothing to copy", _run(app, "copy"), "0 0")
    _tile(app, SKY_TILE)
    _wait(app, lambda t: len(t["masks"]) == 1 and not t["finding"], 30)
    _tile(app, BACKGROUND_TILE)
    _wait(app, lambda t: len(t["masks"]) == 2 and not t["finding"], 30)
    _run(app, "set 0 0 -1.5")
    _run(app, "set 0 5 40")
    _run(app, "set 1 0 0.5")
    _run(app, "add %d 0.2 0.2 0.8 0.8" % LINEAR)
    app.send("ready")
    first = _state(app)["masks"]
    check.equal("what was drawn is left out", _run(app, "copy"), "2 1")
    _other(app)
    check.equal("another photo", _state(app)["masks"], [])
    plain = _pixels(app, "autre")
    start = _state(app)["masks"]
    check.equal("it begins", _run(app, "remake"), "1")
    check.equal("both are made", _remade(app), [2, 0])
    app.send("ready")
    made = _state(app)["masks"]
    check.equal("the same names and settings", [(m["name"], m["values"]) for m in made],
                [(m["name"], m["values"]) for m in first[:2]])
    check.equal("the same kinds", [[(a["found"], a["inverse"]) for a in m["areas"]] for m in made],
                [[(a["found"], a["inverse"]) for a in m["areas"]] for m in first[:2]])
    app.click_on("app-masques-oeil-1")
    app.send("ready")
    dark = _pixels(app, "autre-fait")

    def gap(u, v):
        return sum(_at(plain, u, v)) - sum(_at(dark, u, v))
    check("on the sky of this one", gap(0.5, 0.1) > 60 and abs(gap(0.2, 0.5)) < 12,
          (gap(0.5, 0.1), gap(0.2, 0.5)))
    app.key("ctrl+z")
    _wait(app, lambda t: not t["masks"][1]["off"])
    check.equal("one step takes both away", _undo(app, start), start)


def test_absent(app, check):
    _run(app, "model %d" % MISSING)
    _run(app, "remake")
    check.equal("without the model, only the sky", _remade(app), [1, 1])
    check.equal("its name", [m["name"] for m in _state(app)["masks"]], ["Ciel"])
    _run(app, "remake")
    _remade(app)
    check.equal("again: another name", [m["name"] for m in _state(app)["masks"]], ["Ciel", "Ciel 2"])
