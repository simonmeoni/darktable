"""lot 10, photos whose names are those darktable gives to its duplicates.

The sidecar of the version 1 of scan.png would be scan_01.png.xmp, that is the
one of the photo scan_01.png: film scans are named like that.
"""

import glob
import importlib.util
import os
import re
import shutil
import sqlite3

import app as gui


def _load(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(gui.HERE, "test_%s.py" % name))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


_coller, _exclus, _versions = _load("lot10_coller"), _load("lot10_exclus"), _load("lot10_versions")
rows, grid, settled, show = _coller.rows, _coller.grid, _coller.settled, _exclus.show
values, change, names, press = (_versions.values, _versions.change, _versions.names,
                                _versions.press)

APP = {"pictures": 0, "raw": False,
       "names": ("scan.png", "scan_01.png", "scan_002.png", "SCAN_03.PNG", "scan_05.jpg", "z.png")}


def panel(app, name):
    show(app, name)
    app.send("tool versions")
    app.send("ready")
    app.send("sleep 0.3")


def save(app, name, what):
    show(app, name)
    change(app, what)
    panel(app, name)
    press(app, "app-version-enregistrer")


def versions_of(app, name):
    """number, name, hidden"""
    return rows(app, "select version, (select value from meta_data where id = i.id and value <> '0'"
                " and value <> '-0'), flags & 256 <> 0 from images i where filename = ? and version > 0"
                " and exists (select 1 from meta_data where id = i.id) order by version", name)


def marked(app, name):
    """what the row of the photo itself took from a version"""
    return rows(app, "select value from meta_data where id in (select id from images where"
                " filename = ? and version = 0)", name)


def content(app, name):
    path = os.path.join(app.photos, name)
    if not os.path.exists(path):
        return None
    with open(path) as f:
        return f.read()


def owner(app, name):
    found = re.search(r'DerivedFrom="([^"]*)"', content(app, name) or "")
    return found and found.group(1)


def light(app, name):
    show(app, name)
    now = values(app)
    return now["exp"], now["con"], now["vib"]


def again(app, *files, library=False):
    """the folder is opened again, with new files, in an other library"""
    grid(app)
    settled(app)
    app.quit()
    for source, name, text in files:
        shutil.copy(os.path.join(app.photos, source), os.path.join(app.photos, name))
        if text:
            with open(os.path.join(app.photos, name + ".xmp"), "w") as f:
                f.write(text)
    if library:
        for path in glob.glob(app.home + "/.config/*/*.db*"):
            os.unlink(path)
    app.start()
    app.send("sleep 2")
    settled(app)


def test_deja_la(app, check):
    # the .xmp of a photo that is not there any more is not ours either
    with open(os.path.join(app.photos, "scan_04.png.xmp"), "w") as f:
        f.write("someone's")
    show(app, "scan_01.png")
    change(app, "exp 1 con 33")
    show(app, "scan_002.png")
    change(app, "exp 0.5")
    grid(app)
    before = settled(app)
    show(app, "scan.png")
    change(app, "vib 44")
    settled(app)
    before["scan.png.xmp"] = _coller.sidecars(app)["scan.png.xmp"]
    panel(app, "scan.png")
    press(app, "app-version-enregistrer")
    after = settled(app)
    check.equal("no .xmp but its own is written", _coller.differ(before, after), ["scan_05.png.xmp"])
    check.equal("that is of scan.png", owner(app, "scan_05.png.xmp"), "scan.png")
    check.equal("scan_01.png keeps its own", owner(app, "scan_01.png.xmp"), "scan_01.png")
    press(app, "app-version-supprimer-0")
    check.equal("deleting it leaves the others", _coller.differ(before, settled(app)), [])
    _versions.undo(app)
    check.equal("undone", names(app), ["Version 1"])
    check.equal("the neighbor has its settings", light(app, "scan_01.png"), (1, 33, 0))
    check.equal("all are in the grid", app.state()["count"], 6)


def test_arrivee_apres(app, check):
    """a neighbor is copied into the folder once the version is there"""
    save(app, "z.png", "vib 20")
    check.equal("the version has the first number", owner(app, "z_01.png.xmp"), "z.png")
    again(app, ("scan.png", "z_01.png", None))
    app.capture("arrivee")
    check.equal("it is in the library, as a photo", rows(
        app, "select version, flags & 256 from images where filename = 'z_01.png'"), [(0, 0)])
    check.equal("nothing of the version on it", marked(app, "z_01.png"), [])
    check.equal("  nor its settings", light(app, "z_01.png"), (0, 0, 0))
    check("the .xmp of that name is its own", owner(app, "z_01.png.xmp") in (None, "z_01.png"),
          owner(app, "z_01.png.xmp"))
    check.equal("the version has another number", versions_of(app, "z.png"), [(2, "Version 1", 1)])
    check.equal("  and its .xmp", owner(app, "z_02.png.xmp"), "z.png")
    panel(app, "z.png")
    check.equal("the version is there", names(app), ["Version 1"])
    change(app, "vib 0")
    panel(app, "z.png")
    press(app, "app-version-revenir-0")
    check.equal("with its settings", values(app)["vib"], 20)


def test_arrivee_avec_xmp(app, check):
    """and with the settings it had elsewhere, over the .xmp of the version"""
    own = content(app, "scan_01.png.xmp").replace('"scan_01.png"', '"z_02.png"')
    again(app, ("scan_01.png", "z_02.png", own))
    check.equal("it has its own settings", light(app, "z_02.png"), (1, 33, 0))
    check("  and .xmp", "app_version_of" not in (content(app, "z_02.png.xmp") or "app_version_of"))
    check.equal("the version has another number", versions_of(app, "z.png"), [(3, "Version 1", 1)])
    change(app, "exp 0.8")
    grid(app)
    panel(app, "z.png")
    press(app, "app-version-supprimer-0")
    check("deleting the version leaves it", owner(app, "z_02.png.xmp") == "z_02.png")
    check("  and its own is gone", content(app, "z_03.png.xmp") is None)
    again(app)
    check.equal("still there", light(app, "z_02.png"), (0.8, 33, 0))


def test_autre_bibliotheque(app, check):
    """all the folder in a library that never saw it"""
    save(app, "z.png", "vib 60")
    again(app, ("scan.png", "z_04.png", None), library=True)
    check.equal("scan_01.png", light(app, "scan_01.png"), (1, 33, 0))
    check.equal("z_02.png", light(app, "z_02.png"), (0.8, 33, 0))
    check.equal("the one that came last", light(app, "z_04.png"), (0, 0, 0))
    panel(app, "scan.png")
    check.equal("the version of scan.png", names(app), ["Version 1"])
    panel(app, "z.png")
    check.equal("the version of z.png", names(app), ["Version 1"])
    press(app, "app-version-revenir-0")
    check.equal("  has its settings", values(app)["vib"], 60)


def test_sans_xmp(app, check):
    """the photo has no .xmp but its version has: darktable takes the first it finds"""
    save(app, "scan_002.png", "exp -1")
    grid(app)
    settled(app)
    app.quit()
    os.unlink(os.path.join(app.photos, "scan_002.png.xmp"))
    app.start()
    again(app, library=True)
    found = rows(app, "select version from images where filename = 'scan_002.png' and flags & 256 = 0")
    check.equal("the photo is in the library, once", found, [(0,)])
    panel(app, "scan_002.png")
    check.equal("with its version", names(app), ["Version 1"])


def test_cent(app, check):
    """more versions than two digits"""
    save(app, "scan_01.png", "exp 0.2")
    number = versions_of(app, "scan_01.png")[-1][0]
    grid(app)
    settled(app)
    app.quit()
    base = glob.glob(app.home + "/.config/*/library.db")[0]
    library = sqlite3.connect(base)
    library.execute("update images set version = 99, max_version = 99 where filename = 'scan_01.png'"
                    " and version = ?", (number,))
    library.commit()
    library.close()
    os.rename(os.path.join(app.photos, "scan_01_%02d.png.xmp" % number),
              os.path.join(app.photos, "scan_01_99.png.xmp"))
    app.start()
    app.send("sleep 1")
    for i in range(2):
        save(app, "scan_01.png", "exp 0.%d" % (3 + i))
    settled(app)
    check.equal("the numbers go on", [v[0] for v in versions_of(app, "scan_01.png")], [99, 100, 101])
    check.equal("the .xmp too", owner(app, "scan_01_101.png.xmp"), "scan_01.png")
    again(app, library=True)
    panel(app, "scan_01.png")
    check.equal("all are read again", len(names(app)), 3)
    press(app, "app-version-supprimer-2")
    check("deleted", content(app, "scan_01_101.png.xmp") is None)


def test_retiree(app, check):
    """a photo and its version leave the library, not the neighbors"""
    save(app, "scan_05.jpg", "exp 0.4")
    grid(app)
    others = ("select filename from images where version = 0 and filename <> 'scan_05.jpg'"
              " order by filename")
    before = rows(app, others)
    files = settled(app)
    imgid = rows(app, "select id from images where filename = 'scan_05.jpg' and version = 0")[0][0]
    app.quit()
    library = sqlite3.connect(glob.glob(app.home + "/.config/*/library.db")[0])
    library.execute("pragma foreign_keys = on")
    library.execute("update images set group_id = id")
    library.execute("delete from images where id = ?", (imgid,))
    library.commit()
    library.close()
    app.empty = True
    app.start()
    app.send("sleep 1.5")
    check.equal("the version left too", rows(
        app, "select version from images where filename = 'scan_05.jpg'"), [])
    check.equal("the others stay", rows(app, others), before)
    check.equal("no file is touched", _coller.differ(files, _coller.sidecars(app)), [])
    app.empty = False
    again(app)
    panel(app, "scan_05.jpg")
    check.equal("it comes back with its version", names(app), ["Version 1"])
