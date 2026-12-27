"""Lot 5: a contrast changed in one of darktable's tone mappers is said."""

import glob
import os
import sqlite3
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_lot5_reglages import _state  # noqa: E402

DAYLIGHT = 2  # dt_illuminant_t

APP = {"pictures": 0}

# the place of the contrast in the parameters, in floats, and its default
MAPPERS = {"sigmoid": (0, 1.5), "filmicrgb": (14, 1.0), "agx": (10, 3.0)}


def set_in_darktable(app, modules, instead=()):
    """the photo as darktable leaves it: modules maps an operation to its
    version and parameters; the operations of instead leave the history"""
    app.quit()
    config = os.path.dirname(glob.glob(app.home + "/.config/*/library.db")[0])
    library = sqlite3.connect(os.path.join(config, "library.db"))
    with library:
        for operation in (*modules, *instead):
            library.execute("DELETE FROM history WHERE operation = ?", (operation,))
        num = library.execute("SELECT MAX(num) FROM history").fetchone()[0]
        for operation, (version, params) in modules.items():
            num += 1
            library.execute(
                "INSERT INTO history (imgid, num, module, operation, op_params, enabled,"
                " blendop_params, blendop_version, multi_priority, multi_name,"
                " multi_name_hand_edited)"
                " SELECT imgid, ?, ?, ?, ?, 1, blendop_params, blendop_version, 0, '', 0"
                " FROM history WHERE operation = 'exposure'",
                (num, version, operation, bytes(params)))
        library.execute("UPDATE images SET history_end = ?", (num + 1,))
    library.close()
    # darktable reads it again at its start
    for sidecar in glob.glob(app.photos + "/*.xmp"):
        os.remove(sidecar)
    app.start()
    app.send("show photo")
    app.send("ready")


def _parameters(app, operation):
    """version and parameters of a preset of darktable"""
    data = sqlite3.connect(glob.glob(app.home + "/.config/*/data.db")[0])
    version, params = data.execute("SELECT op_version, op_params FROM presets"
                                   " WHERE operation = ? AND op_params IS NOT NULL"
                                   " ORDER BY op_version DESC", (operation,)).fetchone()
    data.close()
    return version, bytearray(params)


def _tone_mapper(app, operation, contrast):
    if operation == "filmicrgb":
        # darktable has no preset of it to start from: its defaults, version 6
        version, params = 6, bytearray(struct.pack(
            "<18f11i", 18.45, -7.65, 4.56, 0, 3, 100, 100, 0, 0, 18.45, 0.01517634, 100, 4, 0.01,
            1, 0, 0, 0.2, 3, 4, 1, 0, 1, 1, 0, 0, 0, 2, 0))
    else:
        version, params = _parameters(app, operation)
    if operation == "sigmoid":
        # the preset skews its contrast
        struct.pack_into("<f", params, 4, 0.0)
    struct.pack_into("<f", params, 4 * MAPPERS[operation][0], contrast)
    set_in_darktable(app, {operation: (version, params)}, instead=(*MAPPERS, "basecurve"))
    app.send("tool reglages")
    app.send("ready")


def test_the_automatic_contrast_is_not_said(app, check):
    app.send("show photo")
    app.send("tool reglages")
    app.send("ready")
    check.equal("nothing is set elsewhere", _state(app)["elsewhere"], [])


def test_a_changed_contrast_is_said(app, check):
    for operation, (_, default) in MAPPERS.items():
        _tone_mapper(app, operation, default)
        check.equal("%s as it comes" % operation, _state(app)["elsewhere"], [])
        _tone_mapper(app, operation, default * 1.3)
        check.equal("%s with more contrast" % operation, _state(app)["elsewhere"], ["con"])
    app.capture("note")


def test_the_tones_of_filmic(app, check):
    # its white, moved by hand
    params = bytearray(struct.pack(
        "<18f11i", 18.45, -7.65, 6.0, 0, 3, 100, 100, 0, 0, 18.45, 0.01517634, 100, 4, 0.01,
        1, 0, 0, 0.2, 3, 4, 1, 0, 1, 1, 0, 0, 0, 2, 0))
    set_in_darktable(app, {"filmicrgb": (6, params)}, instead=MAPPERS)
    check.equal("the white of filmic", _elsewhere(app), ["con"])


def test_a_base_curve(app, check):
    # x, y of 20 nodes of 3 curves, their numbers of nodes, their types
    def curve(*nodes):
        flat = [v for node in nodes for v in node]
        return struct.pack("<120f7i2fi", *flat, *[0] * (120 - len(flat)), len(nodes), 0, 0,
                           2, 2, 2, 0, 1, 1, 1)
    set_in_darktable(app, {"basecurve": (6, curve((0, 0), (0.3, 0.6), (1, 1)))},
                     instead=MAPPERS)
    check.equal("a base curve", _elsewhere(app), ["con"])

def test_the_white_balance_of_the_color_calibration(app, check):
    _tone_mapper(app, "sigmoid", 1.5)
    check.equal("as it comes", _elsewhere(app), [])
    app.send("reglages-set tmp 7000")
    app.send("ready")
    check.equal("ours is not darktable's", _elsewhere(app), [])
    version, params = _parameters(app, "channelmixerrgb")
    # after 24 floats and 6 choices: illuminant, 2 kinds of lamp, adaptation, x, y, temperature
    struct.pack_into("<4i3f", params, 4 * 30, DAYLIGHT, 2, 3, 1, 0.3127, 0.329, 6500)
    set_in_darktable(app, {"channelmixerrgb": (version, params)})
    check.equal("a daylight chosen there", _elsewhere(app), ["tmp", "tin"])


def _elsewhere(app):
    app.send("tool reglages")
    app.send("ready")
    return _state(app)["elsewhere"]


def test_our_slider_keeps_the_note(app, check):
    _tone_mapper(app, "sigmoid", 1.95)
    app.send("reglages-set con 20")
    app.send("ready")
    check("still said", "con" in _state(app)["elsewhere"], _state(app)["elsewhere"])
    check.equal("ours is ours", _state(app)["values"]["con"], 20)
