"""lot 10, the versions of a photo and the history of the session."""

import glob
import importlib.util
import os
import re
import shutil
import sqlite3
import subprocess

import app as gui

_spec = importlib.util.spec_from_file_location("lot10_coller",
                                               os.path.join(gui.HERE, "test_lot10_coller.py"))
_coller = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_coller)
versions, rows, grid, differ, histories = (_coller.versions, _coller.rows, _coller.grid,
                                           _coller.differ, _coller.histories)

APP = {"pictures": 3}
ENGLISH = re.compile(r"\b(the|version of|duplicate|history|original image|delete|undo|show|preset)\b",
                     re.I)


def values(app):
    app.send("ready")
    return app.state()["tools"]["reglages"]["reglages"]["values"]


def change(app, what):
    app.send("reglages-set " + what)
    app.send("ready")
    app.send("sleep 0.4")


def names(app):
    return [v["name"] for v in versions(app)["versions"]]


def picture(app):
    app.send("ready")
    app.send("reglages-save")
    return _coller.export(app, "a_raw.cr2")


def press(app, name):
    app.click_on(name)
    app.send("ready")
    app.send("sleep 0.6")


def undo(app):
    app.key("ctrl+z")
    app.send("ready")
    app.send("sleep 0.4")


def open_photo(app):
    grid(app)
    app.key("Home")
    app.send("show photo")
    app.send("ready")
    while app.state()["photo"] != 1:
        app.key("Left")
        app.send("ready")
    # so that its values are read
    app.send("tool reglages")
    app.send("ready")
    app.send("tool versions")
    app.send("ready")
    app.send("sleep 0.3")


def test_enregistrer(app, check):
    open_photo(app)
    check.equal("none at first", names(app), [])
    check("nothing in the history yet", "Rien encore." in app.send("text app-versions-historique"),
          app.send("text app-versions-historique"))
    change(app, "exp 1 vib 30")
    before = app.state()["history_hash"]
    press(app, "app-version-enregistrer")
    check.equal("the first one has its number", names(app), ["Version 1"])
    check.equal("the photo is not touched", app.state()["history_hash"], before)
    check("said", "Version enregistrée" in app.send("text app-messages"))
    change(app, "exp -1 con 20")
    press(app, "app-version-enregistrer")
    check.equal("the second", names(app), ["Version 1", "Version 2"])
    app.capture("deux")
    undo(app)
    check.equal("saving is undone", names(app), ["Version 1"])
    app.key("ctrl+shift+z")
    app.send("sleep 0.4")
    check.equal("and redone", names(app), ["Version 1", "Version 2"])
    grid(app)
    app.send("sleep 0.5")
    check.equal("one photo in the grid", app.state()["count"], 4)


def test_revenir(app, check):
    open_photo(app)
    now, start = picture(app), values(app)
    press(app, "app-version-revenir-0")
    found = values(app)
    check("the settings of the version", (found["exp"], found["vib"], found["con"]) == (1, 30, 0),
          found)
    check.equal("the step says it", versions(app)["steps"][0], "Retour à Version 1")
    check.equal("the versions stay", names(app), ["Version 1", "Version 2"])
    undo(app)
    check.equal("one undo: the values", values(app), start)
    check("  and the pixels", picture(app) == now)
    app.key("ctrl+shift+z")
    check("redo", values(app)["exp"] == 1, values(app)["exp"])
    undo(app)
    press(app, "app-version-originale")
    found = values(app)
    check("the original", found["exp"] == 0 and found["vib"] == 0 and found["con"] == 0, found)
    check.equal("the step says it", versions(app)["steps"][0], "Retour à l’original")
    undo(app)
    check("undone to the pixel", picture(app) == now)


def test_renommer(app, check):
    open_photo(app)
    app.click_on("app-version-nom-1")
    app.key("ctrl+a")
    app.xdotool("type", "--", "Tirage & <ciel>")
    app.key("Return")
    app.send("sleep 0.5")
    check.equal("the name", names(app), ["Version 1", "Tirage & <ciel>"])
    check("said", "Version renommée" in app.send("text app-messages"))
    undo(app)
    check.equal("undone", names(app), ["Version 1", "Version 2"])
    app.key("ctrl+shift+z")
    app.send("sleep 0.4")
    app.click_on("app-version-nom-1")
    app.key("ctrl+a")
    app.xdotool("type", "--", "non")
    app.key("Escape")
    app.send("sleep 0.4")
    check.equal("Escape keeps the old one", names(app), ["Version 1", "Tirage & <ciel>"])
    app.click_on("app-version-nom-1")
    app.key("ctrl+a", "BackSpace", "Return")
    app.send("sleep 0.4")
    check.equal("no empty name", names(app), ["Version 1", "Tirage & <ciel>"])
    app.capture("renommee")


def test_comparer(app, check):
    open_photo(app)
    before = app.state()["history_hash"]
    app.click_on("app-version-comparer-0")
    for _ in range(100):
        if versions(app)["compare_ready"]:
            break
        app.send("sleep 0.1")
    check("it comes", versions(app)["compare_ready"])
    app.send("sleep 0.3")
    app.move(700, 3)
    app.capture("compare")
    x, y, width, height = app.state()["shown"]
    split = app.pixels("compare", int(x) + 30, int(y) + int(height) // 2, int(width) - 60, 1)
    # the line follows the mouse
    zone = app.state()["zones"]["photo"]
    middle = zone[0] + zone[2] // 2
    app.drag(middle, zone[1] + zone[3] // 2, middle + 200, zone[1] + zone[3] // 2)
    app.send("sleep 0.3")
    moved = app.pixels("compare2", int(x) + 30, int(y) + int(height) // 2, int(width) - 60, 1)
    at = middle - int(x) - 30
    check("the version is on the left, the photo on the right",
          sum(map(sum, split[at + 20:at + 180])) != sum(map(sum, moved[at + 20:at + 180])))
    check("the left did not change", split[:at - 40] == moved[:at - 40])
    check.equal("the photo did not change", app.state()["history_hash"], before)
    app.key("z")
    app.send("ready")
    for _ in range(100):
        app.send("sleep 0.1")
        if versions(app)["compare_ready"]:
            break
    app.send("sleep 0.5")
    app.capture("compare-zoom")
    app.key("z")
    app.send("ready")
    app.key("Escape")
    app.send("sleep 0.3")
    check.equal("Escape ends it", versions(app)["compared"], 0)
    app.click_on("app-version-comparer-0")
    app.send("sleep 0.5")
    app.key("y")
    app.send("sleep 0.5")
    check("before / after takes its place",
          versions(app)["compared"] == 0 and app.state()["before_after"])
    app.click_on("app-version-comparer-0")
    app.send("sleep 0.5")
    check("and the other way", versions(app)["compared"] and not app.state()["before_after"])
    app.click_on("app-version-comparer-0")
    app.send("sleep 0.3")
    check.equal("the same button ends it", versions(app)["compared"], 0)


def test_historique(app, check):
    open_photo(app)
    app.key("Right")
    app.send("ready")
    open_photo(app)
    change(app, "exp 0.5")
    first = picture(app)
    change(app, "vib 40")
    change(app, "tmp 7000")
    last = picture(app)
    steps = versions(app)["steps"]
    check.equal("the steps have our words", steps[:3], ["Balance des blancs", "Vibrance", "Exposition"])
    said = app.send("text app-versions-historique")
    check("the last one is marked", "dernière" in said, said)
    app.capture("historique")
    press(app, "app-etape-2")
    check("a click goes there", picture(app) == first)
    check.equal("the list stays", versions(app)["steps"], steps)
    check.equal("the mark moves", versions(app)["step"], 2)
    app.capture("historique-avant")
    undo(app)
    check("one undo comes back", picture(app) == last)
    check.equal("  and the mark", versions(app)["step"], 0)
    undo(app)
    check.equal("the undo before goes to the step before", versions(app)["step"], 1)
    app.key("ctrl+shift+z")
    app.send("ready")
    for _ in range(3):
        undo(app)


def test_supprimer(app, check):
    open_photo(app)
    before = picture(app)
    sidecars = len(glob.glob(app.photos + "/a_raw_*.xmp"))
    check.equal("one .xmp by version", sidecars, 2)
    press(app, "app-version-supprimer-0")
    check.equal("gone", names(app), ["Tirage & <ciel>"])
    check("the photo is not touched", picture(app) == before)
    check.equal("  nor its file", os.path.exists(os.path.join(app.photos, "a_raw.cr2")), True)
    undo(app)
    check.equal("undone", names(app), ["Version 1", "Tirage & <ciel>"])
    press(app, "app-version-revenir-0")
    check("it still has its settings", values(app)["vib"] == 30, values(app)["vib"])
    undo(app)
    press(app, "app-version-supprimer-0")


def test_francais(app, check):
    open_photo(app)
    app.send("sheet raccourcis")
    app.send("sleep 0.4")
    app.capture("raccourcis")
    app.key("Escape")
    app.wait(lambda s: not s["sheet"])
    said = " ".join(app.send("text " + zone) for zone in ("app-versions-historique",))
    app.key("ctrl+shift+c")
    app.wait(lambda s: s["sheet"] == "copier")
    said += app.send("text app-sheet-copier")
    app.key("Escape")
    app.wait(lambda s: not s["sheet"])
    check("no English", not ENGLISH.search(said), said)


def test_quitter(app, check):
    open_photo(app)
    before = picture(app)
    check.equal("a clean end", app.quit(), 0)
    app.start()
    app.send("sleep 0.5")
    check.equal("one photo in the grid", app.state()["count"], 4)
    open_photo(app)
    check.equal("the version is there", names(app), ["Tirage & <ciel>"])
    left = rows(app, "select count(*) from images where filename = 'a_raw.cr2'")[0][0]
    check.equal("the deleted one left the library", left, 2)
    check.equal("  and its .xmp", len(glob.glob(app.photos + "/a_raw_*.xmp")), 1)
    check("the photo is the same", picture(app) == before)
    press(app, "app-version-revenir-0")
    check("its settings", values(app)["con"] == 20 and values(app)["exp"] == -1, values(app))
    undo(app)


def test_autre_bibliotheque(app, check):
    """the folder imported again by a library that never saw it"""
    app.quit()
    base = glob.glob(app.home + "/.config/*/library.db")[0]
    kept = sorted(glob.glob(os.path.dirname(base) + "/*.db"))
    for path in kept:
        os.rename(path, path + ".kept")
    app.start()
    app.send("sleep 1.5")
    check.equal("one photo in the grid", app.state()["count"], 4)
    open_photo(app)
    check.equal("the version is there", names(app), ["Tirage & <ciel>"])
    app.capture("reimportee")
    grid(app)
    app.send("sleep 0.5")
    shown = rows(app, "select count(*) from images where flags & 256 = 0")[0][0]
    check.equal("the library shows four", shown, 4)
    app.quit()
    for path in kept:
        for new in glob.glob(path + "*"):
            if not new.endswith(".kept"):
                os.unlink(new)
        os.rename(path + ".kept", path)
    app.start()


def test_darktable_5_8(app, check):
    """APP_GUI_DARKTABLE_580: the darktable-cli of the original 5.8.0"""
    old = os.environ.get("APP_GUI_DARKTABLE_580")
    if not old:
        print("  skipped: APP_GUI_DARKTABLE_580 is not set")
        return
    open_photo(app)
    raw = os.path.join(app.photos, "a_raw.cr2")
    found = {}
    for which, cli in (("5.8.0", old), ("ours", app.darktable + "-cli")):
        for xmp in (raw + ".xmp", glob.glob(app.photos + "/a_raw_*.xmp")[0]):
            out = os.path.join(app.home, "vu.ppm")
            if os.path.exists(out):
                os.unlink(out)
            subprocess.run([cli, raw, xmp, out, "--width", "600", "--core", "--disable-opencl",
                            "--library", ":memory:", "--configdir", app.home + "/vieux",
                            "--cachedir", app.home + "/vieux"], env=app.env, check=True,
                           capture_output=True)
            with open(out, "rb") as f:
                found[which, os.path.basename(xmp)] = f.read()
    for name in {k[1] for k in found}:
        check("%s: the same pixels in 5.8.0" % name, found["5.8.0", name] == found["ours", name])
    # its number, and that of the library, say that 5.8.0 can open it
    base = glob.glob(app.home + "/.config/*/library.db")[0]
    rows(app, "select 1")
    library = sqlite3.connect(app.home + "/library-copy.db")
    check.equal("the version of the database", library.execute(
        "select value from db_info where key = 'version'").fetchone()[0], "57")
    # and it does open it, a copy of it
    os.makedirs(app.home + "/copie", exist_ok=True)
    copied = sqlite3.connect(app.home + "/copie/library.db")
    library.backup(copied)
    copied.close()
    shutil.copy(os.path.join(os.path.dirname(base), "data.db"), app.home + "/copie/data.db")
    subprocess.run([old, raw, raw + ".xmp", app.home + "/copie/vu.ppm", "--width", "200", "--core",
                    "--disable-opencl", "--library", app.home + "/copie/library.db", "--configdir",
                    app.home + "/copie", "--cachedir", app.home + "/copie"], env=app.env,
                   check=True, capture_output=True)
    copied = sqlite3.connect(app.home + "/copie/library.db")
    # the import of the photo shows the version there, as a duplicate: ours hides
    # it again (test_autre_bibliotheque)
    kept = "select filename, version from images order by filename, version"
    check.equal("5.8.0 opened it and kept the versions", copied.execute(kept).fetchall(),
                library.execute(kept).fetchall())
    copied.close()
    check.equal("the library is whole", library.execute("pragma integrity_check").fetchone()[0], "ok")
    library.close()

    # and back: ours on the library that 5.8.0 leaves
    before, there, count = picture(app), names(app), app.state()["count"]
    app.quit()
    for name in ("library.db", "data.db"):
        shutil.copy(app.home + "/copie/" + name, os.path.join(os.path.dirname(base), name))
    app.start()
    app.send("sleep 1.5")
    check.equal("back from 5.8.0: one photo in the grid", app.state()["count"], count)
    open_photo(app)
    check.equal("  its versions", names(app), there)
    check("  its pixels", picture(app) == before)
