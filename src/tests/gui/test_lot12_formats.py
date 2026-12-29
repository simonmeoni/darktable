"""Lot 12: a negative in every kind of file a scanner gives, and a raw."""

import os

import negatifs
from test_lot10_coller import rows
from test_lot12_negatif import _all, _neg, _settle, _undo

APP = {"pictures": 0}
ALPHA = ("-alpha", "set", "-type", "TrueColorAlpha")
# file, as written: linear or not, color, depth, options of convert
FILES = (
    ("b_8.tif", False, True, 8, ()),
    ("c_16.tif", False, True, 16, ()),
    ("d_32.tif", True, True, 32, ()),
    ("e_lineaire.tif", True, True, 16, ()),
    ("f_gris8.tif", False, False, 8, ("-colorspace", "Gray", "-type", "Grayscale")),
    ("g_gris16.tif", False, False, 16, ("-colorspace", "Gray", "-type", "Grayscale")),
    ("h_alpha.tif", False, True, 16, ALPHA),
    ("i_photo.jpg", False, True, 8, ("-quality", "92")),
)
# in the frame of the photo
PLACES = {"card": (460, 460), "white": (650, 450), "red": (140, 440), "blue": (790, 440),
          "dark": (270, 470)}


def _seen(app, name):
    """the colors of the places above, of what is on screen"""
    app.send("ready")
    x, y, width, height = [int(v) for v in app.state()["shown"]]
    pixels = app.pixels(name, x, y, width, height)
    found = {}
    for key, (px, py) in PLACES.items():
        i = round((px + 64) / (negatifs.WIDTH + 128) * width)
        j = round((py + 64) / (negatifs.HEIGHT + 128) * height)
        near = [pixels[(j + b) * width + i + a] for a in range(-6, 7) for b in range(-6, 7)]
        found[key] = [round(sum(p[c] for p in near) / len(near)) for c in range(3)]
    return found


def _last(app, name, op):
    """is that module on, in the library?"""
    found = rows(app, "select h.enabled from history h join images i on i.id = h.imgid where"
                 " i.filename = ? and h.operation = ? and h.num < i.history_end"
                 " order by h.num desc limit 1", name, op)
    return found[0][0] if found else None


def test_files(app, check):
    app.quit()
    scan = negatifs.negative(negatifs.scene())[0]
    gray = negatifs.negative(negatifs.scene(), color=False)[0]
    for name, linear, color, depth, options in FILES:
        picture = scan if color else gray
        negatifs.save(os.path.join(app.photos, name), picture if linear else negatifs.srgb(picture),
                      depth, options)
    negatifs.save(os.path.join(app.photos, "j_positif.tif"), negatifs.srgb(negatifs.scene()))
    app.start()
    app.send("show photo")
    app.send("tool reglages")
    app.send("ready")
    for name, linear, color, depth, options in FILES:
        app.key("Right")
        n = _neg(app)
        check("%s: not converted" % name, not n["converted"], n)
        app.send("negatif-convertir")
        n = _settle(app, lambda n: n["converted"])
        check("%s: the film" % name, n["converted"] and n["color"] == color and not n["elsewhere"], n)
        seen = _seen(app, name.split(".")[0])
        card, white, dark = seen["card"], seen["white"], seen["dark"]
        # nothing in the file says that it is linear: darktable takes it for sRGB,
        # and the middle comes out lighter
        lost = linear and depth == 16
        check("%s: from black to white" % name, max(dark) < card[1] - 25
              and card[1] < white[1] - (25 if lost else 35)
              and 75 < card[1] < (200 if lost else 170) and white[1] < 254, seen)
        check("%s: a gray card" % name, max(card) - min(card) < 22, seen)
        if color:
            red, blue = seen["red"], seen["blue"]
            check("%s: red and blue" % name, red[0] > red[1] + 40 and blue[2] > blue[0] + 40, seen)


def test_positive(app, check):
    app.key("Right")
    app.send("ready")
    app.send("negatif-convertir")
    n = _settle(app, lambda n: n["converted"])
    check("a photo that is no negative is told", "ne ressemble pas" in n["doubt"], n)
    app.capture("positif")


def test_raw(app, check):
    app.key("Home")
    for _ in range(10):
        app.key("Left")
    app.send("ready")
    before = _all(app)
    check("a raw", before["values"]["len"] == 1, before["values"])
    app.send("negatif-convertir")
    n = _settle(app, lambda n: n["converted"])
    after = _all(app)
    check("converted", n["converted"], n)
    check("its temperature is that of a positive", after["values"]["tmp"] == after["camera"]
          and after["values"]["tin"] == 0, after["values"])
    app.capture("raw")
    app.send("reglages-save")
    app.send("sleep 0.5")
    check.equal("the tone mapper of darktable is off", _last(app, "a_raw.cr2", "sigmoid"), 0)
    app.send("reglages-set tmp 8000 exp 0.5")
    app.capture("raw-regle")
    app.key("ctrl+z")
    app.send("ready")
    _undo(app)
    app.key("ctrl+shift+z")
    app.click_on("app-negatif-revenir")
    app.send("ready")
    app.send("reglages-save")
    app.send("sleep 0.5")
    check.equal("and on again", _last(app, "a_raw.cr2", "sigmoid"), 1)
    check.equal("reverted: the same settings", _all(app)["values"], before["values"])
