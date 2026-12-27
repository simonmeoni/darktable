"""Lot 5: every slider changes the exported photo, in the right direction.

Each one is moved in the app, one at a time, and the photo is exported by
darktable-cli from the file written beside it.
"""

import os
import shutil

import cv2
import numpy as np

APP = {"pictures": 1}


def _export(app, name):
    app.send("reglages-save")
    xmp = os.path.join(app.home, name + ".xmp")
    shutil.copy(os.path.join(app.photos, "a_raw.cr2.xmp"), xmp)
    # darktable-cli never writes over a file
    if os.path.exists(os.path.join(app.home, name + ".ppm")):
        os.unlink(os.path.join(app.home, name + ".ppm"))
    width, height, pixels = app.export(os.path.join(app.photos, "a_raw.cr2"), xmp, name)
    return np.frombuffer(pixels, np.uint8).reshape(height, width, 3).astype(np.float32) / 255


def _light(image):
    return image @ np.array([0.2126, 0.7152, 0.0722], np.float32)


def _saturation(image):
    return image.max(2) - image.min(2)


def _band(low, high):
    """the light where the untouched photo is between two shares of its pixels"""
    def measure(image, base):
        light = _light(base)
        a, b = np.quantile(light, [low, high])
        return _light(image)[(light >= a) & (light <= b)].mean()
    return measure


def _contrast(image, base):
    return _band(0.4, 0.6)(image, base) - _band(0.05, 0.2)(image, base)


def _opponent(weights):
    def measure(image, base):
        return (image @ np.array(weights, np.float32)).mean()
    return measure


def _hue_mask(base, hue, width=16):
    hsv = cv2.cvtColor(base, cv2.COLOR_RGB2HSV)
    apart = np.abs((hsv[:, :, 0] - hue + 180) % 360 - 180)
    return (apart < width) & (hsv[:, :, 1] > 0.45) & (hsv[:, :, 2] > 0.25)


# where darktable's color equalizer has its colors, seen in the exported photo
HUES = [0, 30, 50, 115, 185, 212, 265, 328]


def _mix_hue(k):
    def measure(image, base):
        hsv = cv2.cvtColor(image, cv2.COLOR_RGB2HSV)
        found = hsv[:, :, 0][_hue_mask(base, HUES[k])]
        return ((found - HUES[k] + 180) % 360 - 180).mean()
    return measure


def _mix_saturation(k):
    return lambda image, base: _saturation(image)[_hue_mask(base, HUES[k])].mean()


def _mix_light(k):
    return lambda image, base: _light(image)[_hue_mask(base, HUES[k])].mean()


def _grade(low, high):
    """how blue that part of the light is"""
    def measure(image, base):
        light = _light(base)
        a, b = np.quantile(light, [low, high])
        return (image @ np.array([-0.5, -0.5, 1], np.float32))[(light >= a) & (light <= b)].mean()
    return measure


def _details(size):
    def measure(image, base):
        light = _light(image)
        return (cv2.GaussianBlur(light, (0, 0), size / 3) - cv2.GaussianBlur(light, (0, 0), size)).std()
    return measure


def _noise(image, base):
    """on the plain wall at the top left"""
    light = _light(image)[20:80, 20:60]
    return (light - cv2.GaussianBlur(light, (0, 0), 2)).std()


def _corners(image, base):
    light, was = _light(image), _light(base)
    h, w = light.shape
    corner = np.s_[:h // 10, :w // 10]
    middle = np.s_[h * 4 // 10:h * 6 // 10, w * 4 // 10:w * 6 // 10]
    return light[corner].mean() / was[corner].mean() - light[middle].mean() / was[middle].mean()


# key, what is measured, how much is a real change, other settings needed
SLIDERS = [
    ("exp", _band(0, 1), 0.1, ""),
    ("con", _contrast, 0.01, ""),
    ("hl", _band(0.8, 0.95), 0.02, ""),
    ("sh", _band(0.1, 0.3), 0.02, ""),
    ("wh", _band(0.95, 1), 0.01, ""),
    ("bl", _band(0, 0.05), 0.004, ""),
    ("tmp", _opponent([1, 0, -1]), 0.03, ""),
    ("tin", _opponent([0.5, -1, 0.5]), 0.03, ""),
    ("vib", lambda i, b: _saturation(i).mean(), 0.01, ""),
    ("sat", lambda i, b: _saturation(i).mean(), 0.03, ""),
] + [("h%d" % k, _mix_hue(k), 1.0, "") for k in range(8)
] + [("s%d" % k, _mix_saturation(k), 0.01, "") for k in range(8)
] + [("l%d" % k, _mix_light(k), 0.01, "") for k in range(8)
] + [
    ("gs0", _grade(0, 0.2), 0.01, "gh0 240"),
    ("gs1", _grade(0.4, 0.6), 0.01, "gh1 240"),
    ("gs2", _grade(0.8, 1), 0.01, "gh2 240"),
    ("tex", _details(1.5), 0.0005, ""),
    ("cla", _details(12), 0.001, ""),
    ("haz", lambda i, b: -_band(0, 0.3)(i, b), 0.01, ""),
    ("vig", _corners, 0.05, ""),
    ("gra", _noise, 0.002, ""),
    ("net", _details(1.2), 0.001, ""),
    ("bru", lambda i, b: -_noise(i, b), 0.0005, ""),
]


def test_every_slider(app, check):
    app.send("show photo")
    app.send("tool reglages")
    app.send("ready")
    base = _export(app, "base")
    camera = app.state()["tools"]["reglages"]["reglages"]["camera"]

    only = os.environ.get("APP_SLIDERS", "").split()
    for key, measure, least, others in SLIDERS:
        if only and key not in only:
            continue
        left_end = not key.startswith("gs") and key not in ("gra", "net", "bru")
        low, high = {"exp": (-1.5, 1.5), "tmp": (3500, 8000), "net": (0, 150)}.get(key, (-80, 80))
        app.send("reglages-set %s %s %s" % (key, high, others))
        right = measure(_export(app, "right"), base)
        middle = measure(base, base)
        values = [middle, right]
        if left_end:
            app.send("reglages-set %s %s" % (key, low))
            values.insert(0, measure(_export(app, "left"), base))
        app.send("reglages-set %s %s %s" % (key, camera if key == "tmp" else 0,
                                            others.replace("240", "0")))
        steps = [b - a for a, b in zip(values, values[1:])]
        check("%-3s %s" % (key, " < ".join("%.4f" % v for v in values)),
              all(step > least for step in steps), "steps under %s" % least)

    # all of them back at zero: the photo is the untouched one, to the last bit
    check("everything back at zero is the untouched photo",
          np.array_equal(_export(app, "zero"), base))


def test_grading_hue(app, check):
    base = _export(app, "base")
    app.send("reglages-set gs1 80 gh1 0")
    red = _export(app, "red")
    app.send("reglages-set gh1 120")
    green = _export(app, "green")
    app.send("reglages-set gs1 0 gh1 0")
    check("hue 0 is red", (red - base).mean((0, 1)).argmax() == 0, (red - base).mean((0, 1)))
    check("hue 120 is green", (green - base).mean((0, 1)).argmax() == 1,
          (green - base).mean((0, 1)))


def test_optics(app, check):
    # the test photo was taken with a lens that darktable knows
    values = app.state()["tools"]["reglages"]["reglages"]["values"]
    check("a raw file starts with both", values["len"] == 1 and values["fra"] == 1, values)
    start = _export(app, "start")
    app.send("reglages-set len 0 fra 0")
    base = _export(app, "base")
    app.send("reglages-set len 1 fra 0")
    shape = _export(app, "shape")
    app.send("reglages-set len 0 fra 1")
    fringes = _export(app, "fringes")
    app.send("reglages-set fra 0")
    check("the lens is corrected", np.abs(shape - base).mean() > 0.002, np.abs(shape - base).mean())
    check("the fringes are removed", np.abs(fringes - base).mean() > 0.0002,
          np.abs(fringes - base).mean())
    check("both off: nothing of them is left", np.array_equal(_export(app, "zero"), base))
    app.send("reglages-set len 1 fra 1")
    check("both on: the photo of the start", np.array_equal(_export(app, "again"), start))


def test_profiles(app, check):
    base = _export(app, "base")
    found = {}
    for i, name in enumerate(("neutre", "eclatant", "portrait", "film doux")):
        app.send("reglages-set prof %d" % i)
        image = _export(app, "profile")
        found[name] = (_contrast(image, base), _saturation(image).mean())
    app.send("reglages-set prof 1 nb 1")
    gray = _export(app, "gray")
    app.send("reglages-set nb 0")
    back = _saturation(_export(app, "back")).mean()
    app.send("reglages-set prof 0")
    check("Éclatant has more of both", all(a > b for a, b in zip(found["eclatant"], found["neutre"])),
          found)
    check("Film doux has less of both", all(a < b for a, b in zip(found["film doux"], found["neutre"])),
          found)
    check("Portrait: softer, a little more color", found["portrait"][0] < found["neutre"][0]
          and found["portrait"][1] > found["neutre"][1], found)
    check("N&B has no color at all", _saturation(gray).max() < 0.02, _saturation(gray).max())
    check("and gives it back", abs(back - found["eclatant"][1]) < 1e-6, back)
