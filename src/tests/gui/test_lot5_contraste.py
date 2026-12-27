"""Lot 5: a contrast changed in one of darktable's tone mappers is said."""

import glob
import os
import sqlite3
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_lot5_reglages import _state  # noqa: E402

APP = {"pictures": 0}

# the place of the contrast in the parameters, in floats, and its default
MAPPERS = {"sigmoid": (0, 1.5), "filmicrgb": (14, 1.0), "agx": (10, 3.0)}


def _tone_mapper(app, operation, contrast):
    """the photo as darktable leaves it with this tone mapper"""
    app.quit()
    config = os.path.dirname(glob.glob(app.home + "/.config/*/library.db")[0])
    if operation == "filmicrgb":
        # darktable has no preset of it to start from: its defaults, version 6
        version, params = 6, struct.pack("<18f11i", 18.45, -8, 4, 0, 3, 100, 100, 0, 0, 18.45,
                                         0.01517634, 100, 4, 0.01, 1, 0, 0, 0.2,
                                         3, 4, 1, 0, 1, 1, 0, 0, 0, 2, 0)
    else:
        presets = sqlite3.connect(os.path.join(config, "data.db"))
        version, params = presets.execute("SELECT op_version, op_params FROM presets"
                                          " WHERE operation = ? AND op_params IS NOT NULL"
                                          " ORDER BY op_version DESC", (operation,)).fetchone()
        presets.close()
    params = bytearray(params)
    struct.pack_into("<f", params, 4 * MAPPERS[operation][0], contrast)
    library = sqlite3.connect(os.path.join(config, "library.db"))
    with library:
        changed = library.execute(
            "UPDATE history SET operation = ?, module = ?, op_params = ?, enabled = 1"
            " WHERE operation IN ('sigmoid', 'filmicrgb', 'agx')",
            (operation, version, bytes(params))).rowcount
    library.close()
    assert changed == 1, changed
    for sidecar in glob.glob(app.photos + "/*.xmp"):
        os.remove(sidecar)
    app.start()
    app.send("show photo")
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


def test_our_slider_keeps_the_note(app, check):
    app.send("reglages-set con 20")
    app.send("ready")
    check.equal("still said", _state(app)["elsewhere"], ["con"])
    check.equal("ours is ours", _state(app)["values"]["con"], 20)
