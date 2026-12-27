"""lot 3, gestures: Space pressed twice at the same place, Escape held or
pressed twice, Z on the pointer, a click while the photo loads."""

import os
import time

from test_lot3_retouche import (DUSTS, HAIR, HEIGHT, WIDTH, _click, _defects, _retouche,
                                _settle, _view)

APP = {"pictures": 1}


def _hash(app):
    return app.state()["history_hash"]


def _center(app):
    x, y, w, h = app.state()["zones"]["photo"]
    return x + w // 2, y + h // 2


def _space_drag(app, x, y):
    app.xdotool("mousemove", x, y, "keydown", "space", "mousedown", 1)
    for i in range(1, 6):
        app.xdotool("mousemove", x + 20 * i, y + 20 * i)
    app.xdotool("mouseup", 1, "keyup", "space")
    app.send("sleep 0.2")


def test_open(app, check):
    app.quit()
    for name in ("0_defauts.png", "1_defauts.png"):
        _defects(os.path.join(app.photos, name))
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    app.send("sleep 0.4")
    _settle(app)
    check.equal("no correction", _retouche(app)["count"], 0)


def test_space_drags_from_the_same_pixel(app, check):
    app.key("space")
    _settle(app)
    check.equal("the first screen", _retouche(app)["step"], 1)
    x, y = _center(app)
    # a corner: the photo cannot go further, only the press tells
    for i in range(3):
        _space_drag(app, x, y)
        check.equal("drag %d: the same screen" % (i + 1), _retouche(app)["step"], 1)
    app.key("space")
    check.equal("Space alone: the next one", _retouche(app)["step"], 2)
    app.key("z")
    _settle(app)
    check("the whole photo", not app.state()["detail"])


def _paint(app):
    a, b = [tuple(map(round, _view(app, *p))) for p in HAIR[:2]]
    app.xdotool("mousemove", *a, "mousedown", 1, "mousemove", a[0] + 10, a[1], "mousemove", *b)
    app.send("sleep 0.1")


def test_escape_twice_or_held_while_painting(app, check):
    _click(app, *DUSTS[0])
    _settle(app)
    before = _hash(app)

    def twice():
        app.xdotool("key", "Escape", "key", "Escape", "key", "Escape")

    def held():
        app.xdotool("keydown", "Escape")
        app.send("sleep 1.2")
        app.xdotool("keyup", "Escape")

    for name, press in (("three presses", twice), ("held", held)):
        _paint(app)
        press()
        app.send("sleep 0.2")
        app.xdotool("mouseup", 1)
        app.send("ready")
        _settle(app)
        check.equal("%s: still in the photo" % name, app.state()["view"], "photo")
        if app.state()["view"] != "photo":
            app.key("d")
            app.send("ready")
            _settle(app)
        check.equal("%s: nothing was added" % name, _hash(app), before)
    app.key("ctrl+z")
    _settle(app)
    check.equal("undo is still there", _retouche(app)["count"], 0)


def test_escape_held_does_one_thing(app, check):
    _click(app, *DUSTS[0])
    _settle(app)
    check("chosen", _retouche(app)["chosen"] > 0)
    app.xdotool("keydown", "Escape")
    app.send("sleep 1.2")
    app.xdotool("keyup", "Escape")
    app.send("ready")
    check.equal("held: nothing more is chosen", _retouche(app)["chosen"], 0)
    check.equal("and the photo stays", app.state()["view"], "photo")
    app.key("Escape")
    app.send("ready")
    check.equal("the next one: the tool closes, the photo stays",
                (bool(app.where("app-retouche-tiles")), app.state()["view"]), (False, "photo"))
    app.key("Escape")
    app.send("ready")
    check.equal("then the grid", app.state()["view"], "grid")
    app.key("d")
    app.send("ready")
    app.key("t")
    _settle(app)


def test_z_zooms_on_the_pointer(app, check):
    for place in ((0.3, 0.35), (0.62, 0.7)):
        x, y = map(round, _view(app, place[0] * WIDTH, place[1] * HEIGHT))
        app.move(x, y)
        app.send("sleep 0.1")
        app.key("z")
        _settle(app)
        check("the detail", app.state()["detail"])
        at = _view(app, place[0] * WIDTH, place[1] * HEIGHT)
        check("%s: what is under the pointer stays there" % (place,),
              abs(at[0] - x) < 12 and abs(at[1] - y) < 12, (at, (x, y)))
        app.key("z")
        _settle(app)
    app.move(app.size()[0] // 2, 3)
    app.send("sleep 0.1")
    app.key("z")
    _settle(app)
    at, center = _view(app, 0.5 * WIDTH, 0.5 * HEIGHT), _center(app)
    check("not over the photo: the center",
          abs(at[0] - center[0]) < 12 and abs(at[1] - center[1]) < 12, (at, center))
    app.key("z")
    _settle(app)


def _step(app, key, until):
    """to the next photo, only until its screen is one of these"""
    before = app.state()["photo"]
    app.xdotool("key", key)
    end = time.time() + 8
    while time.time() < end:
        state = app.state()
        if state["photo"] != before and state["tools"]["retouche"]["screen"] in until:
            return state["tools"]["retouche"]["screen"]
    return "too late"


def test_a_click_while_the_photo_loads(app, check):
    """nothing is on screen: the click is for nothing. As soon as the photo is
    seen, even if it is not ready, it counts"""
    x, y = map(round, _view(app, *DUSTS[1]))
    app.send("retouche remove " + " ".join(str(c["id"]) for c in _retouche(app)["corrections"]))
    app.xdotool("mousemove", x, y)
    empty = _step(app, "Right", ("empty",))
    app.xdotool("click", 1)
    app.send("ready")
    _settle(app)
    check.equal("nothing on screen, nothing made", (empty, _retouche(app)["count"]), ("empty", 0))
    seen = []
    for i in range(8):
        seen.append(_step(app, "Right" if i % 2 else "Left", ("shown", "ready")))
        app.xdotool("click", 1)
        app.send("ready")
        app.send("sleep 0.2")
        _settle(app)
        r = _retouche(app)
        check.equal("%s: one correction more" % seen[-1], r["count"], 1)
        if r["corrections"]:
            u, v = r["corrections"][-1]["points"][:2]
            check("where the click was", abs(u - DUSTS[1][0] / WIDTH) < 0.004
                  and abs(v - DUSTS[1][1] / HEIGHT) < 0.004, (u, v))
        app.send("retouche remove " + " ".join(str(c["id"]) for c in r["corrections"]))
        _settle(app)
    check("one of them at least before the photo was ready", "shown" in seen, seen)
