"""lot 10, settings copied onto 50 photos, then undone.

Every history and every .xmp is compared before and after; a
photo that cannot be read leaves nothing unsaid. The stop and the quit are in
test_lot10_raws.py: with these small pictures there is no time for them.
"""

import glob
import hashlib
import json
import os
import shutil
import sqlite3
import time

import app as gui

APP = {"pictures": 49}


def versions(app):
    return json.loads(app.send("versions-state"))


def rows(app, query, *values):
    """from a copy: reading the library itself would lock it for the app"""
    base = glob.glob(app.home + "/.config/*/library.db")[0]
    copied = os.path.join(app.home, "library-copy.db")

    def stamp():
        found = os.stat(base)
        return found.st_mtime_ns, found.st_size

    for _ in range(100):
        now = stamp()
        if getattr(app, "library_copied", None) == now and os.path.exists(copied):
            break
        shutil.copyfile(base, copied)
        time.sleep(0.01)
        if stamp() == now:
            app.library_copied = now
            break
    library = sqlite3.connect("file:%s?immutable=1" % copied, uri=True)
    try:
        return library.execute(query, values).fetchall()
    finally:
        library.close()


def sha(value):
    return hashlib.sha256(value if isinstance(value, bytes) else repr(value).encode()).hexdigest()


def histories(app):
    """file name -> hash of all that the library has of its settings"""
    found = {}
    for imgid, name, *image in rows(
            app, "select id, filename, history_end, flags, change_timestamp from images order by id"):
        found[name] = sha((image, rows(app, "select num, module, operation, op_params, enabled,"
                                       " blendop_params, blendop_version, multi_priority, multi_name,"
                                       " multi_name_hand_edited from history where imgid = ?"
                                       " order by num", imgid),
                           rows(app, "select num, formid, form, name, version, points, points_count,"
                                " source from masks_history where imgid = ? order by num, formid",
                                imgid),
                           rows(app, "select basic_hash, auto_hash, current_hash from history_hash"
                                " where imgid = ?", imgid),
                           rows(app, "select version, iop_list from module_order where imgid = ?",
                                imgid)))
    return found


def contents(app):
    """darktable writes the .xmp of a photo that is opened for the first time once
    more a little later, with its attributes in any order"""
    return {os.path.basename(p): sha(sorted(l.strip(" />") for l in open(p)))
            for p in glob.glob(app.photos + "/*.xmp")}


def sidecars(app):
    return {os.path.basename(p): sha(open(p, "rb").read())
            for p in glob.glob(app.photos + "/*.xmp")}


def differ(a, b):
    """names only"""
    return sorted(n for n in set(a) | set(b) if a.get(n) != b.get(n))


def back_to(app, wanted, timeout=20):
    """histories() once they are the wanted ones, or at the end of the time: a
    thumbnail that is being made delays what the library writes on the disk"""
    end = time.time() + timeout
    while True:
        now = histories(app)
        if not set(differ(now, wanted)) - {"a_raw.cr2"} or time.time() > end:
            return now
        app.send("sleep 0.3")


def export(app, name):
    """the pixels of a photo with its .xmp"""
    out = os.path.join(app.home, "export.ppm")
    # darktable-cli does not write over a file, it takes another name
    if os.path.exists(out):
        os.unlink(out)
    path = os.path.join(app.photos, name)
    return app.export(path, path + ".xmp", "export")


def settled(app, timeout=60):
    """no .xmp waits to be written any more"""
    end = time.time() + timeout
    last = None
    while time.time() < end:
        now = sidecars(app)
        if now == last:
            return now
        last = now
        app.send("sleep 1")
    return last


def grid(app):
    if app.state()["view"] != "grid":
        app.send("show grid")
        app.wait(lambda s: s["view"] == "grid")
    app.send("sleep 0.3")


def open_first(app):
    grid(app)
    app.key("Home")
    app.send("show photo")
    app.send("ready")
    for _ in range(60):
        if app.state()["photo"] == 1:
            return
        app.key("Left")
        app.send("ready")
    raise AssertionError("the first photo does not open")


def copy(app, what):
    """sets the open photo and copies it"""
    app.send("tool reglages")
    app.send("ready")
    app.send("reglages-set " + what)
    app.send("ready")
    app.send("sleep 0.4")
    app.key("ctrl+shift+c")
    app.wait(lambda s: s["sheet"] == "copier")
    app.key("Return")
    app.wait(lambda s: not s["sheet"])
    app.send("ready")


def choose_all(app):
    grid(app)
    app.key("ctrl+a")
    return app.wait(lambda s: s["photos"] > 1)


def pasted(app, timeout=120):
    end = time.time() + timeout
    while versions(app)["pasting"] and time.time() < end:
        app.send("sleep 0.1")
    return not versions(app)["pasting"]


def close_messages(app):
    for _ in range(4):
        if not app.where("app-message-button"):
            break
        app.click_on("app-message-button")


def test_cinquante(app, check):
    open_first(app)
    copy(app, "exp 1 vib 30")
    state = choose_all(app)
    check.equal("50 photos are chosen", state["photos"], 50)
    check("the button of the grid can be used", app.where("app-selection-coller"))
    app.send("sleep 1")
    before, files = histories(app), settled(app)

    start = time.time()
    app.click_on("app-selection-coller")
    slowest = 0
    while versions(app)["pasting"] and time.time() - start < 200:
        asked = time.time()
        app.state()
        slowest = max(slowest, time.time() - asked)
        time.sleep(0.02)
    took = time.time() - start
    print("  50 photos in %.1f s, the slowest answer of the window %.0f ms" % (took, slowest * 1e3))
    check("the window answers meanwhile", slowest < 0.5, slowest)
    app.send("sleep 0.3")
    app.capture("colle")
    check("the end is said", "Réglages collés sur 50 photos" in app.send("text app-messages"),
          app.send("text app-messages"))
    after = histories(app)
    check.equal("49 other histories changed",
                len(set(differ(before, after)) - {"a_raw.cr2"}), 49)
    new_files = settled(app)
    check.equal("each has its .xmp", len(new_files), 50)
    exposure = rows(app, "select count(distinct imgid) from history where operation = 'exposure'"
                    " and enabled = 1")[0][0]
    check("the setting is on the 50", exposure == 50, exposure)

    app.key("ctrl+z")
    app.send("ready")
    app.send("sleep 0.5")
    now = back_to(app, before)
    check.equal("one undo: every history as before", differ(now, before), [])
    check.equal("one undo: every .xmp as before", differ(settled(app), files), [])
    app.capture("annule")

    app.key("ctrl+shift+z")
    app.send("ready")
    app.send("sleep 0.5")
    now = back_to(app, after)
    check.equal("one redo: every history", differ(now, after), [])
    redone = settled(app)
    check.equal("one redo: every .xmp", differ(redone, new_files), [])
    app.key("ctrl+z")
    app.send("sleep 0.5")
    now = back_to(app, before)
    check.equal("undone again", differ(now, before), [])
    check.equal("and the .xmp too", differ(settled(app), files), [])


def test_vite(app, check):
    """undone while the .xmp are still being written"""
    before, files = histories(app), contents(app)
    choose_all(app)
    app.key("ctrl+shift+v")
    pasted(app)
    app.key("ctrl+z")
    app.send("sleep 0.5")
    now = back_to(app, before)
    check.equal("every history as before", differ(now, before), [])
    settled(app)
    check.equal("every .xmp says the same", differ(contents(app), files), [])


def test_illisible(app, check):
    before = histories(app)
    broken = [os.path.join(app.photos, "photo_%02d.png" % i) for i in (10, 11)]
    kept = [open(p, "rb").read() for p in broken]
    open(broken[0], "wb").write(b"not a picture")
    os.unlink(broken[1])
    try:
        choose_all(app)
        app.key("ctrl+shift+v")
        check("the work ends", pasted(app))
        app.send("sleep 0.4")
        said = app.send("text app-messages")
        app.capture("illisible")
        check("the two are named", "photo_10.png" in said and "photo_11.png" in said, said)
        now = histories(app)
        check.equal("they did not change",
                    [now[n] == before[n] for n in ("photo_10.png", "photo_11.png")], [True, True])
        check.equal("the 47 others did", len(set(differ(now, before)) - {"a_raw.cr2"}), 47)
        app.key("ctrl+z")
        app.send("sleep 0.5")
        now = back_to(app, before)
        check.equal("undone", differ(now, before), [])
    finally:
        for path, data in zip(broken, kept):
            open(path, "wb").write(data)
    close_messages(app)


def test_clic_pendant_l_ouverture(app, check):
    """a click made as the sheet opens goes to the grid, that takes the keyboard"""
    grid(app)
    app.key("Home")
    app.key("ctrl+shift+c")
    app.wait(lambda s: s["sheet"] == "copier", 20)
    app.send("focus-behind")
    check.equal("the grid has the keyboard", app.state()["focus"], "GtkDrawingArea")
    app.key("Return")
    check.equal("Return still copies", app.wait(lambda s: not s["sheet"], 5)["sheet"], "")
    if app.state()["sheet"]:
        app.key("Escape")


def test_depuis_la_grille(app, check):
    """copied from the photo chosen in the grid, that is not opened"""
    grid(app)
    app.key("Home")
    app.send("sleep 0.3")
    before, files = histories(app), settled(app)
    app.key("ctrl+shift+c")
    state = app.wait(lambda s: s["sheet"] == "copier", 20)
    check.equal("the sheet opens", state["sheet"], "copier")
    check.equal("what was changed is chosen", versions(app)["copy_chosen"], ["Lumière", "Couleur"])
    # the light alone
    app.click_on("app-copier-3")
    app.key("Return")
    app.wait(lambda s: not s["sheet"])
    check.equal("copying changes nothing", differ(histories(app), before), [])
    check.equal("  and writes nothing", differ(settled(app), files), [])


def test_modifiee_depuis(app, check):
    """a photo changed after the paste keeps that work when the paste is undone"""
    before = histories(app)
    choose_all(app)
    app.key("ctrl+shift+v")
    pasted(app)
    app.send("sleep 0.5")
    colors = rows(app, "select count(*) from history where operation = 'colorbalancergb'"
                  " and multi_name = 'Couleur' and imgid > 1")[0][0]
    check.equal("only the section that was chosen", colors, 0)
    open_first(app)
    app.key("Right")
    app.send("ready")
    app.send("reglages-set con 50")
    app.send("ready")
    app.send("sleep 0.4")
    grid(app)
    changed = histories(app)["photo_01.png"]
    app.key("ctrl+z")
    app.send("sleep 0.8")
    now = histories(app)
    said = app.send("text app-messages")
    check.equal("the others are undone", differ(now, before), ["photo_01.png"])
    check.equal("this one is not touched", now["photo_01.png"], changed)
    check("and it is said", "1 photo a été modifiée depuis" in said, said)
    close_messages(app)
