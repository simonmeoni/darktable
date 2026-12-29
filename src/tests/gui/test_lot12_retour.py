"""Lot 12: a photo is opened again while a job writes it, or before its turn
comes. What was asked for and what the hand does there are both kept."""

import os
import time

import negatifs
from test_lot10_coller import pasted, versions
from test_lot12_balance import _convert, _go, _revert, _start
from test_lot12_fleches import _idle, _said
from test_lot12_negatif import _all, _neg
from test_lot8_albums import cell

APP = {"pictures": 0, "raw": False}
# more of them to measure how often it fails
ROUNDS = int(os.environ.get("ROUNDS", 3))
SCANS = ["s%d.tif" % i for i in range(5)]
EDITS = {"exp": 0.5, "cla": 15.0, "vig": 16.0}
NONE = " ".join("%s 0" % name for name in ("exp", "cla", "vig", "sat"))


def _wrong(app, name, wanted):
    """what is missing on the photo: its conversion, or a slider"""
    _go(app, name)
    now = _all(app)
    wrong = [] if now["negatif"]["converted"] else ["conversion"]
    return wrong + [k for k, v in wanted.items() if abs(now["values"][k] - v) > 1e-3]


def _title(app, name):
    app.wait(lambda s: s["title"] == name, 20)
    app.send("ready")


def _edit(app, pause):
    for name, value in EDITS.items():
        app.send("reglages-set %s %g" % (name, value))
        time.sleep(pause)


def _save(app):
    app.send("reglages-save")
    app.send("sleep 0.6")


def _clean(app, names):
    for name in names:
        _go(app, name)
        if _neg(app)["converted"]:
            _revert(app)
        app.send("reglages-set " + NONE)
        _save(app)


def _again(app):
    """what the library has, not what is on screen"""
    app.quit()
    _start(app)


def _copy(app):
    _go(app, SCANS[0])
    if not _neg(app)["converted"]:
        _convert(app)
    app.send("reglages-set sat 30")
    _save(app)
    app.key("ctrl+shift+c")
    app.wait(lambda s: s["sheet"] == "copier", 20)
    app.key("Return")
    app.wait(lambda s: not s["sheet"])


def _paste_on_all_but_one(app, slowly):
    app.send("show grid")
    app.send("sleep 0.5")
    app.click(*cell(app, 1))
    app.xdotool("keydown", "shift")
    app.click(*cell(app, 4))
    app.xdotool("keyup", "shift")
    app.send("paste-slowly %d" % slowly)
    app.key("ctrl+shift+v")


def test_open(app, check):
    app.quit()
    for i, name in enumerate(SCANS):
        negatifs.save(os.path.join(app.photos, name),
                      negatifs.srgb(negatifs.negative(negatifs.scene(i + 1), seed=i)[0]))
    _start(app)


def test_left_conversion(app, check):
    """back on the photo while its conversion is written"""
    for i in range(ROUNDS):
        app.send("paste-slowly 0")
        _clean(app, SCANS[1:2])
        app.send("paste-slowly 1500")
        app.send("negatif-convertir")
        app.xdotool("key", "Right")
        app.wait(lambda s: "Conversion du" in _said(app), 30)
        time.sleep((0, 0.4, 0.8)[i % 3])
        app.xdotool("key", "Left")
        _title(app, SCANS[1])
        _edit(app, (0.02, 0.3, 0.6)[i // 3 % 3])
        _idle(app)
        said = _said(app)
        _save(app)
        _go(app, SCANS[2])
        wrong = _wrong(app, SCANS[1], EDITS)
        check("round %d: converted and edited" % i, not wrong, wrong)
        check("round %d: and said" % i, "converti : " + SCANS[1] in said, said)
        if i == ROUNDS - 1:
            _again(app)
            wrong = _wrong(app, SCANS[1], EDITS)
            check("the same after a restart", not wrong, wrong)
    app.send("paste-slowly 0")


def test_grid_paste(app, check):
    """a photo of the paste is opened, before its turn or during it"""
    _clean(app, SCANS)
    _copy(app)
    for i in range(ROUNDS):
        app.send("paste-slowly 0")
        _clean(app, SCANS[1:])
        _paste_on_all_but_one(app, 1200)
        time.sleep((0, 0.5, 1.5)[i % 3])
        # the second one to be written
        app.click(*cell(app, 2))
        app.send("show photo")
        _title(app, SCANS[2])
        check("round %d: the paste is not over" % i, versions(app)["pasting"])
        _edit(app, (0.02, 0.3, 0.6)[i // 3 % 3])
        app.wait(lambda s: not versions(app)["pasting"], 60)
        pasted(app)
        _save(app)
        wanted = {name: {"sat": 30.0} for name in SCANS[1:]}
        wanted[SCANS[2]].update(EDITS)
        wrong = {name: _wrong(app, name, wanted[name]) for name in wanted}
        check("round %d: pasted, and edited" % i, not any(wrong.values()), wrong)
        if i == ROUNDS - 1:
            _again(app)
            wrong = {name: _wrong(app, name, wanted[name]) for name in wanted}
            check("the same after a restart", not any(wrong.values()), wrong)
    app.send("paste-slowly 0")


def test_undo(app, check):
    """the photo that was open has a step of its own, and goes back with the
    others too"""
    empty = {"sat": 0.0}
    _copy(app)
    for i in range(2):
        app.send("paste-slowly 0")
        _clean(app, SCANS[1:])
        _paste_on_all_but_one(app, 1000)
        app.click(*cell(app, 3))
        app.send("show photo")
        _title(app, SCANS[3])
        pasted(app)
        app.send("ready")
        values = _all(app)["values"]
        check("pasted on the open photo", _neg(app)["converted"] and values["sat"] == 30, values)
        if i:
            app.send("show grid")
            app.send("sleep 0.5")
        else:
            app.key("ctrl+z")
            app.send("sleep 0.6")
            check("one undo: that photo", not _neg(app)["converted"] and _all(app)["values"]["sat"] == 0)
        app.key("ctrl+z")
        app.send("sleep 1.5")
        said = _said(app)
        check("the others: nothing was changed since", "modifi" not in said, said)
        app.send("show photo")
        app.send("ready")
        wrong = {name: _wrong(app, name, empty) for name in SCANS[1:]}
        check(("in the photo view" if not i else "in the grid") + ": all are back",
              all(w == ["conversion"] for w in wrong.values()), wrong)
    app.send("paste-slowly 0")
