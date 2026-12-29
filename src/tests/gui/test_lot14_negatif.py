"""the section "Négatif" opens by itself on a scan that looks like one."""

import os

import numpy as np

import negatifs

APP = {"pictures": 1, "raw": True}
NAMES = ("0_couleur.tif", "1_photo.tif", "2_couleur.tif", "3_tirage.tif")


def _neg(app):
    app.send("ready")
    return app.state()["tools"]["reglages"]["reglages"]["negatif"]


def _open(app):
    app.send("sleep 1")
    return _neg(app)["open"]


def test_open(app, check):
    app.quit()
    save = lambda name, picture: negatifs.save(os.path.join(app.photos, name), picture)
    save(NAMES[0], negatifs.srgb(negatifs.negative(negatifs.scene())[0]))
    save(NAMES[1], negatifs.srgb(negatifs.scene()))
    save(NAMES[2], negatifs.srgb(negatifs.negative(negatifs.scene(2), holder=None)[0]))
    # the paper around a print is as light and even as the edge of a film
    save(NAMES[3], np.pad(negatifs.srgb(negatifs.scene(3)), ((45, 45), (45, 45), (0, 0)),
                          constant_values=250 / 255))
    app.start()
    app.send("show photo")
    app.send("tool reglages")
    before = app.state()["history_hash"]
    check("a color negative: open", _open(app))
    app.capture("ouvert")
    n = _neg(app)
    check("nothing is converted", not n["converted"], n)
    check.equal("nor set", app.state()["history_hash"], before)
    for name, wanted in (("a photo", False), ("a negative without a holder", True),
                         ("a print with its border", False)):
        app.key("Right")
        check.equal("%s: open or not" % name, _open(app), wanted)
    app.key("Left")
    app.send("sleep 0.1")
    check("known already", _neg(app)["open"])
    x, y, width, height = app.where("app-reglages-negatif")
    app.click(x + 60, y + 20)
    check("folded by hand: it stays so", not _open(app))


def test_raw(app, check):
    for _ in range(2):
        app.key("Right")
        app.send("ready")
    check("a raw: folded", not _open(app))
