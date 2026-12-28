"""lot 3, dusts that nearly touch, as a scan has them: each click removes one, and
nothing gray is left; on a dark and on a light ground, in both orders, at every zoom"""

import os
import subprocess

APP = {"pictures": 1}
WIDTH, HEIGHT = 2400, 3600
RADIUS = 7
GAPS = (20, 26, 34, 38, 45)
# the light of the ground, and the height of the two rows: from the left, from the right
ROWS = ((600, False), (1200, True), (2400, False), (3000, True))
PAIRS = [(300 + 440 * i, y, gap, back) for y, back in ROWS for i, gap in enumerate(GAPS)]


def _scan(path):
    draw = ["-fill", "white", "-stroke", "none"]
    for x, y, gap, _ in PAIRS:
        for at in (x, x + gap):
            draw += ["-draw", "circle %d,%d %d,%d" % (at, y, at + RADIUS, y)]
    subprocess.run(["convert", "-size", "%dx%d" % (WIDTH, HEIGHT), "-seed", "5",
                    "xc:rgb(20,26,18)", "-fill", "rgb(60,150,185)", "-draw",
                    "rectangle 0,0 %d,1800" % WIDTH, "-attenuate", "0.08", "+noise", "Gaussian",
                    *draw, "-blur", "0x0.8", "-type", "TrueColor", "-depth", "16",
                    "-compress", "none", path], check=True)


def _r(app):
    return app.state()["tools"]["retouche"]


def _settle(app):
    app.send("sleep 0.15")
    app.send("ready")
    app.send("sleep 0.1")


def _at(app, x, y):
    zx, zy, _, _ = app.state()["zones"]["photo"]
    vx, vy, _ = eval(app.send("retouche view %r %r" % (x / WIDTH, y / HEIGHT)))
    return round(zx + vx), round(zy + vy)


def _off(app):
    app.move(app.size()[0] // 2, 3)
    app.send("sleep 0.15")


def _left(pixels, width, x, y, gap, scale):
    """what is seen of a pair: how far from the ground the worst place is, on the
    mean of a few pixels, for the grain"""
    def mean(cx, cy, half):
        rows = range(round(cy) - half, round(cy) + half + 1)
        columns = range(round(cx) - half, round(cx) + half + 1)
        v = [sum(pixels(i, j)) / 3 for j in rows for i in columns]
        return sum(v) / len(v)
    half = 2 if scale > 0.7 else 0
    ground = sorted(mean((x + dx) * scale, (y + dy) * scale, 3)
                    for dx, dy in ((-110, 0), (gap + 110, 0), (0, -110), (0, 110)))
    ground = (ground[1] + ground[2]) / 2
    step = max(3, round(1 / scale))
    return max(abs(mean((x + dx) * scale, (y + dy) * scale, half) - ground)
               for dx in range(-RADIUS - 3, gap + RADIUS + 4, step)
               for dy in range(-RADIUS - 3, RADIUS + 4, step))


def _on_screen(app, pair, name="vu"):
    x, y, gap, _ = pair
    x0, y0 = _at(app, x, y)
    x1, _ = _at(app, x + 240, y)
    scale = (x1 - x0) / 240
    reach = round(130 * scale) + 4
    width = 2 * reach + round(gap * scale) + 1
    p = app.pixels(name, x0 - reach, y0 - reach, width, 2 * reach + 1)
    return _left(lambda i, j: p[(j + reach) * width + i + reach], width, 0, 0, gap, scale)


def _click(app, pair):
    x, y, gap, back = pair
    for at in ((x + gap, x) if back else (x, x + gap)):
        before = _r(app)["count"], app.state()["history_hash"]
        app.click(*_at(app, at, y))
        _settle(app)
        if app.state()["history_hash"] != before[1]:
            app.key("ctrl+z")
            _settle(app)
            undone = _r(app)["count"], app.state()["history_hash"]
            app.key("ctrl+shift+z")
            _settle(app)
            if undone != before:
                return False
    return True


# of a place a hand would aim at, some grain is left
SEEN = 9


def test_open(app, check):
    app.quit()
    _scan(os.path.join(app.photos, "0_scan.tif"))
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    _settle(app)
    _off(app)
    check("dusts", min(_on_screen(app, p) for p in PAIRS) > 40)


def test_quick_clicks(app, check):
    """the photo is not computed again between two of them"""
    pairs = [p for p in PAIRS if p[2] == 45]
    for x, y, gap, back in pairs:
        for at in ((x + gap, x) if back else (x, x + gap)):
            app.click(*_at(app, at, y))
    _settle(app)
    check.equal("one each", _r(app)["count"], 2 * len(pairs))
    _off(app)
    for pair in pairs:
        left = _on_screen(app, pair)
        check("%s: both are gone" % (pair,), left < SEEN, left)
    for _ in range(2 * len(pairs)):
        app.key("ctrl+z")
    _settle(app)
    check.equal("one step each", _r(app)["count"], 0)


def test_seen_whole(app, check):
    for pair in PAIRS:
        check("%s: one step a click" % (pair,), _click(app, pair))
    _off(app)
    _settle(app)
    app.capture("ajuste")
    for pair in PAIRS:
        left = _on_screen(app, pair)
        check("%s: both are gone" % (pair,), left < SEEN, left)


def _export(app, name, check, *options):
    photo = os.path.join(app.photos, "0_scan.tif")
    path = os.path.join(app.home, name + ".ppm")
    subprocess.run([app.darktable + "-cli", photo, photo + ".xmp", path, *options,
                    "--core", "--disable-opencl", "--library", ":memory:",
                    "--conf", "plugins/imageio/format/ppm/bpp=8",
                    "--configdir", os.path.join(app.home, "cli"),
                    "--cachedir", os.path.join(app.home, "cli")],
                   env=app.env, check=True, capture_output=True)
    with open(path, "rb") as f:
        data = f.read()
    _, width, height, most = data.split(None, 4)[:4]
    width, height, deep = int(width), int(height), 2 if int(most) > 255 else 1
    data = data[-width * height * 3 * deep::deep]
    for pair in PAIRS:
        left = _left(lambda i, j: data[3 * (j * width + i):3 * (j * width + i) + 3], width,
                     *pair[:3], width / WIDTH)
        check("%s, %s: both are gone" % (name, pair), left < SEEN, left)


def _exports(app, check, name):
    app.key("g")
    app.send("ready")
    app.send("sleep 0.8")
    _export(app, name + "-plein", check)
    _export(app, name + "-1000", check, "--width", "1000", "--height", "1500", "--hq", "false")
    app.key("d")
    app.send("ready")
    if not app.where("app-retouche-size"):
        app.key("t")
    _settle(app)


def test_exported(app, check):
    _exports(app, check, "ajuste")


def test_at_100(app, check):
    ids = [c for c in _r(app)["corrections"]]
    while ids:
        app.send("retouche remove " + " ".join(str(c["id"]) for c in ids))
        ids = _r(app)["corrections"]
    _settle(app)
    for pair in PAIRS:
        app.move(*_at(app, *pair[:2]))
        app.send("sleep 0.1")
        app.key("z")
        _settle(app)
        check("%s: one step a click" % (pair,), _click(app, pair))
        _off(app)
        left = _on_screen(app, pair)
        check("100 %%, %s: both are gone" % (pair,), left < SEEN, left)
        app.key("z")
        _settle(app)
    _exports(app, check, "cent")
