"""lot 11, "Avant / après" against the original, or only without the retouch."""

import os

from test_lot5_reglages import _rail
from test_lot3_retouche import DUSTS, _click, _dark, _defects, _retouche, _settle, _view

APP = {"pictures": 1}


def ready(app):
    _settle(app)
    app.wait(lambda s: s["compare"] != "calcul")
    app.send("sleep 0.2")


def test_open(app, check):
    path = os.path.join(app.photos, "0_defauts.png")
    app.quit()
    _defects(path)
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    _settle(app)
    for dust in (DUSTS[0], DUSTS[2]):
        _click(app, *dust)
        _settle(app)
    check.equal("two dusts are corrected", _retouche(app)["count"], 2)
    app.key("Escape", "g")
    app.send("sleep 0.5")
    app.key("d")
    app.send("ready")
    app.key("e")
    _settle(app)


def test_without_the_retouch(app, check):
    check("no choice before", not app.where("app-compare-with"))
    app.key("y")
    ready(app)
    check.equal("Y: the original", app.state()["compare"], "original")
    app.click_on("app-compare-with")
    app.key("Down", "Return")
    ready(app)
    check.equal("without the retouch", app.state()["compare"], "retouche")
    app.capture("sans-retouche")
    left, right = _dark(app, *DUSTS[0]), _dark(app, *DUSTS[2])
    check("the dust is back at the left only", left > 25 and abs(right) < 6, (left, right))
    app.key("y")
    _settle(app)
    check.equal("Y ends it", app.state()["compare"], "")
    check("the dust is gone again", abs(_dark(app, *DUSTS[0])) < 6)
    app.key("y")
    ready(app)
    check.equal("the choice is kept", app.state()["compare"], "retouche")
    check("the same", _dark(app, *DUSTS[0]) > 25)


def test_settings_follow(app, check):
    def left():
        x, y = map(round, _view(app, 300, 1000))
        p = app.pixels("gauche", x, y, 5, 5)
        return sum(map(sum, p)) / 75
    before = left()
    app.click(*_rail(app, "exp", 0.7))
    ready(app)
    check("a setting changed meanwhile is on the left too", left() > before + 15, (before, left()))


def test_back(app, check):
    app.click_on("app-compare-with")
    app.key("Up", "Return")
    ready(app)
    check.equal("the original again", app.state()["compare"], "original")
