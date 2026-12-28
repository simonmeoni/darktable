"""Lot 6: the retouch tool and the crop do not take a mask for theirs, and leave
the masks alone."""

import os

from test_lot6_modules import _open

APP = {"pictures": 1}


def _tools(app):
    return app.state()["tools"]


def _same(app, masks):
    """how it is written may change (the order of the modules), not what it is"""
    return app.wait(lambda s: s["tools"]["masques"]["masks"] == masks, 6)["tools"]["masques"]["masks"]


def _drag(app, a, b):
    app.drag(*app.on_photo(*a), *app.on_photo(*b), steps=10)


def test_beside(app, check):
    _open(app, os.path.join(app.photos, "0_essai.png"))
    before = _tools(app)
    app.key("m")
    app.key("r")
    _drag(app, (0.4, 0.5), (0.6, 0.65))
    app.wait(lambda s: s["tools"]["masques"]["masks"], 8)
    x, y, width, height = app.where("app-masques-exposition")
    app.click(x + round(0.8 * width), y + height - 10)
    app.send("ready")
    app.wait(lambda s: s["tools"]["masques"]["masks"][0]["values"][0] > 0.5, 6)
    masks = _tools(app)["masques"]["masks"]
    check("a mask that lightens", masks[0]["values"][0] > 0.5, masks)

    app.key("t")
    app.send("sleep 0.5")
    check.equal("no correction is seen", _tools(app)["retouche"]["corrections"],
                before["retouche"]["corrections"])
    app.click(*app.on_photo(0.45, 0.5))
    made = app.wait(lambda s: s["tools"]["retouche"]["count"] == 1, 10)["tools"]
    check.equal("one correction, on the mask", made["retouche"]["count"], 1)
    check.equal("the mask is as it was", _same(app, masks), masks)

    app.key("c")
    app.send("sleep 0.5")
    crop = _tools(app)["recadrer"]["recadrer"]
    check("the crop has seen nothing", not crop["elsewhere"] and crop["angle"] == 0.0, crop)
    x, y, width, height = app.where("app-recadrer-redresser")
    app.click(x + round(0.6 * width), y + height - 10)
    app.send("ready")
    check("the photo is tilted", _tools(app)["recadrer"]["recadrer"]["angle"] != 0.0)
    check.equal("the mask still is as it was", _same(app, masks), masks)
    app.click_on("app-recadrer-zero")
    app.send("ready")
    check.equal("nor does the reset of the crop take it", _same(app, masks), masks)

    app.key("m")
    app.send("sleep 0.5")
    app.click_on("app-masques-supprimer-0")
    left = app.wait(lambda s: not s["tools"]["masques"]["masks"], 6)["tools"]
    check.equal("the mask goes", left["masques"]["masks"], [])
    check.equal("not the correction", left["retouche"]["count"], 1)
