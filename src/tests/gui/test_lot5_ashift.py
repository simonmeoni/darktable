"""Lot 5: Recadrer keeps what darktable's perspective module already does."""

import base64
import os
import re
import shutil
import struct
import sys
import zlib

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_lot5_contraste import set_in_darktable  # noqa: E402
from test_lot5_recadrer import _black, _export, _state  # noqa: E402

APP = {"pictures": 0, "height": 1000}

NAMES = ("rotation", "lensshift_v", "lensshift_h", "shear", "f_length", "crop_factor", "orthocorr",
         "aspect", "mode", "cropmode", "cl", "cr", "ct", "cb")
OFF, LARGEST, ORIGINAL = 0, 1, 2


def _set(app, **values):
    p = dict(zip(NAMES, (1.14, 0.087, -0.111, 0.06, 35, 1.6, 100, 1, 0, LARGEST,
                         0.07, 0.93, 0.07, 0.93)))
    p.update(values)
    params = struct.pack("<8f2i4f200fi8f", *(p[n] for n in NAMES), *[0] * 209)
    set_in_darktable(app, {"ashift": (5, params)})
    app.send("tool recadrer")
    app.send("ready")


def _params(app):
    """of the last step of ashift in the sidecar, None when it is off"""
    app.send("reglages-save")
    with open(os.path.join(app.photos, "a_raw.cr2.xmp")) as f:
        steps = [dict(re.findall(r'darktable:(\w+)="([^"]*)"', step))
                 for step in re.findall(r"<rdf:li\b[^>]*darktable:operation=[^>]*>", f.read())]
    last = [step for step in steps if step["operation"] == "ashift"][-1]
    if last["enabled"] == "0":
        return None
    text = last["params"]
    data = zlib.decompress(base64.b64decode(text[4:])) if text[:2] == "gz" else bytes.fromhex(text)
    return dict(zip(NAMES, struct.unpack("<8f2i4f", data[:56])))


def _type(app, name, value):
    x, y, width, _ = app.where("app-recadrer-" + name)
    app.click(x + width - 14, y + 10)
    app.send("sleep 0.3")
    app.key("ctrl+a")
    app.xdotool("type", "--", str(value))
    app.key("Return")
    app.send("sleep 0.7")
    app.send("ready")


def _kept(app, check, changed, before):
    now = _params(app)
    # the box follows, the rest is not ours
    for name in NAMES[:-4]:
        if name != changed:
            check.equal("  %s is kept" % name, now[name], before[name])
    return now


def test_one_slider_changes_one_thing(app, check):
    app.send("show photo")
    app.send("ready")
    _set(app)
    before = _params(app)
    photo = _export(app, "avant")
    state = _state(app)
    check("it is said", state["elsewhere"])
    _type(app, "verticale", 20)
    now = _kept(app, check, "lensshift_v", before)
    check("vertical moved", abs(now["lensshift_v"] + 0.12) < 1e-6, now["lensshift_v"])
    check("no black corner", _black(_export(app, "vertical")) > 40)
    check("still said", _state(app)["elsewhere"])
    app.key("ctrl+z")
    app.send("ready")
    check("one undo: as it was", _params(app) == before
          and np.array_equal(_export(app, "annule"), photo))
    _type(app, "redresser", 5)
    now = _kept(app, check, "rotation", before)
    check("the angle moved", abs(now["rotation"] + 5) < 1e-6, now["rotation"])
    check("no black corner", _black(_export(app, "angle")) > 40)


def test_the_lens_model(app, check):
    _set(app, mode=1, orthocorr=60, aspect=1.2, cropmode=ORIGINAL)
    before = _params(app)
    _type(app, "horizontale", -40)
    _kept(app, check, "lensshift_h", before)
    photo = _export(app, "modele")
    check("no black corner", _black(photo) > 40, _black(photo))


def test_without_cut(app, check):
    _set(app, cropmode=OFF, cl=0, cr=1, ct=0, cb=1)
    before = _params(app)
    _type(app, "verticale", 20)
    now = _kept(app, check, "lensshift_v", before)
    check.equal("the whole photo stays", [now[n] for n in NAMES[-4:]], [0, 1, 0, 1])


def test_a_square_stays_square(app, check):
    # the biggest box changes its proportions with the angle
    _set(app)
    app.click_on("app-recadrer-format-3")
    app.send("sleep 0.7")
    app.send("ready")
    check.equal("the format", _state(app)["format"], 3)
    _type(app, "redresser", 9)
    height, width, _ = _export(app, "carre").shape
    check("still a square", abs(width / height - 1) < 0.01, (width, height))
    check.equal("the format stays", _state(app)["format"], 3)


def test_the_frame_comes_back(app, check):
    # an angle that the slider can give again
    _set(app, rotation=-2)
    # and the box that goes with it, not the one of the test
    _type(app, "redresser", 3)
    _type(app, "redresser", 2)
    app.click_on("app-recadrer-format-3")
    app.send("sleep 0.7")
    app.send("ready")
    # a frame that is not the biggest one, held at its corner
    x, y, width, height = app.state()["shown"]
    f = _state(app)
    corner = [round(x + (f["x"] + f["w"]) * width), round(y + (f["y"] + f["h"]) * height)]
    app.drag(*corner, corner[0] - 60, corner[1] - 60, steps=8)
    app.send("sleep 0.7")

    def frame():
        state = _state(app)
        return [state[k] for k in "xywh"]

    chosen = frame()
    check("a smaller frame", chosen[2] < f["w"] - 0.02, (chosen, f["w"]))
    for angle in (9, -12, 2):
        _type(app, "redresser", angle)
        photo = _export(app, "va").shape
        check("still a square", abs(photo[1] / photo[0] - 1) < 0.01, photo)
    check("the same frame again", np.allclose(frame(), chosen, atol=1e-5), (chosen, frame()))
    x, y, width, height = app.where("app-recadrer-redresser")
    y += height - 10
    at = [round(x + 7 + (v + 15) / 30 * (width - 14)) for v in (2, 12)]
    app.xdotool("mousemove", at[0], y, "mousedown", 1)
    for turn in range(3):
        for i in (*range(0, 21), *range(20, -1, -1)):
            app.xdotool("mousemove", at[0] + (at[1] - at[0]) * i // 20, y)
            app.send("sleep 0.02")
    app.xdotool("mouseup", 1)
    app.send("sleep 0.7")
    app.send("ready")
    check("and under one hand", np.allclose(frame(), chosen, atol=1e-5), (chosen, frame()))


def test_the_next_photo_with_the_tool_open(app, check):
    # its size is asked before its first computation
    app.quit()
    shutil.copy(os.path.join(app.photos, "a_raw.cr2"), os.path.join(app.photos, "b_raw.cr2"))
    app.start()
    app.send("show photo")
    app.send("ready")
    for key in ("Right", "Left"):
        app.key(key)
        app.send("sleep 0.8")
        app.send("ready")
    for name, values in (("off", {"cropmode": OFF, "cl": 0, "cr": 1, "ct": 0, "cb": 1}),
                         ("largest", {}),
                         ("lens", {"mode": 1, "orthocorr": 60, "aspect": 1.3}),
                         ("original", {"mode": 1, "aspect": 0.8, "cropmode": ORIGINAL})):
        _set(app, **values)
        for key in ("Right", "Left"):
            app.key(key)
            app.send("sleep 0.8")
            app.send("ready")
        app.click_on("app-recadrer-format-3")
        app.send("sleep 0.7")
        app.send("ready")
        height, width, _ = _export(app, "suivante").shape
        check("%s: 1:1 is a square" % name, abs(width / height - 1) < 0.01, (width, height))


def test_all_at_zero(app, check):
    _set(app)
    app.click_on("app-recadrer-zero")
    app.send("sleep 0.7")
    app.send("ready")
    check("the module is off", _params(app) is None)
    check("and nothing is said", not _state(app)["elsewhere"])
