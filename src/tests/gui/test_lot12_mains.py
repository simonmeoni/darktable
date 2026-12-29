"""Lot 12: a photo is opened while another job than a paste writes it: a preset
on the photos of the grid, the reading of the settings to copy. What the job
does and what the hand does are both kept, and quitting then loses nothing."""

import glob
import os
import time

import app as gui
from test_lot12_balance import _go, _start
from test_lot12_negatif import _all
from test_lot12_retour import _again, _save, _title
from test_lot7_fichiers import PRESETS, presets, read
from test_lot7_grille import put
from test_lot8_albums import cell

APP = {"pictures": 0, "raw": False}
# more of them to measure how often it fails
ROUNDS = int(os.environ.get("ROUNDS", 3))
PHOTOS = ["p%d.png" % i for i in range(5)]
EDITS = {"con": 11.0, "cla": 15.0, "vig": 16.0}
# of the preset, see PRESETS
SOIR = {"exp": -0.4}


def _wrong(app, name, wanted):
    _go(app, name)
    now = _all(app)["values"]
    return [k for k, v in wanted.items() if abs(now[k] - v) > 1e-3]


def _edit(app, pause):
    for name, value in EDITS.items():
        app.send("reglages-set %s %g" % (name, value))
        time.sleep(pause)


def _running(app):
    return bool(glob.glob(app.home + "/.config/*/app-prereglage"))


def _put_on_all_but_one(app, slowly):
    app.send("show grid")
    app.send("sleep 0.5")
    app.click(*cell(app, 1))
    app.xdotool("keydown", "shift")
    app.click(*cell(app, 4))
    app.xdotool("keyup", "shift")
    app.send("paste-slowly %d" % slowly)
    put(app, presets(app)["names"].index("Soir"))


def _over(app):
    end = time.time() + 60
    while _running(app) and time.time() < end:
        time.sleep(0.1)
    app.send("sleep 0.5")
    app.send("ready")


def _wash(app):
    for name in PHOTOS[1:]:
        _go(app, name)
        app.send("reglages-set exp 0 con 0 cla 0 vig 0 tmp 6500 tin 0")
        _save(app)


def test_open(app, check):
    app.quit()
    for i, name in enumerate(PHOTOS):
        gui._png(os.path.join(app.photos, name), 900, 600, i + 1)
    app.start()
    folder = os.path.join(app.home, "pack")
    os.mkdir(folder)
    with open(os.path.join(folder, "soir.xmp"), "w", encoding="utf-8") as f:
        f.write(PRESETS["soir.xmp"])
    read(app, folder)
    app.send("sheet -")
    app.send("show photo")
    app.send("tool reglages")


def test_preset(app, check):
    for i in range(ROUNDS):
        app.send("paste-slowly 0")
        _wash(app)
        _put_on_all_but_one(app, 1200)
        time.sleep((0, 0.5, 1.5)[i % 3])
        # the second one to be written
        app.click(*cell(app, 2))
        app.send("show photo")
        _title(app, PHOTOS[2])
        check("round %d: the preset is not over" % i, _running(app))
        _edit(app, (0.02, 0.3, 0.6)[i // 3 % 3])
        _over(app)
        _save(app)
        wanted = {name: dict(SOIR) for name in PHOTOS[1:]}
        wanted[PHOTOS[2]].update(EDITS)
        wrong = {name: _wrong(app, name, wanted[name]) for name in wanted}
        check("round %d: preset and edits" % i, not any(wrong.values()), wrong)
        if i == ROUNDS - 1:
            _again(app)
            wrong = {name: _wrong(app, name, wanted[name]) for name in wanted}
            check("the same after a restart", not any(wrong.values()), wrong)
    app.send("paste-slowly 0")


def test_undone_while_open(app, check):
    """the photo that is open goes back with the others, unless it was changed
    since: that is not thrown away"""
    for edited in (False, True):
        _wash(app)
        _put_on_all_but_one(app, 1000)
        app.click(*cell(app, 2))
        app.send("show photo")
        _title(app, PHOTOS[2])
        app.wait(lambda s: abs(_all(app)["values"]["exp"] + 0.4) < 1e-3, 20)
        if edited:
            _edit(app, 0)
        _over(app)
        app.key("ctrl+z")
        app.send("sleep 1")
        app.send("ready")
        said = app.send("text app-messages")
        check("it is said when a photo stays", ("reste comme elle est" in said) == edited, said)
        app.send("paste-slowly 0")
        _save(app)
        wanted = {name: {"exp": 0.0} for name in PHOTOS[1:]}
        if edited:
            wanted[PHOTOS[2]] = dict(EDITS, **SOIR)
        wrong = {name: _wrong(app, name, wanted[name]) for name in wanted}
        check("undone, %s" % ("but for the one that was changed" if edited else "all of them"),
              not any(wrong.values()), wrong)


def test_copy_read(app, check):
    """a photo that was never opened is given back as it was once it is read: not
    over what was done to it meanwhile"""
    app.quit()
    names = ["q%02d.png" % i for i in range(ROUNDS)]
    for i, name in enumerate(names):
        gui._png(os.path.join(app.photos, name), 900, 600, 20 + i)
    _start(app)
    for i, name in enumerate(names):
        app.send("show grid")
        app.send("sleep 0.5")
        app.click(*cell(app, len(PHOTOS) + i))
        app.send("paste-slowly 2500")
        app.key("ctrl+shift+c")
        app.send("sleep 0.3")
        app.send("show photo")
        _title(app, name)
        _edit(app, 0.05)
        app.key("Left")
        app.send("ready")
        app.wait(lambda s: "Lecture" not in app.send("text app-messages"), 20)
        app.send("sleep 0.5")
        app.send("paste-slowly 0")
        if app.state()["sheet"]:
            app.key("Escape")
        wrong = _wrong(app, name, EDITS)
        check("%s: its settings are kept" % name, not wrong, wrong)


def test_quit(app, check):
    """while the job has a photo, or waits for the one that is open. The app lets
    the jobs work for 5 s, then ends the GUI thread: with the longer time that
    comes in the middle of a photo"""
    for slowly, wait in ((1500, 0.1), (1500, 1.6), (4000, 0.1), (4000, 3.0)):
        app.send("paste-slowly 0")
        _wash(app)
        _put_on_all_but_one(app, slowly)
        app.click(*cell(app, 2))
        app.send("show photo")
        _title(app, PHOTOS[2])
        _edit(app, 0)
        time.sleep(wait)
        start = time.time()
        app.quit()
        took = time.time() - start
        _start(app)
        said = app.send("text app-messages")
        name = "%d ms, %s s" % (slowly, wait)
        check(name + ": quits", took < 15, took)
        wrong = _wrong(app, PHOTOS[2], EDITS)
        check(name + ": what was done to the open photo is kept", not wrong, wrong)
        exposed = {}
        for photo in PHOTOS[1:]:
            _go(app, photo)
            exposed[photo] = _all(app)["values"]["exp"]
        done = sum(abs(v + 0.4) < 1e-3 for v in exposed.values())
        check(name + ": each photo has the preset or nothing",
              done + sum(abs(v) < 1e-3 for v in exposed.values()) == 4, exposed)
        check(name + ": the next start says what is missing",
              ("après %d photo" % done in said) == (done < 4), (done, said))
