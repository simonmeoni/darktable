"""lot 3: a correction falls where the click was, on a raw that is rotated,
cropped and corrected for its lens and its perspective.

What is measured is the photo: the disc of pixels that changed, against the
place of the pointer."""

import json
import math
import os

HERE = os.path.dirname(os.path.abspath(__file__))
APP = {"pictures": 1, "conf": {"app/essai": "TRUE"},
       "sidecar": os.path.join(HERE, "..", "benchmark", "darktable-bench-4.2.xmp"),
       "keep": ("ashift", "clipping", "crop", "flip", "lens", "demosaic",
                "rawprepare", "temperature", "colorin", "colorout", "exposure")}
PLACES = ((0.2, 0.25), (0.5, 0.5), (0.78, 0.3), (0.3, 0.75), (0.7, 0.72))
HALF = 60


def _retouche(app):
    return app.state()["tools"]["retouche"]


def _settle(app):
    app.send("sleep 0.15")
    app.send("ready")
    app.send("sleep 0.1")


def _around(app, x, y):
    app.move(app.size()[0] // 2, 3)
    app.send("sleep 0.1")
    return app.pixels("autour", x - HALF, y - HALF, 2 * HALF + 1, 2 * HALF + 1)


def _center(before, after):
    """of the disc that changed: the middle of its extent, in 16 directions"""
    side = 2 * HALF + 1
    changed = [(i % side - HALF, i // side - HALF) for i, (a, b) in enumerate(zip(before, after))
               if max(abs(p - q) for p, q in zip(a, b)) > 2]
    if len(changed) < 30:
        return None
    sx = sy = 0.0
    for k in range(16):
        c, s = math.cos(math.pi * k / 16), math.sin(math.pi * k / 16)
        along = [x * c + y * s for x, y in changed]
        middle = (max(along) + min(along)) / 2
        sx += middle * c / 8
        sy += middle * s / 8
    return sx, sy


def test_open(app, check):
    app.send("show photo")
    app.send("ready")
    app.key("t")
    app.send("sleep 0.3")
    _settle(app)
    # those of the sidecar are off: the first click would bring them back too
    check("some are turned off", app.where("app-retouche-off"))
    app.click_on("app-retouche-on")
    _settle(app)
    x, y, w, h = app.where("app-retouche-soft")
    app.drag(x + w // 2, y + h - 10, x - 40, y + h - 10)
    x, y, w, h = app.where("app-retouche-tiles")
    app.click(x + w * 5 // 6, y + h // 2)
    r = _retouche(app)
    check.equal("Cloner, hard edges", (r["tool"], r["soft"]), (2, 0))


def _measure(app, check, what, most):
    zx, zy, w, h = app.state()["zones"]["photo"]
    worst = 0.0
    shell = 0.0
    app.key("h")
    for fx, fy in PLACES:
        sx, sy, sw, sh = app.state()["shown"]
        left, top = max(zx, sx), max(zy, sy)
        right, bottom = min(zx + w, sx + sw), min(zy + h, sy + sh)
        x, y = round(left + fx * (right - left)), round(top + fy * (bottom - top))
        before = _around(app, x, y)
        app.click(x, y)
        _settle(app)
        c = _retouche(app)["corrections"][-1]
        center = _center(before, _around(app, x, y))
        u, v = c["points"][:2]
        ours = json.loads(app.send("retouche view %r %r" % (u, v)))
        theirs = json.loads(app.send("essai view %r %r" % (u, v)))
        app.key("ctrl+z")
        _settle(app)
        if not check("%s: something changed there" % what, center):
            continue
        off = math.hypot(*center)
        worst = max(worst, off)
        shell = max(shell, math.hypot(theirs[0] - ours[0], theirs[1] - ours[1]))
        print("         %s, %4.2f %4.2f: %+.2f %+.2f px; frame %+.2f %+.2f" % (
            what, fx, fy, *center, theirs[0] - ours[0], theirs[1] - ours[1]), flush=True)
    app.key("h")
    check("%s: %.2f px of the screen at most (the conversion of the frame: %.2f)"
          % (what, worst, shell), worst <= most, worst)


def test_detail(app, check):
    app.key("z")
    _settle(app)
    check("at 100 %", app.state()["detail"])
    _measure(app, check, "100 %", 1.0)
    app.key("z")
    _settle(app)


def test_fit(app, check):
    x, y, w, h = app.where("app-retouche-size")
    app.click(x + w * 6 // 10, y + h - 10)
    app.send("sleep 0.2")
    _measure(app, check, "whole photo", 1.0)
