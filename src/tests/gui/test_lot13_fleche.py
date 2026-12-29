"""a click in "Recadrer" made while the next photo is being read is not lost."""

import shutil

import app as gui

APP = {"pictures": 0}


def _mirrored(app):
    s = app.state()
    return s["title"], s["tools"]["recadrer"]["recadrer"]["mirrored"]


def test_mirror(app, check):
    app.quit()
    shutil.copy(gui.RAW, app.photos + "/b_raw.cr2")
    app.start()
    app.send("show photo")
    app.send("ready")
    app.send("tool recadrer")
    app.send("ready")
    app.send("sleep 0.5")
    known = dict([_mirrored(app)])
    app.send("run suivante")
    app.send("ready")
    app.send("sleep 0.4")
    known.update([_mirrored(app)])
    check.equal("two photos", len(known), 2)
    x, y, width, height = app.where("app-recadrer-retourner")
    lost = []
    for turn in range(8):
        there, back = ("run precedente", "run suivante") if turn % 2 == 0 else ("run suivante", "run precedente")
        # the first click keeps the pipes busy: the next photo waits for them
        app.click(x + width // 2, y + height // 2)
        app.send("sleep 0.1")
        app.send(there)
        app.send("sleep %g" % (0.08 * turn))
        app.click(x + width // 2, y + height // 2)
        app.send("ready")
        app.send("sleep 0.4")
        found = dict([_mirrored(app)])
        app.send(back)
        app.send("ready")
        app.send("sleep 0.4")
        found.update([_mirrored(app)])
        # both on one photo or one on each
        if sum(found[k] != known[k] for k in known) == 1:
            lost.append((turn, known, found))
        known = found
        app.send(there)
        app.send("ready")
        app.send("sleep 0.2")
    check.equal("none is lost", [t[0] for t in lost], [])
