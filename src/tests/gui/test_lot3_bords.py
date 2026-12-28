"""lot 3, what is near a correction: an edge, a hair, a faint dust, a third one.
Nothing changes out of the rings that were placed; a dust is wholly removed or
wholly left, never cut; a click on a dust that is left always corrects it"""

import json
import math
import os
import subprocess

import numpy as np

APP = {"pictures": 1}
WIDTH, HEIGHT = 3600, 2400
SEEN = 9
# a hair 24 pixels from two dusts, where one pixel of the screen is 4 of the photo
SEEN_BY_A_HAIR = 11
BIG, MIDDLE, SMALL = 30, 22, 18
# of the softness of the start
SOFT = 1.35
DARK, LIGHT = (20, 25, 18), (118, 135, 150)


def _ring(size):
    """the radius of a brush, in pixels"""
    return (0.0004 + 0.0996 * (size / 100) ** 2) * HEIGHT


def _cells():
    """name, ground, brush, dusts clicked, dusts left alone (x, y, radius, light), more"""
    cells = []
    for ground, name, dust, faint in ((DARK, "dark", 238, 62), (LIGHT, "light", 238, 178),
                                      (LIGHT, "black", 8, 88)):
        for gap in (26, 34):
            pair = [(0, 0, 5, dust), (gap, 0, 5, dust)]
            for kind, others in (("edge", []), ("hair", []),
                                 ("faint", [(gap // 2, 28, 4, faint)]),
                                 ("third", [(gap // 2, gap + 4, 5, dust)])):
                cells.append(("%s %s %d" % (name, kind, gap), ground, BIG, pair, others, kind))
        for i, (radius, gap) in enumerate(((7, 20), (7, 24), (8, 23), (8, 26), (9, 24), (9, 25), (9, 27))):
            a = 0.9 * i
            pair = [(0, 0, radius, dust),
                    (round(gap * math.cos(a)), round(gap * math.sin(a)), radius - 1, dust)]
            cells.append(("%s large %d %d" % (name, radius, gap), ground, BIG, pair, [], ""))
        for i, gap in enumerate((17, 18, 20)):
            a = 0.5 + 1.1 * i
            pair = [(0, 0, 4, dust), (round(gap * math.cos(a)), round(gap * math.sin(a)), 4, dust)]
            cells.append(("%s small %d" % (name, gap), ground, SMALL, pair, [], ""))
    return [(*c, 170 + 290 * (i % 12), 120 + 200 * (i // 12)) for i, c in enumerate(cells)]


CELLS = _cells()
LONG = 240


def _strokes():
    """a scratch from its left end, and a dust at its end or beside it"""
    out = []
    for i, (ground, dust) in enumerate(((DARK, 238), (LIGHT, 238), (LIGHT, 8))):
        for j, (kind, x, y) in enumerate((("end", LONG + 20, 0), ("end", LONG + 27, 3), ("side", 120, 17),
                                          ("side", 120, 24), ("side", 60, -34))):
            out.append(("%s %s %d" % (ground, kind, max(abs(y), x - LONG)), ground, (x, y, 7, dust),
                        500 + 560 * j, 1300 + 200 * i))
    return out


STROKES = _strokes()


def _blurred(a):
    """over 5 x 5 pixels"""
    for axis in (0, 1):
        a = sum(np.roll(a, i, axis) for i in range(-2, 3)) / 5
    return a


def _disc(photo, x, y, radius, light):
    k = radius + 4
    j, i = np.mgrid[-k:k + 1, -k:k + 1]
    m = np.clip(radius + 0.5 - np.hypot(i, j), 0, 1)[..., None]
    part = photo[y - k:y + k + 1, x - k:x + k + 1]
    part[:] = part * (1 - m) + light * m


def _write(path, photo):
    data = np.clip(photo, 0, 255) * 257
    subprocess.run(["convert", "-size", "%dx%d" % (WIDTH, HEIGHT), "-depth", "16", "-endian", "MSB",
                    "rgb:-", "-type", "TrueColor", "-compress", "none", path],
                   input=data.astype(">u2").tobytes(), check=True)


def _scan(app):
    rng = np.random.default_rng(3)
    photo = np.empty((HEIGHT, WIDTH, 3), np.float32)
    photo[:] = LIGHT
    for _, ground, _, _, _, kind, x, y in CELLS:
        photo[y - 100:y + 100, x - 145:x + 145] = ground
        if kind == "edge":
            photo[y + 30:y + 100, x - 100:x + 130] = (70, 85, 60) if ground == DARK else (60, 70, 80)
        if kind == "hair":
            for i in range(-80, 120):
                j = y + 34 - round(0.1 * (i + 80))
                photo[j:j + 2, x + i] = (58, 62, 56) if ground == DARK else (70, 80, 90)
    for _, ground, _, x, y in STROKES:
        photo[y - 100:y + 100, x - 140:x + 460] = ground
    grain = rng.normal(0, 1, (HEIGHT, WIDTH))
    photo += 1.5 * _blurred(grain)[..., None] * 3
    clean = photo.copy()
    for _, _, _, clicked, others, _, x, y in CELLS:
        for dx, dy, radius, light in clicked + others:
            _disc(photo, x + dx, y + dy, radius, light)
    for _, _, (dx, dy, radius, light), x, y in STROKES:
        photo[y - 2:y + 3, x:x + LONG] = light
        _disc(photo, x + dx, y + dy, radius, light)
    _write(os.path.join(app.home, "clean.tif"), clean)
    _write(_photo(app), photo)


def _photo(app):
    return os.path.join(app.photos, "0_scan.tif")


def _r(app):
    return app.state()["tools"]["retouche"]


def _settle(app):
    app.send("sleep 0.15")
    app.send("ready")
    app.send("sleep 0.1")


def _at(app, x, y):
    zx, zy, _, _ = app.state()["zones"]["photo"]
    vx, vy, _ = json.loads(app.send("retouche view %r %r" % (x / WIDTH, y / HEIGHT)))
    return round(zx + vx), round(zy + vy)


def _cli(app, photo, xmp, name, *options):
    path = os.path.join(app.home, name + ".ppm")
    if os.path.exists(path):
        os.unlink(path)
    subprocess.run([app.darktable + "-cli", photo, *([xmp] if xmp else []), path, *options,
                    "--core", "--disable-opencl", "--library", ":memory:",
                    "--conf", "plugins/imageio/format/ppm/bpp=8",
                    "--conf", "write_sidecar_files=never",
                    "--configdir", os.path.join(app.home, "cli"),
                    "--cachedir", os.path.join(app.home, "cli")],
                   env=app.env, check=True, capture_output=True)
    with open(path, "rb") as f:
        data = f.read()
    _, width, height, most = data.split(None, 4)[:4]
    width, height, deep = int(width), int(height), 2 if int(most) > 255 else 1
    return np.frombuffer(data[-width * height * 3 * deep:], np.uint8)[::deep].reshape(
        height, width, 3).astype(np.float32)


REDUCED = ("--width", "1200", "--height", "800", "--hq", "false")
_ref = {}


def _export(app):
    app.key("g")
    app.send("ready")
    app.send("sleep 0.8")
    data = [_cli(app, _photo(app), _photo(app) + ".xmp", "vu", *o) for o in ((), REDUCED)]
    app.key("d")
    app.send("ready")
    if not app.where("app-retouche-size"):
        app.key("t")
    _settle(app)
    return data


def _brush(app, size):
    """with nothing chosen, on clean ground"""
    app.move(*_at(app, 3500, 2300))
    app.send("sleep 0.1")
    for _ in range(60):
        now = _r(app)["size"]
        if abs(now - size) < 1.01:
            break
        app.key("bracketleft" if now > size else "bracketright")
        app.send("sleep 0.05")
    app.send("sleep 0.9")
    _settle(app)
    return _r(app)["size"]


def _clear(app):
    ids = _r(app)["corrections"]
    while ids:
        app.send("retouche remove " + " ".join(str(c["id"]) for c in ids))
        ids = _r(app)["corrections"]
    _settle(app)


def _zoom(app, x=None, y=None):
    if x is not None:
        app.move(*_at(app, x, y))
        app.send("sleep 0.1")
    app.key("z")
    app.wait(lambda s: s["detail"] == (x is not None))
    _settle(app)


def _kept(seen, dust, x, y):
    """how much of a dust there is, 0 to 1, in its worst quarter and in its best"""
    dx, dy, radius, _ = dust
    parts = []
    for qx in (-1, 1):
        for qy in (-1, 1):
            half = radius // 2
            cx, cy = x + dx + qx * half, y + dy + qy * half
            area = slice(cy - 1, cy + 2), slice(cx - 1, cx + 2)
            all_, clean = _ref["all"][0][area].mean((0, 1)), _ref["clean"][0][area].mean((0, 1))
            d = all_ - clean
            parts.append(float((seen[0][area].mean((0, 1)) - clean) @ d / (d @ d)))
    return min(parts), max(parts)


def _from_line(x, y, points, right):
    """how far each pixel around x, y is from a line, and that part of a photo"""
    x0, x1 = max(0, x - 100), min(WIDTH, x + right + 101)
    y0, y1 = max(0, y - 95), min(HEIGHT, y + 96)
    j, i = np.mgrid[y0:y1, x0:x1].astype(np.float32)
    i -= x
    j -= y
    best = None
    for a, b in zip(points, points[1:] or points):
        d = b[0] - a[0], b[1] - a[1]
        t = np.clip(((i - a[0]) * d[0] + (j - a[1]) * d[1]) / max(1e-6, d[0] ** 2 + d[1] ** 2), 0, 1)
        far = np.hypot(i - a[0] - t * d[0], j - a[1] - t * d[1])
        best = far if best is None else np.minimum(best, far)
    return best, (slice(y0, y1), slice(x0, x1))


def _judge(check, what, seen, x, y, placed, ring, removed, others):
    """placed: the line of the rings; removed: the dusts under it; others: the
    dusts that nobody aimed at"""
    gone = []
    for dust in others:
        least, most = _kept(seen, dust, x, y)
        check("%s: the other one is not cut" % what, least > 0.85 or most < 0.15,
              "%.2f to %.2f" % (least, most))
        if least <= 0.85:
            gone.append(dust)
    right = max(p[0] for p in placed)
    far, area = _from_line(x, y, placed, right)
    beyond = far > SOFT * ring + 3
    for dx, dy, radius, _ in gone:
        # a dust that goes takes what is around it
        beyond &= _from_line(x, y, [placed[-1][:2], (dx, dy)], right)[0] > ring + radius
    change = np.abs(_blurred((seen[0] - _ref["all"][0])[area]).mean(-1))
    worst = float((change * beyond).max())
    check("%s: nothing changed out of the rings" % what, worst < SEEN, worst)
    for size, scale in ((0, 1), (1, 3)):
        worst = 0
        for dx, dy, radius, _ in removed:
            cx, cy, k = (x + dx) // scale, (y + dy) // scale, 24 // scale
            part = slice(cy - k, cy + k + 1), slice(cx - k, cx + k + 1)
            d = (seen[size] - _ref["clean"][size])[part]
            d = np.abs((_blurred(d) if scale == 1 else d).mean(-1))
            j, i = np.mgrid[-k:k + 1, -k:k + 1] * scale
            here = np.hypot(i, j) < radius + 3
            # beside those that are left, their skirt is
            for ox, oy, other, _ in others:
                if (ox, oy, other, _) not in gone:
                    here &= np.hypot(i - ox + dx, j - oy + dy) > other + (4 if scale == 1 else 8)
            worst = max(worst, float((d * here).max()))
        check("%s: what was aimed at is gone%s" % (what, " (small export)" if size else ""),
              worst < (SEEN_BY_A_HAIR if " hair " in what else SEEN), worst)


def test_open(app, check):
    app.quit()
    _scan(app)
    clean = os.path.join(app.home, "clean.tif")
    _ref["all"] = [_cli(app, _photo(app), None, "all", *o) for o in ((), REDUCED)]
    _ref["clean"] = [_cli(app, clean, None, "clean", *o) for o in ((), REDUCED)]
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    _settle(app)
    check.equal("open", _r(app)["count"], 0)


def _clicks(app, check, detail, cells):
    name = "100 %" if detail else "fit"
    _clear(app)
    left = {c[0]: list(c[3]) for c in cells}
    for turn in (0, 1):
        for size in (BIG, SMALL):
            size = _brush(app, size) and size
            for what, _, brush, _, _, _, x, y in cells:
                if brush != size or not left[what]:
                    continue
                if detail:
                    _zoom(app, x, y)
                count = _r(app)["count"]
                dust = left[what][0]
                app.click(*_at(app, x + dust[0], y + dust[1]))
                _settle(app)
                check.equal("%s, %s, click %d: a correction" % (name, what, turn + 1),
                            _r(app)["count"], count + 1)
                if detail:
                    _zoom(app)
        app.move(app.size()[0] // 2, 3)
        app.send("sleep 0.3")
        app.capture("%s-%d" % ("cent" if detail else "ajuste", turn + 1))
        seen = _export(app)
        for what, _, brush, pair, others, _, x, y in cells:
            aimed = pair[:turn + 1]
            _judge(check, "%s, %s, %d" % (name, what, turn + 1), seen, x, y, [d[:2] for d in aimed],
                   _ring(brush), aimed, pair[turn + 1:] + others)
            left[what] = [d for d in pair[turn + 1:] if _kept(seen, d, x, y)[1] > 0.15]


def test_clicks_at_fit(app, check):
    _clicks(app, check, False, CELLS)


def test_clicks_at_100(app, check):
    _clicks(app, check, True, CELLS)


def test_strokes(app, check):
    """what the stroke touches goes, and it alone"""
    for detail in (False, True):
        _clear(app)
        ring = _ring(_brush(app, MIDDLE))
        for what, _, _, x, y in STROKES:
            if detail:
                _zoom(app, x + LONG // 2, y)
            count = _r(app)["count"]
            (x0, y0), (x1, y1) = _at(app, x, y), _at(app, x + LONG, y)
            app.xdotool("mousemove", x0, y0, "mousedown", 1)
            for i in range(1, 13):
                app.xdotool("mousemove", round(x0 + (x1 - x0) * i / 12), y0 + (y1 - y0) * i // 12)
            app.send("sleep 0.05")
            app.xdotool("mouseup", 1)
            _settle(app)
            check.equal("%s: one more" % what, _r(app)["count"], count + 1)
            if detail:
                _zoom(app)
        app.capture("traits-%s" % ("cent" if detail else "ajuste"))
        seen = _export(app)
        for what, _, dust, x, y in STROKES:
            name = "%s, stroke, %s" % ("100 %" if detail else "fit", what)
            line = [(0, 0), (LONG, 0)]
            near = math.hypot(max(0, dust[0] - LONG), dust[1]) - dust[2]
            _judge(check, name, seen, x, y, line, ring, [(i, 0, 3, 0) for i in range(0, LONG, 12)], [dust])
            if abs(near - ring) > 5:
                least, _ = _kept(seen, dust, x, y)
                check("%s: %s" % (name, "taken" if near < ring else "left"), (least > 0.85) == (near > ring),
                      least)
