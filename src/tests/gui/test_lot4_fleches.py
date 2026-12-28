"""arrows in a hurry, then Ctrl+Z: what darktable records when it opens a photo is
no step of the user, and undoing it would take all the settings away."""

import os
import shutil

import app as gui
from test_lot10_coller import rows

APP = {"pictures": 0, "raw": True}
FIRST = "a_raw.cr2"
DELAYS = (0, 20, 40, 60, 100, 200, 400)
WAYS = (("Right", "Left"), ("Right", "Right", "Left", "Left"), ("Right", "Left", "Right", "Left"))


def still(app):
    app.send("sleep 0.2")
    app.send("ready")


def go(app, number):
    app.send("revue open %d" % number)
    app.wait(lambda s: s["photo"] == number)
    still(app)


def at_first(app):
    """the first photo, just opened"""
    if app.state()["photo"] == 1:
        go(app, 2)
    go(app, 1)


def library(app, imgid=1):
    """the end of the history, its rows, and what they say"""
    end = rows(app, "select history_end from images where id = ?", imgid)[0][0]
    return end, rows(app, "select num, operation, op_params, enabled from history where imgid = ?"
                          " order by num", imgid)


def exposure(app, value):
    before = app.state()["history_hash"]
    app.send("reglages-set exp %s" % value)
    after = app.wait(lambda s: s["history_hash"] != before)["history_hash"]
    if after == before:
        raise AssertionError("the exposure does not change")
    return after


def test_open(app, check):
    app.quit()
    for i in range(3):
        shutil.copyfile(gui.RAW, os.path.join(app.photos, "b_raw_%d.cr2" % i))
    app.start()
    app.send("show photo")
    app.wait(lambda s: s["view"] == "photo")
    app.send("tool reglages")
    # each is opened once: the first time gives it its modules
    for i in range(4):
        go(app, i + 1)
    at_first(app)
    exposure(app, 0.7)
    still(app)
    at_first(app)
    app.start_of = app.state()["history_hash"]
    app.kept = library(app)
    check("the photo has settings", app.kept[0] == len(app.kept[1]) > 12, app.kept[0])


def lost(app, wait):
    """what one Ctrl+Z after these arrows takes away"""
    bad = []
    for keys in WAYS:
        for delay in DELAYS:
            at_first(app)
            app.xdotool("key", "--delay", str(delay), *keys, *([] if wait else ["ctrl+z"]))
            if wait:
                still(app)
                if app.state()["undo"]:
                    bad.append(("undo is offered", len(keys), delay))
                app.key("ctrl+z")
            still(app)
            state = app.state()
            end, steps = library(app)
            if state["photo"] != 1 or state["history_hash"] != app.start_of or end > len(steps):
                bad.append((len(keys), delay, state["photo"], end, len(steps)))
                # as it was, for the next ones
                app.key("ctrl+shift+z")
                still(app)
    return bad


def test_undo_after_arrows(app, check):
    check.equal("no setting is lost", lost(app, True), [])


def test_undo_while_it_loads(app, check):
    check.equal("nor before the photo is there", lost(app, False), [])
    at_first(app)
    check.equal("the library is as it was", library(app)[1], app.kept[1])


def test_the_photo_that_is_left(app, check):
    """an arrow, then Ctrl+Z at once: the photo that is left keeps its last step,
    also while its edit is still being computed and the next one waits"""
    bad = []
    for busy in (False, True):
        for delay in DELAYS[:5]:
            at_first(app)
            wanted = exposure(app, "%.2f" % (1.0 + busy + delay / 500))
            if not busy:
                still(app)
            app.xdotool("key", "--delay", str(delay), "Right", "ctrl+z")
            app.wait(lambda s: s["photo"] == 2)
            still(app)
            at_first(app)
            if app.state()["history_hash"] != wanted:
                bad.append((busy, delay))
    check.equal("it keeps it", bad, [])


def test_real_steps_are_undone(app, check):
    bad, value = [], -0.5
    for keys in WAYS:
        for delay in (0, 60, 200):
            value -= 0.1
            at_first(app)
            app.xdotool("key", "--delay", str(delay), *keys)
            app.wait(lambda s: s["photo"] == 1)
            still(app)
            before = app.state()["history_hash"]
            after = exposure(app, "%.2f" % value)
            still(app)
            app.key("ctrl+z")
            still(app)
            undone = app.state()["history_hash"]
            app.key("ctrl+shift+z")
            still(app)
            if undone != before or app.state()["history_hash"] != after:
                bad.append((len(keys), delay, before, after, undone))
    check.equal("one undo, one redo", bad, [])
