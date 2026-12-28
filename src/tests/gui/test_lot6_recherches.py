"""Lot 6: what a search leaves behind it. The file of the zones is damaged, the
photo changes, there was something to redo, the mask it was for is deleted."""

import glob
import os

import test_lot6_trouver as trouver
from test_lot6_defauts import _array, _clean, _fresh, _gap, _large, _quiet, _tool
from test_lot6_masques import _at, _pixels, _state, _tile
from test_lot6_modules import RADIAL, _export, _run
from test_lot6_peau import _peau

APP = {"pictures": 2, "raw": False}
MASK = "add %d 0.5 0.5 0.3 0.2 50 20" % RADIAL


def _names(app):
    return [m["name"] for m in _state(app)["masks"]]


def _said(app):
    return app.send("text app-message").strip()


def _choose(app, row):
    x, y, width, height = app.where("app-masques-choix-%d" % row)
    app.click(x + 20, y + height // 2)
    app.send("sleep 0.4")


def _look(app):
    """a place of the sky, then of the ball"""
    pixels = _pixels(app, "vue")
    return [*_at(pixels, 0.9, 0.1), *_at(pixels, 0.5, 0.65)]


def _damage(app, how):
    app.send("ready")
    app.send("reglages-save")
    app.quit()
    path = glob.glob(app.photos + "/0_essai*.dtdata")[0]
    with open(path, "rb") as f:
        data = f.read()
    # the zone made last is the one that is cut
    data = {"cut": data[:len(data) * 9 // 10], "zeros": bytes(len(data)), "empty": b""}[how]
    with open(path, "wb") as f:
        f.write(data)
    app.start()
    app.send("show photo")
    app.send("ready")
    _run(app, "model %d" % trouver.READY)
    return path, data


def test_damaged_file(app, check):
    for how in ("cut", "zeros", "empty"):
        _fresh(app, trouver._scene)
        for f in glob.glob(app.photos + "/*.abime*"):
            os.unlink(f)
        _run(app, "model %d" % trouver.READY)
        _tool(app, "m")
        for count, tile in enumerate((trouver.SKY_TILE, trouver.SUBJECT_TILE)):
            _tile(app, tile)
            trouver._found(app, count + 1)
            app.send("sleep 0.5")
            _run(app, "set %d 0 -1.5" % count)
        app.send("ready")
        if _state(app)["zone"]:
            app.click_on("app-masques-zone")
            app.send("sleep 0.5")
        shown = _look(app)
        made = _array(_export(app, "abime-avant"))
        path, data = _damage(app, how)
        _tool(app, "m")
        lost = []
        for row in range(2):
            _choose(app, row)
            if app.where("app-masques-perdue") is None:
                continue
            lost.append(row)
            app.click_on("app-masques-refaire")
            app.send("sleep 0.5")
            _quiet(app)
            app.send("sleep 0.5")
            if len(lost) == 1:
                app.capture("abime-" + how)
                check("%s: it is told where the old file is" % how, "abime" in _said(app), _said(app))
        check("%s: what is lost is told" % how, len(lost) == (1 if how == "cut" else 2), lost)
        for row in range(2):
            _choose(app, row)
            check("  zone %d is there again" % row, app.where("app-masques-perdue") is None)
        app.send("ready")
        app.send("sleep 1")
        gap = max(abs(a - b) for a, b in zip(_look(app), shown))
        check("  the photo shown is as before", gap < 6, (_look(app), shown))
        again = _array(_export(app, "abime-refait", again=True))
        check("  the same pixels", _gap(again, made).max() <= 1, int(_gap(again, made).max()))
        if _export.same:
            check("  also in the 5.8.0", _export.same[-1][1][0] <= 1, _export.same)
        aside = glob.glob(path + ".abime*")
        check("  the old file is kept as it was",
              len(aside) == 1 and open(aside[0], "rb").read() == data, aside)
    # a new zone, with nothing to make again
    _fresh(app, trouver._scene)
    with open(path, "wb") as f:
        f.write(b"not a zone")
    _tool(app, "m")
    _tile(app, trouver.SKY_TILE)
    trouver._found(app, 1)
    check.equal("a new zone can be made", _names(app), ["Ciel"])
    check("beside the one kept before", len(glob.glob(app.photos + "/*.abime*")) == 2,
          os.listdir(app.photos))


def test_told_right(app, check):
    _large(app)
    _run(app, "slow 2500")
    _run(app, "model %d" % trouver.READY)
    _tool(app, "m")
    _tile(app, trouver.SKY_TILE)
    first = app.state()["photo"]
    app.key("Right")
    app.wait(lambda s: s["photo"] != first, 5)
    app.send("sleep 0.5")
    said = _said(app)
    check("the tool is not said to be closed", _state(app)["open"] and "fermé" not in said, said)
    check("the photo is", "photo" in said, said)
    app.capture("photo-changee")
    app.key("Left")
    app.wait(lambda s: s["photo"] == first, 5)
    _quiet(app)
    app.send("ready")
    _tile(app, trouver.SKY_TILE)
    app.key("t")
    app.send("sleep 0.4")
    check("the tool is, when it is", "fermé" in _said(app), _said(app))
    app.click_on("app-peau-zone")
    app.send("sleep 0.3")
    check("the skin is looked for", _peau(app)["finding"], _peau(app))
    app.key("Right")
    app.wait(lambda s: s["photo"] != first, 5)
    app.send("sleep 0.5")
    check("the same for the skin", "fermé" not in _said(app), _said(app))
    app.key("Left")
    app.wait(lambda s: s["photo"] == first, 5)
    _quiet(app)


def _can_redo(app):
    before = app.state()["history_hash"]
    app.key("ctrl+shift+z")
    app.send("sleep 0.6")
    return app.state()["history_hash"] != before


def test_redo_kept(app, check):
    app.send("ready")
    if not _state(app)["open"]:
        _tool(app, "m")
    _run(app, MASK)
    _run(app, "set 0 0 -1")
    app.send("ready")
    app.key("ctrl+z")
    app.send("sleep 0.5")
    _tile(app, trouver.SUBJECT_TILE)
    check("it is looked for", _state(app)["finding"])
    app.key("ctrl+z")
    app.send("sleep 0.5")
    check("not any more", not _state(app)["finding"])
    _quiet(app)
    check("what could be redone still can", _can_redo(app))
    _clean(app)
    # nothing found is nothing done
    _fresh(app, lambda rand: lambda x, y: (0.5, 0.5, 0.5))
    _run(app, "model %d" % trouver.READY)
    _tool(app, "m")
    _run(app, MASK)
    app.send("ready")
    app.key("ctrl+z")
    app.send("sleep 0.5")
    _tile(app, trouver.SKY_TILE)
    _quiet(app)
    check("also after a search that found nothing", _names(app) == [] and _can_redo(app), _said(app))
    _fresh(app, trouver._scene)
    _run(app, "model %d" % trouver.READY)
    _tool(app, "m")
    # but not over what was found
    _run(app, MASK)
    app.key("ctrl+z")
    app.send("sleep 0.5")
    app.send("sleep 0.2")
    _tile(app, trouver.SKY_TILE)
    _quiet(app)
    check("something found is something new", _names(app) == ["Ciel"] and not _can_redo(app), _names(app))
    _clean(app)


def test_deleted_target(app, check):
    for way in ("deleted", "undone"):
        _run(app, "slow 0")
        _tile(app, trouver.SKY_TILE)
        trouver._found(app, 1)
        app.send("sleep 0.5")
        _run(app, "slow 2500")
        app.click_on("app-masques-soustraire")
        app.send("sleep 0.4")
        _tile(app, trouver.SUBJECT_TILE)
        check("%s: it is looked for" % way, _state(app)["finding"])
        if way == "deleted":
            app.key("BackSpace")
        else:
            _run(app, "remove 0")
        app.send("sleep 0.5")
        check.equal("%s: no mask" % way, _names(app), [])
        check("%s: nothing is looked for any more" % way, not _state(app)["finding"])
        check("  and it is told", "masque" in _said(app), _said(app))
        app.capture("cible-" + way)
        app.send("sleep 3")
        _quiet(app)
        check.equal("  no other mask in its place", _names(app), [])
