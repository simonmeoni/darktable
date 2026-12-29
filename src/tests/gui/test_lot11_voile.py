"""lot 11: dehaze measures the whole photo, on the preview. The same settings
must give the same photo, close up too, where the full image has only a part of
it to measure."""

import time

APP = {"pictures": 1}


def _near(app, name):
    """the upper part of what is shown: the messages are at the bottom"""
    app.send("ready")
    app.send("sleep 0.6")
    app.send("ready")
    x, y, width, height = app.state()["shown"]
    top, left = max(y, 60), max(x, 80)
    return app.pixels(name, left, top, min(x + width, 1100) - left, 400)


def _set(app, change):
    app.send("reglages-set " + change)
    app.send("reglages-save")
    app.send("ready")


def _same(check, what, found, expected):
    off = [abs(a - b) for p, q in zip(found, expected) for a, b in zip(p, q)]
    # the measure is made again: its last digits may move
    check(what, len(found) == len(expected) and max(off) <= 1,
          (max(off), sum(off) / len(off)))


def test_close_up(app, check):
    app.send("show photo")
    app.send("tool reglages")
    _set(app, "haz 60")
    camera = app.state()["tools"]["reglages"]["reglages"]["values"]["tmp"]
    app.key("z")
    before = _near(app, "avant")
    _set(app, "tmp %g" % (camera + 1500))
    warm = _near(app, "chaud")
    start = time.time()
    _set(app, "tmp %g" % camera)
    took = time.time() - start
    _same(check, "the temperature there and back", _near(app, "revenu"), before)
    # 0.6 s of it is the test making sure that nothing moves any more
    print("      back in %.2f s" % took)
    app.key("ctrl+z")
    _same(check, "undone", _near(app, "annule"), warm)
    app.key("ctrl+shift+z")
    _same(check, "done again", _near(app, "refait"), before)
    check("nothing is said", app.send("log") == "", app.send("log"))


def test_open_close_up(app, check):
    before = _near(app, "ouverte")
    app.key("Right")
    app.send("ready")
    app.key("Left")
    app.send("ready")
    if not app.state()["detail"]:
        app.key("z")
    _same(check, "opened again", _near(app, "rouverte"), before)
    app.send("show grid")
    app.send("sleep 0.5")
    app.send("show photo")
    app.send("ready")
    if not app.state()["detail"]:
        app.key("z")
    _same(check, "from the grid", _near(app, "grille"), before)
    check("nothing is said", app.send("log") == "", app.send("log"))
