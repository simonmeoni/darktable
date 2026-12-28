"""Lot 6: the masks in the history of darktable, without the panel. What a mask
does is measured on exports of the file written beside the photo; with
APP_DT580=<darktable-cli 5.8.0> it must make the same pixels there."""

import colorsys
import json
import os
import random
import struct
import subprocess
import zlib

APP = {"pictures": 1}
WIDTH, HEIGHT = 900, 600

BRUSH, LINEAR, RADIAL, LIGHT, COLOR = range(5)
ADD, SUBTRACT, CROSS, PAINT = range(4)
EXPOSURE, CONTRAST, HIGHLIGHTS, SHADOWS, TEMPERATURE, SATURATION, TEXTURE, CLARITY = range(8)
EVERYWHERE = "add %d 0 100" % LIGHT


def _bands(rand):
    """nine colors from dark to light, with fine and coarse detail"""
    def color(x, y):
        light = 0.12 + 0.75 * y / HEIGHT
        i = x * 9 // WIDTH
        grain = 1 + 0.10 * (rand.random() - 0.5) + 0.12 * ((x // 25 + y // 25) % 2 - 0.5)
        return colorsys.hsv_to_rgb(i / 8, 0 if i == 8 else 0.45, min(1, light * grain))
    return color


def _photo(path, scene=_bands):
    color = scene(random.Random(6))
    rows = bytearray()
    for y in range(HEIGHT):
        rows.append(0)
        for x in range(WIDTH):
            rows += bytes(max(0, min(255, int(255 * c))) for c in color(x, y))

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n"
                + chunk(b"IHDR", struct.pack(">IIBBBBB", WIDTH, HEIGHT, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(bytes(rows), 1)) + chunk(b"IEND", b""))


def _open(app, path, scene=_bands):
    """the photo made here, in place of the first of the app"""
    app.quit()
    _photo(path, scene)
    app.start()
    app.send("show photo")
    app.send("ready")


def _run(app, line):
    return app.send("masques " + line)


def _masks(app):
    return json.loads(_run(app, "list"))["masks"]


def _hash(app):
    return app.state()["history_hash"]


def _undo(app, start, times=1):
    """a key may come late on a busy machine: waits for that history"""
    for _ in range(times):
        app.key("ctrl+z")
    return app.wait(lambda s: s["history_hash"] == start, 4)["history_hash"]


def _export(app, name, photo=None, again=False):
    """by the file; again: by the 5.8.0 too"""
    app.send("ready")
    app.send("reglages-save")
    photo = photo or os.path.join(app.photos, "0_essai.png")
    image = app.export(photo, photo + ".xmp", name)
    other = os.environ.get("APP_DT580")
    if other and again:
        ours = app.darktable
        # app.export() adds the end of the name
        app.darktable = other[:-len("-cli")]
        try:
            there = app.export(photo, photo + ".xmp", name + "-580")
        finally:
            app.darktable = ours
        _export.same.append((name, _difference(image[2], there[2])))
    return image


_export.same = []


def _difference(a, b):
    """the greatest, and the mean"""
    if len(a) != len(b):
        return 255, 255.0
    gaps = [abs(p - q) for p, q in zip(a, b)]
    return max(gaps), sum(gaps) / len(gaps)


def _mean(image, x0, y0, x1, y1):
    """of a part of the photo, 0 to 1"""
    width, height, data = image
    total = [0, 0, 0]
    count = 0
    for y in range(int(y0 * height), int(y1 * height), 3):
        for x in range(int(x0 * width), int(x1 * width), 3):
            for c in range(3):
                total[c] += data[3 * (y * width + x) + c]
            count += 1
    return [t / count for t in total]


def test_open(app, check):
    _open(app, os.path.join(app.photos, "0_essai.png"))
    app.send("tool reglages")
    app.send("ready")
    check.equal("no mask", _masks(app), [])


def test_same_numbers_as_the_whole_photo(app, check):
    """over the whole photo, a setting of a mask does what the slider does"""
    start = _hash(app)
    plain = _export(app, "rien")
    _run(app, EVERYWHERE)
    empty = _export(app, "vide")
    check("a mask at zero changes nothing", _difference(plain[2], empty[2])[0] <= 1,
          _difference(plain[2], empty[2]))
    check.equal("undone in one step", (_undo(app, start), _masks(app)), (start, []))
    for setting, key, value in ((EXPOSURE, "exp", 1), (EXPOSURE, "exp", -2), (CONTRAST, "con", 60),
                                (HIGHLIGHTS, "hl", -80), (SHADOWS, "sh", 70),
                                (SATURATION, "sat", 60), (SATURATION, "sat", -70),
                                (TEXTURE, "tex", 80), (CLARITY, "cla", 60)):
        name = "%s%d" % (key, value)
        app.send("reglages-set %s %s" % (key, value))
        whole = _export(app, name)
        _undo(app, start)
        _run(app, EVERYWHERE)
        _run(app, "set 0 %d %s" % (setting, value))
        local = _export(app, name + "-masque", again=True)
        gap = _difference(whole[2], local[2])
        effect = _difference(plain[2], whole[2])
        check("%s %s" % (key, value), effect[1] > 0.3 and gap[1] < 0.05 * effect[1] + 0.1,
              "effect %s, gap %s" % (effect, gap))
        mask = _masks(app)[0]
        check.equal("  read back", mask["values"][setting], value)
        check.equal("  and only that", sum(map(abs, mask["values"])), abs(value))
        check.equal("  undone", _undo(app, start, 2), start)


def test_temperature(app, check):
    start = _hash(app)
    plain = _export(app, "temp0")
    _run(app, EVERYWHERE)
    _run(app, "set 0 %d 60" % TEMPERATURE)
    warm = _export(app, "temp60", again=True)
    _run(app, "set 0 %d -60" % TEMPERATURE)
    cold = _export(app, "temp-60")
    a, b, c = (_mean(i, 0, 0, 1, 1) for i in (plain, warm, cold))
    check("warmer", b[0] - b[2] > a[0] - a[2] + 5, (a, b))
    check("colder", c[0] - c[2] < a[0] - a[2] - 5, (a, c))
    check("as light", abs(b[1] - a[1]) < 8 and abs(c[1] - a[1]) < 8, (a, b, c))
    check.equal("read back", _masks(app)[0]["values"][TEMPERATURE], -60)
    check.equal("undone", _undo(app, start, 3), start)


def test_zone(app, check):
    start = _hash(app)
    plain = _export(app, "zone0")
    _run(app, "add %d 0.5 0.3 0.5 0.7" % LINEAR)
    _run(app, "set 0 %d -3" % EXPOSURE)
    image = _export(app, "zone-droit")
    top, bottom = _mean(image, 0, 0, 1, 0.2), _mean(image, 0, 0.8, 1, 1)
    top0, bottom0 = _mean(plain, 0, 0, 1, 0.2), _mean(plain, 0, 0.8, 1, 1)
    check("full where the gradient starts", top[1] < 0.6 * top0[1], (top0, top))
    check("nothing where it ends", abs(bottom[1] - bottom0[1]) < 1, (bottom0, bottom))
    _run(app, "then 0 %d %d 0.2 0.1 0.15 0.15 20 0" % (SUBTRACT, RADIAL))
    image = _export(app, "zone-moins")
    a, b = _mean(image, 0.17, 0.07, 0.23, 0.13), _mean(plain, 0.17, 0.07, 0.23, 0.13)
    check("what is subtracted is as before", abs(a[1] - b[1]) < 1.5, (b, a))
    _run(app, "invert 0")
    image = _export(app, "zone-inverse")
    a = _mean(image, 0, 0.8, 1, 1)
    check("inverted: the other side", a[1] < 0.6 * bottom0[1], (bottom0, a))
    a = _mean(image, 0.6, 0, 1, 0.2)
    b = _mean(plain, 0.6, 0, 1, 0.2)
    check("and no longer the first", abs(a[1] - b[1]) < 1, (b, a))
    _run(app, "then 0 %d %d 0.05 0.3 0 0.7 0.1 0.9 0.1" % (ADD, BRUSH))
    image = _export(app, "zone-pinceau", again=True)
    a = _mean(image, 0.75, 0.08, 0.85, 0.12)
    b = _mean(plain, 0.75, 0.08, 0.85, 0.12)
    check("a brush adds to what one sees", a[1] < 0.6 * b[1], (b, a))
    mask = _masks(app)[0]
    check.equal("read back", [x["kind"] for x in mask["areas"]], [LINEAR, RADIAL, BRUSH])
    check.equal("one step for each", _undo(app, start, 5), start)


def test_after_a_reload(app, check):
    _run(app, "add %d 0.5 0.5 0.3 0.2 50 20" % RADIAL)
    _run(app, "set 0 %d 1.5" % EXPOSURE)
    _run(app, "set 0 %d 40" % SATURATION)
    _run(app, "set 0 %d -30" % HIGHLIGHTS)
    _run(app, "name 0 Le visage")
    _run(app, "add %d 0.2 0.5 0.8 0.5" % LINEAR)
    _run(app, "set 1 %d 30" % TEMPERATURE)
    before = _masks(app)
    check.equal("the names", [m["name"] for m in before], ["Le visage", "Essai"])
    image = _export(app, "deux", again=True)
    app.send("show grid")
    app.send("sleep 0.5")
    app.send("show photo")
    app.send("ready")
    check.equal("the same masks after a while", _masks(app), before)
    check("and pixels", _difference(image[2], _export(app, "deux-relu")[2])[0] <= 1)


def test_off_and_removed(app, check):
    start = _hash(app)
    with_it = _export(app, "allume")
    _run(app, "off 0 1")
    check("its eye is off", _masks(app)[0]["off"])
    check.equal("its values are kept", _masks(app)[0]["values"][EXPOSURE], 1.5)
    without = _export(app, "eteint")
    check("off, it does nothing", _difference(with_it[2], without[2])[1] > 1)
    _run(app, "off 0 0")
    check("on again, all of it", _difference(with_it[2], _export(app, "rallume")[2])[0] <= 1)
    check.equal("undone", _undo(app, start, 2), start)
    _run(app, "remove 0")
    masks = _masks(app)
    check.equal("the other one stays", [m["name"] for m in masks], ["Essai"])
    check.equal("and still works", masks[0]["values"][TEMPERATURE], 30)
    check("pixels of a removed mask are gone",
          _difference(with_it[2], _export(app, "enleve")[2])[1] > 1)
    check.equal("undone in one step", _undo(app, start), start)
    check.equal("both are there", [m["name"] for m in _masks(app)], ["Le visage", "Essai"])
    check("with its pixels", _difference(with_it[2], _export(app, "rendu")[2])[0] <= 1)
    app.key("ctrl+shift+z")
    app.wait(lambda s: s["history_hash"] != start, 4)
    check.equal("redone", [m["name"] for m in _masks(app)], ["Essai"])
    _undo(app, start)


def test_same_as_5_8_0(app, check):
    if not _export.same:
        return
    for name, gap in _export.same:
        check("%s in 5.8.0" % name, gap[0] <= 1, gap)
