"""Lot 5: a photo edited in darktable says so beside the sliders."""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from test_lot5_reglages import _photo, _rail, _state  # noqa: E402

APP = {"pictures": 1, "height": 1150,
       "sidecar": os.path.join(HERE, "..", "benchmark", "darktable-bench-4.2.xmp"),
       "keep": ("exposure", "colorbalancergb", "temperature", "demosaic", "colorin", "colorout",
                "channelmixerrgb", "filmicrgb", "sharpen", "lens")}


def test_set_in_darktable(app, check):
    app.send("show photo")
    app.send("tool reglages")
    state = _state(app)
    check("what darktable did is said", len(state["elsewhere"]) > 0, state["elsewhere"])
    app.capture("regle-dans-darktable")
    before = _photo(app, "avant")
    app.drag(*_rail(app, "exp", 0.5), *_rail(app, "exp", 0.65), steps=8)
    check("our slider adds to it", _photo(app, "apres") != before)
    app.key("ctrl+z")
    check("and gives it back", _photo(app, "annule") == before)
