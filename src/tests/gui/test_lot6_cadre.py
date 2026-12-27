"""Lot 6: what is looked for is what the frame shows. A scan whose border is
cropped out has a sky, and what is cropped out is not the subject."""

import numpy as np

import test_lot6_trouver as trouver
from test_lot6_defauts import (_array, _clean, _crop, _fresh, _gap, _quiet, _straighten, _tool,
                               _whole)
from test_lot6_masques import _state, _tile
from test_lot6_modules import HEIGHT, WIDTH, _export, _run

APP = {"pictures": 1, "raw": False}
FILMS = (("noir", (0.02, 0.02, 0.02)), ("blanc", (0.97, 0.97, 0.97)), ("orange", (0.55, 0.30, 0.18)))
DEEP = 34


def _scan(film):
    def scene(rand):
        inside = trouver._scene(rand)

        def color(x, y):
            if min(x, WIDTH - x, y, HEIGHT - y) > DEEP:
                return inside(x, y)
            return [v + 0.02 * (rand.random() - 0.5) for v in film]
        return color
    return scene


def _parts(shape):
    """on the whole photo: the border, the sky, the ball, the ground; not their edges"""
    y, x = np.mgrid[0:shape[0], 0:shape[1]].astype(np.float32)
    x, y = (x + 0.5) * WIDTH / shape[1], (y + 0.5) * HEIGHT / shape[0]
    depth = np.minimum(np.minimum(x, WIDTH - x), np.minimum(y, HEIGHT - y)) - DEEP
    ball = np.hypot(x - 450, y - 380) - 90
    hill = y - 300 - 25 * np.sin(x / 80)
    return {"border": depth < -2, "sky": (depth > 6) & (hill < -10) & (ball > 10),
            "ball": (depth > 6) & (ball < -10), "ground": (depth > 6) & (hill > 10) & (ball > 10)}


def _shares(after, before):
    changed = _gap(after, before) > 6
    return {name: round(float(changed[part].mean()), 3) for name, part in _parts(changed.shape).items()}


def _cut(app):
    _crop(app, (0, 0), (0.06, 0.09))
    app.drag(*_corner(app), *_corner(app, 0.94, 0.91), steps=12)
    app.send("ready")


def _corner(app, u=1, v=1):
    x, y, width, height = app.state()["shown"]
    return round(x + u * width) - (u == 1), round(y + v * height) - (v == 1)


def test_scans(app, check):
    for name, film in FILMS:
        _fresh(app, _scan(film))
        _run(app, "model %d" % trouver.READY)
        plain = _array(_export(app, "scan"))
        for way in ("crop", "tilted"):
            _cut(app)
            if way == "tilted":
                _straighten(app)
            for tile, sky in ((trouver.SKY_TILE, True), (trouver.BACKGROUND_TILE, False)):
                label = "%s, %s, %s" % (name, way, "ciel" if sky else "fond")
                _tool(app, "m")
                _tile(app, tile)
                _quiet(app)
                app.send("sleep 0.5")
                if way == "tilted":
                    app.capture("scan-%s-%s" % (name, "ciel" if sky else "fond"))
                if not check("%s: found" % label, len(_state(app)["masks"]) == 1, app.send("text app-message")):
                    continue
                _run(app, "set 0 0 -2")
                app.send("ready")
                if sky:
                    _whole(app)
                    again = _array(_export(app, "scan-ciel", again=True))
                    s = _shares(again, plain)
                    check("  all of the sky, nothing else, once uncropped", s["sky"] > 0.97 and s["ball"] < 0.03
                          and s["ground"] < 0.03, s)
                    check("  not the border", s["border"] < 0.01, s)
                    _tool(app, "m")
                    _clean(app)
                    _cut(app)
                    if way == "tilted":
                        _straighten(app)
                else:
                    _whole(app)
                    again = _array(_export(app, "scan-fond", again=True))
                    s = _shares(again, plain)
                    check("  all but the ball, once uncropped", s["sky"] > 0.97 and s["ground"] > 0.97
                          and s["ball"] < 0.03, s)
                    check("  not the border", s["border"] < 0.01, s)
                    _tool(app, "m")
                    _clean(app)


def _discs(rand):
    def color(x, y):
        grain = 0.015 * (rand.random() - 0.5)
        c = (0.45, 0.47, 0.50)
        if (x - 200) ** 2 + (y - 330) ** 2 < 130 ** 2:
            c = (0.75, 0.18, 0.15)
        if (x - 700) ** 2 + (y - 380) ** 2 < 60 ** 2:
            c = (0.15, 0.25, 0.75)
        return [v + grain for v in c]
    return color


def test_subject_cropped_out(app, check):
    _fresh(app, _discs)
    _run(app, "model %d" % trouver.READY)
    plain = _array(_export(app, "disques"))
    _crop(app, (0, 0.5), (0.5, 0.5))
    _tool(app, "m")
    _tile(app, trouver.SUBJECT_TILE)
    trouver._found(app, 1)
    app.send("sleep 0.5")
    app.capture("disque-du-cadre")
    _run(app, "set 0 0 -2")
    _whole(app)
    changed = _gap(_array(_export(app, "disques-sujet", again=True)), plain) > 6
    height, width = changed.shape
    at = [bool(changed[int(y / HEIGHT * height), int(x / WIDTH * width)]) for x, y in ((200, 330), (700, 380))]
    check.equal("the disc of the frame, not the one that is cropped out", at, [False, True])
    _clean(app)
    _crop(app, (0, 0.5), (0.4, 0.5))
    _crop(app, (1, 0.5), (0.35, 0.5))
    _tool(app, "m")
    for tile in (trouver.SUBJECT_TILE, trouver.SKY_TILE):
        _tile(app, tile)
        _quiet(app)
        said = app.send("text app-message").strip()
        check("nothing in the frame, and it is told: %s" % said,
              _state(app)["masks"] == [] and said.startswith("Pas de"), said)
    app.capture("rien-dans-le-cadre")
