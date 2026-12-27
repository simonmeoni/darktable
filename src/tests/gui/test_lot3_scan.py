"""lot 3, a scan: a dark TIFF with white dusts. What counts is what is seen: a
corrected dust is gone, marks included, wherever the pointer is."""

import base64
import glob
import os
import re
import struct
import subprocess
import time
import zlib

APP = {"pictures": 1}
WIDTH, HEIGHT = 2000, 3000
# in the sky, in the dark, on the edge of nothing: x, y, radius
DUSTS = ((800, 900, 8), (520, 2300, 16), (1300, 2600, 8), (1500, 700, 11), (700, 2700, 9))
HAIR = ((1300, 1900), (1330, 2050), (1290, 2230))


def _scan(path):
    draw = ["-fill", "white", "-stroke", "none"]
    for x, y, r in DUSTS:
        draw += ["-draw", "circle %d,%d %d,%d" % (x, y, x + r, y)]
    draw += ["-fill", "none", "-stroke", "white", "-strokewidth", "12", "-draw",
             "polyline " + " ".join("%d,%d" % p for p in HAIR)]
    subprocess.run(["convert", "-size", "%dx%d" % (WIDTH, HEIGHT), "-seed", "5", "xc:rgb(20,26,18)",
                    "-fill", "rgb(30,140,180)", "-draw", "rectangle 0,0 %d,1700" % WIDTH,
                    "-attenuate", "0.08", "+noise", "Gaussian", *draw, "-blur", "0x0.8",
                    "-type", "TrueColor", "-depth", "16", "-compress", "none", path], check=True)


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


def _click(app, x, y):
    app.click(*_at(app, x, y))


def _off(app):
    app.move(app.size()[0] // 2, 3)
    app.send("sleep 0.15")


def _seen(app, x, y, half, name="vu"):
    """light of the screen around a place of the photo, marks included"""
    cx, cy = _at(app, x, y)
    side = 2 * half + 1
    gray = [sum(p) / 3 for p in app.pixels(name, cx - half, cy - half, side, side)]
    return [gray[i * side:(i + 1) * side] for i in range(side)]


def _bright(app, dust, half=1):
    """how much lighter than the photo around: the middle of the dust. What is
    around is read far enough from any mark"""
    x, y, _ = dust
    middle = _seen(app, x, y, half)
    ground = _seen(app, x + 70 if app.state()["detail"] else x + 130, y, 2)
    return max(map(max, middle)) - sum(map(sum, ground)) / 25


def _whites(app, dust, half):
    """how many pixels are much lighter than the dark photo"""
    return sum(p > 150 for row in _seen(app, dust[0], dust[1], half) for p in row)


def _clear(app):
    ids = [str(c["id"]) for c in _r(app)["corrections"]]
    if ids:
        app.send("retouche remove " + " ".join(ids))
        _settle(app)


def _paint(app, up=True):
    points = [_at(app, *p) for p in HAIR]
    app.xdotool("mousemove", *points[0], "mousedown", 1)
    for a, b in zip(points, points[1:]):
        for i in range(1, 7):
            app.xdotool("mousemove", a[0] + (b[0] - a[0]) * i // 6, a[1] + (b[1] - a[1]) * i // 6)
            time.sleep(0.02)
    if up:
        app.xdotool("mouseup", 1)
    app.send("sleep 0.1")


def test_open(app, check):
    app.quit()
    _scan(os.path.join(app.photos, "0_scan.tif"))
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    app.send("sleep 0.4")
    _settle(app)
    _off(app)
    check.equal("no correction", _r(app)["count"], 0)
    for d in DUSTS[1:3]:
        check("a white dust on the dark", _bright(app, d) > 60, _bright(app, d))


def test_a_click_and_the_dust_is_gone(app, check):
    dust, other = DUSTS[1], DUSTS[2]
    _click(app, *dust[:2])
    _settle(app)
    check.equal("one", _r(app)["count"], 1)
    check("the pointer still on it", _bright(app, dust) < 25, _bright(app, dust))
    app.capture("un")
    _click(app, *other[:2])
    _settle(app)
    check("the small one too", _bright(app, other) < 25, _bright(app, other))
    check("the first one is let go: nothing in its ring", _bright(app, dust) < 25, _bright(app, dust))
    ring = _whites(app, dust, 14)
    check("but a ring is there", 12 < ring < 90, ring)
    app.capture("deux")
    _off(app)
    for d in (dust, other):
        check.equal("the pointer off the photo: no mark at all", _whites(app, d, 20), 0)
    app.move(*_at(app, 1000, 2450))
    app.send("sleep 0.2")
    check("back on it: the ring too", _whites(app, dust, 14) > 12)
    check.equal("far from the chosen one: a ring as well, no link", _whites(app, (1300, 2540, 0), 5), 0)


def test_at_100(app, check):
    dust = DUSTS[4]
    app.move(*_at(app, *dust[:2]))
    app.key("z")
    _settle(app)
    _click(app, *dust[:2])
    _settle(app)
    check("gone, the pointer on it", _bright(app, dust, 5) < 40, _bright(app, dust, 5))
    app.key("Escape")
    app.send("sleep 0.2")
    check("nothing in its ring", _bright(app, dust, 2) < 40, _bright(app, dust, 2))
    app.capture("cent")
    app.key("z")
    _settle(app)


def test_a_stroke_goes_at_once(app, check):
    _clear(app)
    middle = ((HAIR[0][0] + HAIR[1][0]) / 2 - 12, (HAIR[0][1] + HAIR[1][1]) / 2, 0)
    _paint(app, up=False)
    trail = app.pixels("trait", *_at(app, *middle[:2]), 1, 1)[0]
    check("a white trail, no color", max(trail) - min(trail) < 30 and sum(trail) > 200, trail)
    app.xdotool("mouseup", 1)
    _settle(app)
    check.equal("one", _r(app)["count"], 1)
    hair = (HAIR[1][0], HAIR[1][1], 0)
    check("the hair is gone, not covered", _bright(app, hair) < 25, _bright(app, hair))
    app.capture("trait-fait")


def test_one_set_of_sliders(app, check):
    _clear(app)
    names = ["app-retouche-" + n for n in ("size", "soft", "opacity")]
    places = [app.where(n) for n in names]
    check("three sliders, nothing chosen", all(places), places)
    check("no row", not app.where("app-retouche-other") and not app.where("app-retouche-reset"))
    _click(app, *DUSTS[1][:2])
    _settle(app)
    check.equal("they stay where they are", [app.where(n) for n in names], places)
    check("no card", not app.where("app-retouche-card"))
    check("the row", app.where("app-retouche-other") and app.where("app-retouche-remove"))
    c = _r(app)["corrections"][0]
    x, y, w, h = places[0]
    app.click(x + w * 6 // 10, y + h - 10)
    _settle(app)
    larger = _r(app)["corrections"][0]
    check("Taille changes the chosen one", larger["values"][0] > 1.5 * c["values"][0])
    x, y, w, h = places[2]
    app.click(x + w // 2, y + h - 10)
    _settle(app)
    check("Opacité too", 0.4 < _r(app)["corrections"][0]["values"][2] < 0.6)
    app.key("ctrl+z", "ctrl+z")
    _settle(app)
    check.equal("a step each", _r(app)["corrections"][0]["values"], c["values"])
    kept = _r(app)
    check("the brush keeps the size, not the opacity",
          kept["size"] > 50 and kept["opacity"] == 100, kept)
    app.key("Escape")
    x, y, w, h = places[0]
    app.xdotool("mousemove", x + w // 2, y + h - 10, "click", "--repeat", 2, "--delay", 60, 1)
    app.send("sleep 0.3")
    check("double click: the size of the start", _r(app)["size"] == 30, _r(app)["size"])
    _click(app, *DUSTS[1][:2])
    _settle(app)
    x, y, w, h = app.where("app-retouche-tiles")
    app.click(x + w // 6, y + h // 2)
    _settle(app)
    check("Effacer has no softness", not app.where("app-retouche-soft"))
    app.click(x + w // 2, y + h // 2)
    _settle(app)
    check("Corriger has", app.where("app-retouche-soft"))
    app.key("Escape")
    app.send("sleep 0.1")
    check.equal("let go: the same places", [app.where(n) for n in names], places)


def test_reset(app, check):
    for d in DUSTS[2:4]:
        _click(app, *d[:2])
        _settle(app)
    before = app.state()["history_hash"], _r(app)["count"]
    check.equal("three", before[1], 3)
    app.click_on("app-retouche-reset")
    _settle(app)
    check.equal("none", _r(app)["count"], 0)
    app.key("ctrl+z")
    _settle(app)
    check.equal("one step", (app.state()["history_hash"], _r(app)["count"]), before)


def test_option(app, check):
    before = app.state()["history_hash"]
    app.xdotool("mousemove", *_at(app, *DUSTS[3][:2]), "keydown", "alt", "click", 1, "keyup", "alt")
    _settle(app)
    check.equal("Option-click on one: it goes", _r(app)["count"], 2)
    app.xdotool("mousemove", *_at(app, 1000, 1200), "keydown", "alt", "click", 1, "keyup", "alt")
    _settle(app)
    check.equal("Option-click on nothing: nothing", _r(app)["count"], 2)
    app.key("ctrl+z")
    _settle(app)
    check.equal("undone", app.state()["history_hash"], before)
    a, b = _at(app, 300, 2100), _at(app, 1600, 2800)
    app.xdotool("mousemove", *a, "keydown", "alt", "mousedown", 1)
    for i in range(1, 6):
        app.xdotool("mousemove", a[0] + (b[0] - a[0]) * i // 5, a[1] + (b[1] - a[1]) * i // 5)
    app.send("sleep 0.1")
    app.capture("rectangle")
    app.xdotool("mouseup", 1, "keyup", "alt")
    _settle(app)
    r = _r(app)
    check.equal("Option-drag: those in the rectangle go", r["count"], 1)
    check("not the one out of it", abs(r["corrections"][0]["points"][1] - 700 / HEIGHT) < .01, r)
    app.key("ctrl+z")
    _settle(app)
    check.equal("one step", app.state()["history_hash"], before)


def test_brackets(app, check):
    app.move(*_at(app, 1000, 1200))
    r = _r(app)
    app.key("bracketright", "bracketright")
    s = _r(app)
    check("] larger", s["size"] > r["size"], (r["size"], s["size"]))
    app.key("bracketleft", "bracketleft")
    check.equal("[ smaller", _r(app)["size"], r["size"])
    app.key("braceright")
    check("Maj ] softer", _r(app)["soft"] > r["soft"])
    app.key("braceleft")
    check.equal("Maj [ harder", _r(app)["soft"], r["soft"])
    _click(app, *DUSTS[1][:2])
    _settle(app)
    c = [q for q in _r(app)["corrections"] if q["id"] == _r(app)["chosen"]][0]
    app.key("bracketright")
    app.send("sleep 1")
    _settle(app)
    d = [q for q in _r(app)["corrections"] if q["id"] == c["id"]][0]
    check("on the chosen one: it grows", d["values"][0] > c["values"][0], (c, d))
    app.key("ctrl+z")
    _settle(app)
    # about to paint elsewhere: what is made stays as it is
    hashed = app.state()["history_hash"]
    app.move(*_at(app, 1000, 1200))
    app.xdotool("keydown", "alt", "click", 4, "keyup", "alt")
    app.send("sleep 1")
    _settle(app)
    check.equal("away from it: the brush alone", app.state()["history_hash"], hashed)
    check("larger", _r(app)["size"] > r["size"], (r["size"], _r(app)["size"]))


def test_escape_lets_go_then_leaves_the_photo(app, check):
    _click(app, *DUSTS[1][:2])
    _settle(app)
    check("chosen", _r(app)["chosen"] > 0)
    app.key("Escape")
    check.equal("let go, the tool stays", (_r(app)["chosen"] > 0, bool(app.where("app-retouche-size"))),
                (False, True))
    app.key("Escape")
    check("then the grid", app.wait(lambda s: s["view"] == "grid"))
    app.key("d")
    app.wait(lambda s: s["view"] == "photo")
    app.send("ready")
    check("the tool is still open", app.state()["tools"]["retouche"]["shown"])
    _clear(app)


def test_the_next_one_is_made_like_the_last(app, check):
    _click(app, *DUSTS[1][:2])
    _settle(app)
    before = _r(app)["size"]
    for _ in range(3):
        app.key("bracketright")
    _settle(app)
    size = _r(app)["size"]
    check("the chosen one is larger", size > before, (before, size))
    app.key("Escape")
    check.equal("so is the brush", _r(app)["size"], size)
    for _ in range(3):
        app.key("bracketleft")
    _clear(app)


SHAPE = "<iiiififfffi"


def _params(text, change):
    found = re.findall(r'operation="retouch".*?params="([^"]+)"', text, re.S)
    raw = zlib.decompress(base64.b64decode(found[-1][4:])) if found[-1].startswith("gz") \
        else bytes.fromhex(found[-1])
    raw = bytearray(raw)
    change(raw)
    packed = zlib.compress(bytes(raw))
    new = "gz%02d" % min(99, len(raw) // len(packed) + 1) + base64.b64encode(packed).decode()
    return text.replace(found[-1], new)


def test_shapes_of_the_wavelets_are_not_ours(app, check):
    """the photo of the user: 15 scales, shapes left on the residual and on scale
    8. They hardly correct anything, and must not be in the way"""
    for d in DUSTS[1:4]:
        _click(app, *d[:2])
        _settle(app)
    app.key("g")
    app.send("ready")
    app.send("sleep 0.8")
    app.quit()
    path = os.path.join(app.photos, "0_scan.tif.xmp")
    size = struct.calcsize(SHAPE)

    def scales(raw):
        for i, scale in enumerate((16, 8, 15)):
            struct.pack_into("<i", raw, i * size + 4, scale)
        # num_scales, curr_scale, merge_from_scale
        struct.pack_into("<iii", raw, 300 * size + 4, 15, 16, 0)
    with open(path) as f:
        text = _params(f.read(), scales)
    text = re.sub(r'\s*darktable:history_(basic|current|auto)_hash="[^"]*"', "", text)
    with open(path, "w") as f:
        f.write(text)
    for library in glob.glob(os.path.join(app.home, ".config", "darktable", "library.db*")):
        os.unlink(library)
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    _settle(app)
    r = _r(app)
    check.equal("none of ours", (r["count"], r.get("elsewhere")), (0, 3))
    said = app.send("text app-retouche-elsewhere")
    check("said in the panel", "3 retouches faites dans darktable" in said, said)
    app.move(*_at(app, 1000, 1200))
    app.send("sleep 0.2")
    check("the dust is still there", _bright(app, DUSTS[2]) > 60)
    before = app.state()["history_hash"]
    for i, d in enumerate(DUSTS[1:4]):
        _click(app, *d[:2])
        _settle(app)
        check.equal("a click makes a new one", _r(app)["count"], i + 1)
        check("that works", _bright(app, d) < 25, _bright(app, d))
    app.capture("ondelettes")
    app.click_on("app-retouche-reset")
    _settle(app)
    r = _r(app)
    check.equal("Tout réinitialiser leaves those of darktable", (r["count"], r["elsewhere"]), (0, 3))
    app.key("ctrl+z", "ctrl+z", "ctrl+z", "ctrl+z")
    _settle(app)
    check.equal("as it was", app.state()["history_hash"], before)
    app.click_on("app-retouche-elsewhere-remove")
    _settle(app)
    r = _r(app)
    check.equal("Supprimer", (r["count"], r["elsewhere"]), (0, 0))
    check("the line is gone", not app.where("app-retouche-elsewhere"))
    app.key("ctrl+z")
    _settle(app)
    check.equal("one step", app.state()["history_hash"], before)


def test_off_is_off_with_15_scales(app, check):
    """and the same pixels in darktable 5.8.0, given by DARKTABLE_580_CLI"""
    _click(app, *DUSTS[1][:2])
    _settle(app)
    _click(app, *DUSTS[2][:2])
    _settle(app)
    first = _r(app)["corrections"][0]
    app.send("retouche disable %d" % first["id"])
    _settle(app)
    r = _r(app)
    check.equal("still ours, off", (r["count"], r["corrections"][0]["disabled"]), (2, True))
    app.move(*_at(app, 1000, 1200))
    app.send("sleep 0.2")
    check("the dust is back", _bright(app, DUSTS[1], 0) > 60 or _whites(app, DUSTS[1], 3) > 10)
    app.key("g")
    app.send("ready")
    app.send("sleep 0.8")
    photo = os.path.join(app.photos, "0_scan.tif")
    images = [app.export(photo, photo + ".xmp", "ici")]
    cli = os.environ.get("DARKTABLE_580_CLI")
    if cli:
        mine, app.darktable = app.darktable, cli[:-len("-cli")]
        images.append(app.export(photo, photo + ".xmp", "la"))
        app.darktable = mine
        check.equal("the same pixels in darktable 5.8.0", images[0] == images[1], True)
    w, _, pixels = images[0]

    def light(d):
        at = 3 * (round(d[1] * w / WIDTH) * w + round(d[0] * w / WIDTH))
        return sum(pixels[at:at + 3])
    check("exported: one dust stays, the other is gone", light(DUSTS[1]) > 400 > 200 > light(DUSTS[2]),
          (light(DUSTS[1]), light(DUSTS[2])))
    app.key("d")
    app.send("ready")


def test_a_small_brush_is_seen(app, check):
    """on a scan seen whole it is smaller than a dust may be: without its circle
    nothing tells why a part of the dust stays"""
    if not app.where("app-retouche-size"):
        app.key("t")
    _settle(app)
    _clear(app)
    app.move(*_at(app, 1000, 2450))
    app.send("sleep 0.2")
    check("its circle", _whites(app, (1000, 2450, 0), 28) > 8, _whites(app, (1000, 2450, 0), 28))
    check.equal("empty", _whites(app, (1000, 2450, 0), 3), 0)
