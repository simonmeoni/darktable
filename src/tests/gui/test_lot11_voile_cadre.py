"""lot 11, dehaze and what comes after it: a crop, a straightening, the
perspective or a turned photo change the area it measures. What the screen has
measured before must not stay, and an export must be the one of darktable-cli."""

import glob
import os
import shutil
import subprocess

import cv2
import numpy as np

from test_lot8_albums import album, cell, new
from test_lot8_export import done, exports

APP = {"pictures": 0, "height": 1000}


def _scene(path, width=1800, height=1200):
    """ground in a haze that grows with the height, under a white sky"""
    seed = np.random.default_rng(4)
    noise = np.zeros((height, width, 3), np.float32)
    for k in (6, 24, 90):
        small = seed.random((height // k + 2, width // k + 2, 3)).astype(np.float32)
        noise += cv2.resize(small, (width, height), interpolation=cv2.INTER_CUBIC) / 3
    down = np.linspace(0, 1, height)[:, None, None]
    ground = noise * np.array([0.25, 0.45, 0.4]) + 0.03
    clear = np.where(down < 0.4, 0.05, np.exp(-1.6 * (1 - down)))
    light = np.array([0.97, 0.93, 0.9])
    image = ground * clear + light * (1 - clear)
    image = np.where(down < 0.4, light - 0.02 * noise, image)
    cv2.imwrite(path, (np.clip(image, 0, 1) * 255).astype(np.uint8))


def _still(app):
    app.send("ready")
    last, same = None, 0
    for _ in range(50):
        app.send("sleep 0.2")
        shown = app.state()["shown"]
        same, last = same + 1 if shown == last else 0, shown
        if same == 4:
            return


def _type(app, name, value):
    x, y, width, _ = app.where("app-recadrer-" + name)
    app.click(x + width - 14, y + 10)
    app.send("sleep 0.3")
    app.key("ctrl+a")
    app.xdotool("type", "--", str(value))
    app.key("Return")
    app.send("sleep 0.7")


def _crop(app):
    x, y, width, height = app.state()["shown"]
    app.drag(x, y, round(x + 0.05 * width), round(y + 0.55 * height), steps=12)


STEPS = [("crop", _crop),
         ("angle", lambda app: _type(app, "redresser", 6)),
         ("perspective", lambda app: _type(app, "verticale", 20)),
         ("turned", lambda app: app.click_on("app-recadrer-tourner")),
         ("mirrored", lambda app: app.click_on("app-recadrer-retourner"))]


def _screen(app, name):
    app.send("tool reglages")
    _still(app)
    image = cv2.imread(app.capture(name))
    x, y, width, height = app.state()["shown"]
    top, left = max(y, 60), max(x, 60)
    return image[top:min(y + height, 700), left:min(x + width, 1100)].astype(int)


def _apart(a, b):
    """from the corner of the photo: its frame may be placed a pixel further.
    Its edge is mixed with the background"""
    height, width = min(a.shape[0], b.shape[0]), min(a.shape[1], b.shape[1])
    if max(abs(a.shape[0] - b.shape[0]), abs(a.shape[1] - b.shape[1])) > 1:
        return 999
    return int(abs(a[3:height - 3, 3:width - 3] - b[3:height - 3, 3:width - 3]).max())


def _exported(app, name):
    app.send("export album %d 2" % app.album["id"])
    done(app)
    found = glob.glob(exports(app) + "/Voile/%s*.tif" % name)
    return cv2.imread(max(found, key=os.path.getmtime), cv2.IMREAD_UNCHANGED)


def _truth(app, name, file):
    app.send("reglages-save")
    out = os.path.join(app.home, name)
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    shutil.copy(os.path.join(app.photos, file + ".xmp"), out + "/a.xmp")
    subprocess.run([app.darktable + "-cli", os.path.join(app.photos, file), out + "/a.xmp",
                    # kind 2 of the app: for the archives
                    out + "/a.tif", "--icc-type", "PROPHOTO_RGB", "--core", "--disable-opencl", "--library", ":memory:",
                    "--conf", "plugins/imageio/format/tiff/bpp=16",
                    "--configdir", app.home + "/cli", "--cachedir", app.home + "/cli"],
                   env=app.env, check=True, capture_output=True)
    return cv2.imread(out + "/a.tif", cv2.IMREAD_UNCHANGED)


def _find(app, file):
    for way in ("run suivante", "run precedente"):
        if app.state()["title"] != file:
            app.send(way)
            app.send("ready")


def _photo(app, check, file):
    app.send("show photo")
    app.send("ready")
    _find(app, file)
    check.equal("the photo", app.state()["title"], file)
    app.send("tool reglages")
    app.send("sleep 0.3")
    app.send("reglages-set haz 60")
    _still(app)
    for name, step in STEPS:
        app.send("tool recadrer")
        _still(app)
        step(app)
        warm = _screen(app, "%s-%s" % (file[:2], name))
        truth = _truth(app, name, file).astype(int)
        found = _exported(app, file[:2]).astype(int)
        off = _apart(found, truth) / 257
        check("%s, %s: the export is the one of darktable-cli" % (file, name), off < 1.5,
              (off, found.shape, truth.shape))
        if name in ("crop", "mirrored"):
            app.quit()
            app.start()
            app.send("show photo")
            app.send("ready")
            _find(app, file)
            cold = _screen(app, "%s-%s-relance" % (file[:2], name))
            check("%s, %s: the screen is the one of a new start" % (file, name),
                  _apart(warm, cold) <= 2, (_apart(warm, cold), warm.shape, cold.shape))


def test_png(app, check):
    app.quit()
    _scene(app.photos + "/s1.png")
    app.start()
    app.send("show grid")
    app.send("sleep 1")
    app.click(*cell(app, 0))
    app.key("ctrl+a")
    app.album = album(new(app, "Voile"), "Voile")
    _photo(app, check, "s1.png")


def test_raw(app, check):
    _photo(app, check, "a_raw.cr2")
