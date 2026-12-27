"""lot 10, settings copied onto 50 raw photos: how long, stopped, quit in the middle."""

import glob
import importlib.util
import os
import shutil
import time

import app as gui

_spec = importlib.util.spec_from_file_location("lot10_coller",
                                               os.path.join(gui.HERE, "test_lot10_coller.py"))
_coller = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_coller)
versions, rows, histories, differ, contents, settled, copy, open_first, choose_all, pasted = (
    _coller.versions, _coller.rows, _coller.histories, _coller.differ, _coller.contents,
    _coller.settled, _coller.copy, _coller.open_first, _coller.choose_all, _coller.pasted)
close_messages = _coller.close_messages

APP = {"pictures": 0}


def started(app):
    """some photos are done"""
    end = time.time() + 20
    while time.time() < end:
        for path in glob.glob(app.home + "/.config/*/app-paste"):
            with open(path) as f:
                if int((f.read() or "0").split("/")[0]) > 3:
                    return
        time.sleep(0.02)


def test_cinquante_raw(app, check):
    app.quit()
    first = os.path.join(app.photos, "a_raw.cr2")
    for i in range(49):
        os.link(first, os.path.join(app.photos, "b_raw_%02d.cr2" % i))
    app.start()
    open_first(app)
    copy(app, "exp 1 vib 30")
    check.equal("50 raw photos", choose_all(app)["photos"], 50)
    app.send("sleep 2")
    settled(app)
    before, files = histories(app), contents(app)
    start = time.time()
    app.key("ctrl+shift+v")
    slowest = 0
    while versions(app)["pasting"] and time.time() - start < 300:
        asked = time.time()
        app.state()
        slowest = max(slowest, time.time() - asked)
        time.sleep(0.02)
    print("  50 raw photos in %.1f s, the slowest answer of the window %.0f ms"
          % (time.time() - start, slowest * 1e3))
    check("the window answers meanwhile", slowest < 0.5, slowest)
    check.equal("the 49 others changed",
                len(set(differ(before, histories(app))) - {"a_raw.cr2"}), 49)
    start = time.time()
    app.key("ctrl+z")
    app.state()
    print("  undone in %.1f s" % (time.time() - start))
    app.send("sleep 0.5")
    check.equal("undone: every history", differ(histories(app), before), [])
    settled(app)
    check.equal("undone: every .xmp", differ(contents(app), files), [])


def test_arret(app, check):
    before = histories(app)
    choose_all(app)
    app.key("ctrl+shift+v")
    started(app)
    app.send("sleep 0.1")
    stop = app.where("app-stop")
    if not check("the work can be stopped", stop, app.send("text app-messages")):
        pasted(app)
        return
    app.click_on("app-stop")
    check("it stops", pasted(app, 20))
    app.send("sleep 0.3")
    said = app.send("text app-messages")
    now = histories(app)
    n = len(differ(before, now))
    check("some are done, not all", 0 < n < 50, n)
    check("it says how many", "Arrêté : réglages collés sur" in said and " sur 50" in said and "sur %d photo" % n in said, said)
    app.key("ctrl+z")
    app.send("sleep 0.5")
    now = histories(app)
    check.equal("one undo for those that were done", differ(now, before), [])
    close_messages(app)


def test_quitter(app, check):
    before = histories(app)
    choose_all(app)
    app.key("ctrl+shift+v")
    started(app)
    check.equal("the app quits", app.quit(), 0)
    now = histories(app)
    n = len(differ(before, now))
    check("in the middle", 0 < n < 50, n)
    whole = rows(app, "select count(*) from images as i where history_end <>"
                 " (select count(*) from history where imgid = i.id)")[0][0]
    check.equal("no photo is half done", whole, 0)
    app.start()
    app.send("sleep 1")
    said = app.send("text app-messages")
    check("the next start says it", "interrompu après %d photo" % n in said, (n, said))
    app.capture("interrompu")
    close_messages(app)
