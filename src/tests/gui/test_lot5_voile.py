"""Lot 5: dehaze, whose full image waits for a measure made by the preview."""

import os
import sys
import time

import cv2
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_lot5_reglages import _rail, _state  # noqa: E402

APP = {"pictures": 0}


def _shown(app, name):
    x, y, width, height = app.state()["shown"]
    return cv2.imread(app.capture(name))[y:y + height, x:x + width].astype(int)


def _drags(app, check, name):
    for start, end in ((0.5, 0.7), (0.5, 0.3)):
        for key in ("exp", "tmp", "sat"):
            app.drag(*_rail(app, key, start), *_rail(app, key, end), steps=8)
            app.send("sleep 0.7")
            begin = time.time()
            late = app.send("ready")
            check("%s, %s: the photo is there" % (name, key),
                  not late and time.time() - begin < 15, (late, time.time() - begin))
            check("  and nothing is said", app.send("log") == "", app.send("log"))


def test_the_photo_comes(app, check):
    app.send("show photo")
    app.send("tool reglages")
    app.send("ready")
    _drags(app, check, "without")
    app.send("reglages-set haz 40")
    app.send("ready")
    app.send("sleep 1")
    _drags(app, check, "with dehaze")


def test_the_last_photo_is_the_right_one(app, check):
    for turn in range(4):
        # another photo than the one of the last turn, undone in the middle or not
        app.send("reglages-set tmp %g exp %g" % (_state(app)["camera"], 0.6 * (turn % 2)))
        app.send("ready")
        app.send("sleep 0.7")
        x, y = _rail(app, "exp", 0.5)
        end = _rail(app, "exp", 0.65)[0]
        app.xdotool("mousemove", x, y, "mousedown", 1)
        for i in range(1, 26):
            app.xdotool("mousemove", x + (end - x) * i // 25, y)
            time.sleep(0.005)
        if turn > 1:
            app.key("ctrl+z")
        app.xdotool("mouseup", 1)
        app.send("ready")
        first = _shown(app, "fin")
        app.send("sleep 3")
        app.send("ready")
        later = _shown(app, "apres")
        check("the same photo 3 s later", np.abs(first - later).max() <= 1,
              (first.mean(), later.mean()))
