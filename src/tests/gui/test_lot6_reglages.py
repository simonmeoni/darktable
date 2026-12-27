"""Lot 6: the settings of the whole photo do not take a mask for theirs, nor for
something made in darktable, and leave it as it is."""

from test_lot5_reglages import _eye, _state
from test_lot6_modules import (CLARITY, CONTRAST, EVERYWHERE, EXPOSURE, HIGHLIGHTS, SATURATION,
                               TEMPERATURE, TEXTURE, _hash, _masks, _run, _undo)

APP = {"pictures": 1}


def _all_values(app):
    values = _state(app)["values"]
    return {k: v for k, v in values.items() if k not in ("tmp", "len", "fra")}


def test_every_part(app, check):
    app.send("show photo")
    app.send("tool reglages")
    app.send("ready")
    check.equal("nothing made elsewhere at first", _state(app)["elsewhere"], [])
    _run(app, EVERYWHERE)
    for setting, value in ((EXPOSURE, 1), (CONTRAST, 30), (HIGHLIGHTS, -30), (TEMPERATURE, 40),
                           (SATURATION, 20), (TEXTURE, 20), (CLARITY, 20)):
        _run(app, "set 0 %d %s" % (setting, value))
    check.equal("the mask has them", _masks(app)[0]["values"], [1, 30, -30, 0, 40, 20, 20, 20])
    check.equal("nothing was made elsewhere", _state(app)["elsewhere"], [])
    values = _all_values(app)
    check("the settings of the photo are at zero", not any(values.values()), values)


def test_moving_them(app, check):
    masks, start = _masks(app), _hash(app)
    app.send("reglages-set exp 1 con 20 hl -40 tmp 6000 sat 20 tex 30 cla 30")
    check.equal("the masks stay", _masks(app), masks)
    values = _all_values(app)
    check.equal("the settings are their own", [values[k] for k in ("exp", "con", "hl", "sat", "tex",
                                                                   "cla")], [1, 20, -40, 20, 30, 30])
    app.send("reglages-set prof 1")
    check.equal("so does a profile", _masks(app), masks)
    app.send("reglages-set prof 0")
    _undo(app, start, 3)
    check.equal("so does their undo", _masks(app), masks)


def test_eye_and_auto(app, check):
    masks = _masks(app)
    app.send("reglages-set exp 1")
    _eye(app, "lumiere")
    state = _state(app)
    check("the eye of a section is off", len(state["off"]) == 1, state["off"])
    check.equal("the masks are not", _masks(app), masks)
    _eye(app, "lumiere")
    check.equal("nor changed when it is back", _masks(app), masks)
    app.click_on("app-reglages-auto")
    app.send("ready")
    app.send("sleep 1")
    check("Auto sets the photo", any(_all_values(app).values()))
    check.equal("and no mask", _masks(app), masks)
    check.equal("still nothing made elsewhere", _state(app)["elsewhere"], [])


def test_a_name_is_not_enough(app, check):
    _run(app, "name 0 Autre chose")
    check.equal("a mask with another name is still one", len(_masks(app)), 1)
    check.equal("and still not elsewhere", _state(app)["elsewhere"], [])
