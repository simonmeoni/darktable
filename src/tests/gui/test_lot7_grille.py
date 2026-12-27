"""lot 7, a preset on fifty photos of the grid, one of them damaged and one
that is gone."""

import glob
import hashlib
import os
import shutil
import sqlite3
import time

import app as gui
from test_lot7_fichiers import presets

APP = {"pictures": 0, "raw": False, "empty": True}
TABLES = {
    "history": "select * from history order by imgid, num",
    "order": "select * from module_order order by imgid",
    "photos": "select id, history_end, flags, change_timestamp from images order by id",
    "hashes": "select * from history_hash order by imgid",
    "tags": "select imgid, tagid from tagged_images order by 1, 2",
}


def everything(app):
    path = glob.glob(os.path.join(app.home, ".config", "**", "library.db"), recursive=True)[0]
    base = sqlite3.connect("file:%s?mode=ro" % path, uri=True, timeout=20)
    found = {name: base.execute(query).fetchall() for name, query in TABLES.items()}
    base.close()
    for path in sorted(glob.glob(os.path.join(app.photos, "*.xmp"))):
        with open(path, "rb") as f:
            found[os.path.basename(path)] = hashlib.sha256(f.read()).hexdigest()
    return found


def settled(app):
    before = None
    for _ in range(60):
        now = everything(app)
        if now == before:
            return now
        before = now
        app.send("sleep 0.7")
    raise AssertionError("it goes on writing")


def contents(app):
    """the lines of every .xmp: when darktable writes one again, the same
    attributes may come in another order"""
    found = {}
    for path in glob.glob(os.path.join(app.photos, "*.xmp")):
        with open(path, encoding="utf-8") as f:
            found[os.path.basename(path)] = sorted(line.strip().rstrip(">") for line in f)
    return found


def differences(a, b):
    return [k for k in sorted(set(a) | set(b)) if a.get(k) != b.get(k)]


def put(app, index):
    app.click_on("app-selection-preset")
    app.send("sleep 0.6")
    app.capture("menu")
    app.click_on("app-preset-menu-%d" % index)


def done(app):
    """waits for the end; the longest time the window took to answer"""
    longest, start = 0.0, time.time()
    while "Préréglage" not in app.send("text app-message") or "…" in app.send("text app-message"):
        now = time.time()
        app.state()
        longest = max(longest, time.time() - now)
        app.send("sleep 0.1")
        assert time.time() - start < 300, app.send("text app-message")
    return longest, app.send("text app-message")


def test_nothing_chosen(app, check):
    for i in range(46):
        gui._png(os.path.join(app.photos, "photo_%02d.png" % (i + 1)), 300, 200, i + 1)
    for name in ("raw_1.cr2", "raw_2.cr2"):
        shutil.copy(gui.RAW, os.path.join(app.photos, name))
    with open(os.path.join(app.photos, "coupee.cr2"), "wb") as f:
        f.write(open(gui.RAW, "rb").read(50000))
    shutil.copy(gui.RAW, os.path.join(app.photos, "partie.cr2"))
    app.quit()
    app.empty = False
    app.start()
    app.empty = True
    os.unlink(os.path.join(app.photos, "partie.cr2"))
    check("fifty photos", app.state()["count"] == 50, app.state()["count"])
    app.send("show grid")
    app.click_on("app-selection-preset")
    app.send("sleep 0.5")
    check("without a photo there is no menu", not app.where("app-preset-menu-0"))


def test_fifty(app, check):
    app.key("ctrl+a")
    app.send("sleep 0.5")
    virgin = settled(app)
    lines = contents(app)
    put(app, 0)
    longest, said = done(app)
    print("      %s, the window answers in %.2f s at most" % (said, longest))
    check("48 are done and two are said", "48 photos" in said and "2 n" in said, said)
    check("the window answers meanwhile", longest < 1.0, longest)
    app.send("sleep 1")
    app.capture("apres")
    first = settled(app)
    check("the 48 have changed", len([k for k in differences(virgin, first) if k.endswith(".xmp")]) >= 48,
          differences(virgin, first))
    app.key("ctrl+z")
    app.send("sleep 1")
    back = settled(app)
    check("one undo: the library is as before", not [k for k in differences(virgin, back)
                                                     if k in TABLES], differences(virgin, back))
    now = contents(app)
    check("and what every .xmp says", len(now) == 50 and now == lines, differences(lines, now))
    app.key("ctrl+shift+z")
    app.send("sleep 1")
    again = settled(app)
    check("redo: the library and every .xmp", again == first, differences(again, first)[:5])

    app.send("sleep 6")
    put(app, 1)
    app.send("sleep 1")
    done(app)
    second = settled(app)
    check("another preset over it", second["history"] != first["history"])
    app.key("ctrl+z")
    app.send("sleep 1")
    back = settled(app)
    check("one undo: the library and every .xmp are as before", back == first,
          differences(back, first)[:5])
    log = app.send("log")
    check("darktable says nothing more than of the two bad files",
          "erreur" not in log.lower() and "error" not in log.lower(), log)
