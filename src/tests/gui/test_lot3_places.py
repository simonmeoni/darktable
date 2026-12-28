"""lot 3, the photo is where the clicks and the rings are: measured on the
pixels, after many starts and whatever is opened, closed or resized around it.
APP_STARTS sets how many starts"""

import math
import os
import shutil
import subprocess

APP = {"pictures": 3}
WIDTH, HEIGHT = 5400, 3780
STARTS = int(os.environ.get("APP_STARTS", "6"))
# some for each start: a click corrects one
DUSTS = [(600 + 600 * i, y) for y in (900, 1890, 2880) for i in range(8)]


def _r(app):
    return app.state()["tools"]["retouche"]


def _settle(app):
    app.send("sleep 0.15")
    app.send("ready")
    app.send("sleep 0.1")


def _view(app, x, y):
    zx, zy, _, _ = app.state()["zones"]["photo"]
    vx, vy, _ = eval(app.send("retouche view %r %r" % (x / WIDTH, y / HEIGHT)))
    return zx + vx, zy + vy


def _open(app):
    app.send("show photo")
    app.send("ready")
    for _ in range(12):
        if app.state()["title"].startswith("0_scan"):
            break
        app.key("Left")
        app.send("ready")
    app.wait(lambda s: s["photo"] and s["title"].startswith("0_scan"))
    if not app.where("app-retouche-size"):
        app.key("t")
    _settle(app)


def _screen(app, name="vu", pointer=None):
    app.move(*(pointer or (app.size()[0] // 2, 3)))
    app.send("sleep 0.2")
    width, height = app.size()
    path = app.capture(name)
    data = subprocess.run(["convert", path, "-alpha", "off", "-colorspace", "Gray", "-depth", "8", "gray:-"],
                          check=True, capture_output=True).stdout
    assert len(data) == width * height
    return data, width


def _shift(app):
    """how far the photo on the screen is from the one of the clicks, in pixels.
    By its four edges when it is whole, by a dust otherwise"""
    zx, zy, zw, zh = app.state()["zones"]["photo"]
    x0, y0 = _view(app, 0, 0)
    x1, y1 = _view(app, WIDTH, HEIGHT)
    data, width = _screen(app)
    if not app.state()["detail"]:
        j, i = round(y0 + (y1 - y0) * 0.35), round(x0 + (x1 - x0) * 0.385)
        across = [k for k in range(zx, zx + zw) if data[j * width + k] > 70]
        down = [k for k in range(zy, zy + zh) if data[k * width + i] > 70]
        found = (across[0] - x0, across[-1] + 1 - x1, down[0] - y0, down[-1] + 1 - y1)
    else:
        x, y = _view(app, *DUSTS[-1])
        found = _dust(data, width, x, y)
        found = (found[0] - x, found[1] - y)
    return max(map(abs, found)), [round(v, 1) for v in found]


def _dust(data, width, x, y, reach=14):
    """the middle of the white spot near a place"""
    sx = sy = n = 0
    for j in range(round(y) - reach, round(y) + reach + 1):
        for i in range(round(x) - reach, round(x) + reach + 1):
            v = max(0, data[j * width + i] - 190)
            sx, sy, n = sx + v * (i + 0.5), sy + v * (j + 0.5), n + v
    return (sx / n, sy / n) if n else (-1e3, -1e3)


def _ring(app, x, y):
    """how far the ring that is drawn there is from a place: that of the circle
    with the most of what the key that hides the marks takes away"""
    # they are drawn while the pointer is over the photo
    zx, zy, zw, zh = app.state()["zones"]["photo"]
    marks, width = _screen(app, "marques", (zx + zw - 40, zy + zh - 40))
    app.key("h")
    without, _ = _screen(app, "sans", (zx + zw - 40, zy + zh - 40))
    app.key("h")
    best = (-1, 0, 0, 0)
    turn = [(math.cos(a / 24 * math.pi), math.sin(a / 24 * math.pi)) for a in range(48)]
    for dy in range(-12, 13):
        for dx in range(-12, 13):
            for r in range(4, 16):
                total = 0
                for c, s in turn:
                    k = int(y + dy + r * s) * width + int(x + dx + r * c)
                    total += min(60, abs(marks[k] - without[k]))
                best = max(best, (total, dx, dy, r))
    return best


def _click_what_is_seen(app, check, what, dust):
    """as a hand does: on the pixels of the dust, not where it should be"""
    before, width = _screen(app, "avant")
    x, y = _view(app, *dust)
    x, y = _dust(before, width, x, y)
    if not check("%s: the dust is seen" % what, x > 0):
        return
    app.click(int(x), int(y))
    _settle(app)
    made = _r(app)["corrections"][-1]
    u, v = made["points"][0] * WIDTH, made["points"][1] * HEIGHT
    x0, _ = _view(app, 0, 0)
    x1, _ = _view(app, WIDTH, 0)
    scale = (x1 - x0) / WIDTH
    off = math.hypot(u - dust[0], v - dust[1]) * scale
    check("%s: the correction is on it" % what, off < 1.6, "%.1f" % off)
    after, width = _screen(app, "apres")
    left = max(abs(after[(int(y) + j) * width + int(x) + i]
                   - after[(int(y) + j) * width + int(x) + i + round(40 * scale)])
               for i in (-1, 0, 1) for j in (-1, 0, 1))
    check("%s: it is gone" % what, left < 12, left)
    ring = _ring(app, x, y)
    check("%s: the ring is around it" % what, max(abs(ring[1]), abs(ring[2])) <= 1, ring)


def _in_place(app, check, what):
    _settle(app)
    far, all_of_them = _shift(app)
    check("%s: the photo is where the clicks are" % what, far <= 1.5, all_of_them)


def test_starts(app, check):
    app.quit()
    path = os.path.join(app.photos, "0_scan.tif")
    draw = []
    for x, y in DUSTS:
        draw += ["-draw", "circle %d,%d %d,%d" % (x, y, x + 18, y)]
    subprocess.run(["convert", "-size", "%dx%d" % (WIDTH, HEIGHT), "xc:rgb(120,120,120)", "-fill", "white",
                    *draw, "-type", "TrueColor", "-depth", "16", "-compress", "none", path], check=True)
    small = os.path.join(app.photos, "1_autre_%d.tif")
    for i in range(8):
        subprocess.run(["convert", path, "-resize", "1800x", small % i], check=True)
    for i in range(STARTS):
        # as the first time: the photos are read while it starts, and one can be
        # opened before the end of it
        for name in (".config", ".cache"):
            shutil.rmtree(os.path.join(app.home, name), ignore_errors=True)
        for name in os.listdir(app.photos):
            if name.endswith(".xmp"):
                os.unlink(os.path.join(app.photos, name))
        app.start()
        _open(app)
        _in_place(app, check, "start %d" % (i + 1))
        if i < len(DUSTS) - 1:
            _click_what_is_seen(app, check, "start %d" % (i + 1), DUSTS[i])
        if i < STARTS - 1:
            app.quit()


def test_around_it(app, check):
    width, height = app.size()
    steps = [("a smaller window", lambda: app.resize(1240, 800)),
             ("a larger one", lambda: app.resize(1590, 990)),
             ("the first one", lambda: app.resize(width, height)),
             ("one pixel more", lambda: app.resize(width + 1, height + 1)),
             ("one pixel less", lambda: app.resize(width, height)),
             ("the photo alone", lambda: app.key("f")),
             ("with the rest again", lambda: app.key("f")),
             ("the grid and back", lambda: (app.key("g"), app.send("ready"), app.key("d")))]
    for name in ("app-tool-albums", "app-film", "app-tool-reglages"):
        for state in ("clicked", "clicked again"):
            steps.append(("%s %s" % (name, state), (lambda n: lambda: app.click_on(n))(name)))
    for detail in (False, True):
        if app.state()["detail"] != detail:
            app.move(*map(round, _view(app, *DUSTS[-1])))
            app.key("z")
            _settle(app)
        for what, act in steps:
            act()
            app.send("ready")
            if not app.where("app-retouche-size") and app.state()["full"] is False:
                app.key("t")
            _in_place(app, check, "%s, %s" % ("100 %" if detail else "whole", what))
    app.key("z")
    _settle(app)
