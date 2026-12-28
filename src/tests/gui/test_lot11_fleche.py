"""lot 11: a setting made between an arrow key and the next photo is kept, by
the photo that was on screen or by the next one."""

import shutil

import app as gui
from test_lot5_reglages import _rail

APP = {"pictures": 0}


def values(app):
    return app.state()["tools"]["reglages"]["reglages"]["values"]


def exposure(app):
    return values(app)["exp"]


def test_open(app, check):
    app.quit()
    shutil.copy(gui.RAW, app.photos + "/b_raw.cr2")
    app.start()
    app.send("show photo")
    app.send("ready")
    app.send("tool reglages")
    app.send("sleep 0.5")


def test_edits(app, check):
    late = 0
    for turn, delay in enumerate((0, 0, 0.02, 0.05, 0.1, 0.2, 0.3, 0.4, 0.6, 0.8)):
        first = app.state()["title"]
        there, back = ("run suivante", "run precedente") if turn % 2 == 0 else ("run precedente", "run suivante")
        wanted = round(0.3 + 0.13 * turn, 2)
        # the pipes are busy when the arrow comes
        app.send("reglages-set tmp %d" % (4200 + 150 * turn))
        app.send("sleep 0.12")
        app.send(there)
        if delay:
            app.send("sleep %g" % delay)
        late += app.state()["title"] == first
        app.send("reglages-set exp %g" % wanted)
        app.send("ready")
        app.send("sleep 0.4")
        found = [exposure(app)]
        app.send(back)
        app.send("ready")
        app.send("sleep 0.4")
        found.append(exposure(app))
        check("%.2f s after the arrow" % delay, any(abs(v - wanted) < 0.011 for v in found),
              (wanted, found))
        app.send(there)
        app.send("ready")
    check("some were made before the photo came", late > 0, late)


def test_during_the_reading(app, check):
    """the frame does not answer while it reads a photo: what comes meanwhile is
    handled just after, before anything else"""
    lost = []
    for turn in range(16):
        there, back = ("run suivante", "run precedente") if turn % 2 == 0 else ("run precedente", "run suivante")
        wanted = round(-0.3 - 0.05 * turn, 2)
        app.send("reglages-set tmp %d" % (4000 + 50 * turn))
        app.send("sleep 0.12")
        app.send(there)
        # it comes 0.1 to 0.7 s later
        app.send("sleep %g" % (0.1 + 0.04 * turn))
        app.send("reglages-set exp %g" % wanted)
        app.send("ready")
        app.send("sleep 0.4")
        found = [exposure(app)]
        app.send(back)
        app.send("ready")
        app.send("sleep 0.4")
        found.append(exposure(app))
        if not any(abs(v - wanted) < 0.011 for v in found):
            lost.append((turn, wanted, found))
        app.send(there)
        app.send("ready")
    check.equal("none is lost", lost, [])


def go(app, name):
    for _ in range(3):
        if app.state()["title"] == name:
            break
        app.send("run suivante" if name.startswith("b") else "run precedente")
        app.send("ready")
        app.send("sleep 0.4")
    assert app.state()["title"] == name


def test_back_to_a_value(app, check):
    """a state seen before is no new step of the history: it is kept all the same"""
    go(app, "a_raw.cr2")
    for value in (0, 1):
        app.send("reglages-set exp %d" % value)
        app.send("ready")
        app.send("sleep 0.5")
    app.send("reglages-set tmp 4000")
    app.send("sleep 0.4")
    app.send("reglages-set tmp 5000")
    app.send("sleep 0.4")
    app.send("reglages-set tmp 4000")
    app.send("run suivante")
    late = app.state()["title"] == "a_raw.cr2"
    app.send("reglages-set tmp 5000")
    late = late and app.state()["title"] == "a_raw.cr2"
    app.send("ready")
    go(app, "b_raw.cr2")
    go(app, "a_raw.cr2")
    check("made before the photo came", late)
    check("the temperature is kept", abs(values(app)["tmp"] - 5000) < 5, values(app)["tmp"])


def test_during_a_drag(app, check):
    app.send("reglages-set exp 0")
    app.send("ready")
    app.send("reglages-set tmp 4300")
    app.send("sleep 0.1")
    app.move(*_rail(app, "exp", 0.5))
    app.xdotool("mousedown", 1)
    app.move(*_rail(app, "exp", 0.6))
    app.send("run suivante")
    x, y = _rail(app, "exp", 0.7)
    app.move(x, y)
    late = app.state()["title"] == "a_raw.cr2"
    moved = values(app)["exp"]
    app.send("ready")
    app.xdotool("mouseup", 1)
    app.send("ready")
    app.send("sleep 0.4")
    app.move(700, 3)
    other = values(app)["exp"]
    go(app, "b_raw.cr2")
    go(app, "a_raw.cr2")
    check("dragged before the photo came", late and moved > 0.5, (late, moved))
    # the second move may still be on its way when "moved" is read: it is at 1.6
    kept = values(app)["exp"]
    check("the drag is kept", moved - 0.1 < kept < 1.7, (moved, kept))
    check("by that photo alone", abs(other - kept) > 0.1, (other, kept))
