"""lot 9, what must never be said nor done about a card."""

import glob
import importlib.util
import os
import shutil
import signal
import subprocess
import time

import app as gui

_spec = importlib.util.spec_from_file_location("lot9_import", os.path.join(gui.HERE, "test_lot9_import.py"))
_base = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_base)
files, rows, importer, until, click_cell = (_base.files, _base.rows, _base.importer, _base.until,
                                            _base.click_cell)

APP = {"pictures": 0, "raw": False, "empty": True}


def make(app, card, names, seed=1):
    """photos on a card, whose folders are given with the names"""
    top = os.path.join(app.home, "disks", card)
    for i, name in enumerate(names):
        path = os.path.join(top, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        gui._png(path, 300, 200, seed + i)
        os.utime(path, (1700000000 + 60 * i, 1700000000 + 60 * i))
    return top


def open_source(app, folder, cells):
    if app.state()["sheet"] != "importer":
        app.click_on("app-tool-importer")
    app.send("importer source " + folder)
    return until(app, lambda s: not s["scanning"] and len(s["cells"]) == cells)


def to(app, folder):
    app.click_on("app-import-to")
    app.key("ctrl+a")
    app.xdotool("type", folder)
    app.send("sleep 0.2")


def go(app):
    app.click_on("app-import-go")
    state = until(app, lambda s: s["phase"] not in ("none", "running"))
    app.send("sleep 0.3")
    return state


def close(app):
    while app.state()["sheet"]:
        app.key("Escape")
        app.send("sleep 0.2")


def test_unreadable_folder(app, check):
    card = make(app, "TROU", ["DCIM/100A/A1.PNG", "DCIM/100A/A2.PNG", "DCIM/200BAD/A3.PNG"])
    os.symlink("nowhere", os.path.join(card, "DCIM", "100A", "A4.PNG"))
    library = os.path.join(gui.HERE, "bad_disk.c")
    bad = os.path.join(app.home, "bad_disk.so")
    subprocess.run(["cc", "-shared", "-fPIC", "-o", bad, library, "-ldl"], check=True)
    app.quit()
    os.environ.update(LD_PRELOAD=bad, BAD_DIR="200BAD")
    try:
        app.start({"app/import_disks": os.path.join(app.home, "disks")})
    finally:
        del os.environ["LD_PRELOAD"], os.environ["BAD_DIR"]
    open_source(app, card, 2)
    to(app, "trou")
    state = go(app)
    check.equal("what can be read is copied", (state["phase"], state["done"]), ("finished", 2))
    check("the card may not go", "éjecter" not in state["text"], state["text"])
    detail = importer(app)["detail"]
    check("the folder is named", "DCIM/200BAD" in detail, detail)
    check("and the file", "A4.PNG" in detail, detail)
    app.capture("dossier-illisible")
    close(app)
    app.quit()
    app.start({"app/import_disks": os.path.join(app.home, "disks")})


def test_known_are_compared(app, check):
    names = ["DCIM/1/K%d.PNG" % i for i in range(1, 5)]
    card = make(app, "CONNUE", names, 20)
    open_source(app, card, 4)
    to(app, "connue")
    state = go(app)
    check("first import: the card may go", "éjecter" in state["text"], state["text"])
    close(app)
    folder = os.path.join(app.home, "Pictures", "connue")
    # as a failing disk does it: same name, date and size
    rotten, removed = os.path.join(folder, "K1.PNG"), os.path.join(folder, "K2.PNG")
    stat = os.stat(rotten)
    with open(rotten, "r+b") as f:
        f.seek(100)
        f.write(b"rot")
    os.utime(rotten, (stat.st_atime, stat.st_mtime))
    make(app, "CONNUE", ["DCIM/1/K5.PNG"], 30)
    before, spoiled = files(card), files(folder)["K1.PNG"]
    state = open_source(app, card, 5)
    check.equal("greyed ones", [c["known"] for c in state["cells"]], [True] * 4 + [False])
    os.unlink(removed)
    to(app, "connue2")
    state = go(app)
    check.equal("the new one is copied", (state["phase"], state["done"]), ("finished", 1))
    check("the card may not go", "éjecter" not in state["text"], state["text"])
    detail = importer(app)["detail"]
    check("both are named", "K1.PNG" in detail and "K2.PNG" in detail and "K3" not in detail, detail)
    app.capture("connues-douteuses")
    app.click_on("app-import-cancel")
    state = until(app, lambda s: s["phase"] == "none" and not s["scanning"] and len(s["cells"]) == 5)
    check.equal("they can be imported now", [c["name"] for c in state["cells"] if c["chosen"]],
                ["K1.PNG", "K2.PNG"])
    to(app, "connue")
    state = go(app)
    check.equal("and are", (state["phase"], state["done"]), ("finished", 2))
    check("then the card may go", "éjecter" in state["text"], state["text"])
    now = files(folder)
    check.equal("the spoiled file is not written to", now["K1.PNG"], spoiled)
    check.equal("the good one is beside it", now.get("K1_1.PNG", [0])[0], before["DCIM/1/K1.PNG"][0])
    check.equal("the card is unchanged", files(card), before)
    close(app)


def test_tick_a_known_one(app, check):
    card = os.path.join(app.home, "disks", "CONNUE")
    state = open_source(app, card, 5)
    check.equal("all known", [c["known"] for c in state["cells"]], [True] * 5)
    click_cell(app, "K3.PNG")
    check.equal("one is ticked all the same", importer(app)["chosen"], 1)
    app.capture("connue-cochee")
    app.key("ctrl+a")
    check.equal("not by Cmd A", importer(app)["chosen"], 1)
    to(app, "encore")
    state = go(app)
    check.equal("and copied", (state["phase"], state["done"]), ("finished", 1))
    check.equal("same content", files(os.path.join(app.home, "Pictures", "encore"))["K3.PNG"],
                files(card)["DCIM/1/K3.PNG"])
    close(app)


def test_nothing_on_a_card(app, check):
    plain = make(app, "SANSDCIM", ["MISC/P1.PNG", "MISC/P2.PNG"], 40)
    card = make(app, "LIEN", ["DCIM/1/L1.PNG"], 50)
    link = os.path.join(app.home, "raccourci")
    os.symlink(os.path.join(card, "DCIM", "1"), link)
    for what, folder, cells in (("a card without DCIM", plain, 2), ("a link to a card", link, 1)):
        open_source(app, folder, cells)
        check.equal("%s: copies only" % what, importer(app)["in_place"], False)
        to(app, folder + "/x")
        check("%s: not onto it" % what, app.send("text app-import-problem") != "")
    app.capture("sans-dcim")
    small = os.path.join(app.home, "lecture")
    os.mkdir(small)
    if not subprocess.run(["mount", "-t", "tmpfs", "tmpfs", small], capture_output=True).returncode:
        try:
            gui._png(small + "/R1.PNG", 300, 200, 60)
            subprocess.run(["mount", "-o", "remount,ro", small], check=True)
            open_source(app, small, 1)
            check.equal("a read-only disk: copies only", importer(app)["in_place"], False)
        finally:
            open_source(app, plain, 2)
            subprocess.run(["umount", "-l", small])
    folder = os.path.join(app.home, "ordinaire")
    os.makedirs(folder)
    gui._png(folder + "/O1.PNG", 300, 200, 61)
    open_source(app, folder, 1)
    check.equal("an ordinary folder may stay", importer(app)["in_place"], True)
    close(app)


def test_leftovers(app, check):
    card = make(app, "TUEE", ["DCIM/1/T1.PNG"], 70)
    with open(os.path.join(card, "DCIM", "1", "T2.PNG"), "wb") as f:
        f.write(os.urandom(400 << 20))
    target = os.path.join(app.home, "Pictures", "tuee")
    os.makedirs(target)
    theirs = {".T2.PNG.0.import": b"theirs", ".T9.PNG.0123456789abcdef.import": b"theirs too"}
    for name, content in theirs.items():
        with open(os.path.join(target, name), "wb") as f:
            f.write(content)
    open_source(app, card, 2)
    to(app, "tuee")
    app.click_on("app-import-go")
    end = time.time() + 20
    ours = []
    while time.time() < end and not ours:
        ours = [n for n in os.listdir(target) if n.startswith(".T2") and n not in theirs
                and os.path.getsize(os.path.join(target, n))]
    app.process.send_signal(signal.SIGKILL)
    app.process.wait()
    check.equal("killed while it wrote", len(ours), 1)
    app.start({"app/import_disks": os.path.join(app.home, "disks")})
    open_source(app, card, 2)
    to(app, "tuee")
    state = go(app)
    # T2 is noise: copied as it is, but not a photo
    left = sorted(n for n in os.listdir(target) if n.startswith("."))
    check.equal("ours is gone, never those of others", left, sorted(theirs))
    check.equal("whole copies", {k: v for k, v in files(target).items() if k in ("T1.PNG", "T2.PNG")},
                {os.path.basename(k): v for k, v in files(card).items()})
    close(app)


def history(app):
    """all that a preset changes, photo by photo"""
    return (rows(app, "select id, history_end, flags, change_timestamp from images order by id"),
            rows(app, "select * from history order by imgid, num"),
            rows(app, "select * from module_order order by imgid"),
            rows(app, "select imgid, tagid from tagged_images order by imgid, tagid"),
            rows(app, "select imgid, basic_hash, auto_hash, current_hash from history_hash order by imgid"))


def settled(app):
    """once the thumbnails have written what they write"""
    before = None
    for _ in range(40):
        now = history(app)
        if now == before:
            return now
        before = now
        app.send("sleep 0.5")
    return before


def test_preset_undo(app, check):
    card = make(app, "PRESET", ["DCIM/1/P%d.PNG" % i for i in range(3)], 80)
    for name in ("Q1.CR2", "Q2.CR2"):
        shutil.copy(gui.RAW, os.path.join(card, "DCIM", "1", name))
    app.quit()
    config = os.path.dirname(glob.glob(app.home + "/.config/*/library.db")[0])
    with open(os.path.join(config, "luarc"), "w") as f:
        f.write('dt = require "darktable"\ndt.styles.import("%s/doux.dtstyle")\n' % gui.HERE)
    app.start({"app/import_disks": os.path.join(app.home, "disks")})
    app.send("sleep 1")
    old = {r[0] for r in rows(app, "select id from images")}
    styled = ("select t.imgid from tagged_images t where t.tagid = %s order by 1")
    open_source(app, card, 5)
    to(app, "preset")
    app.click_on("app-import-preset")
    app.key("Down", "Return")
    app.send("sleep 0.3")
    state = go(app)
    check.equal("imported", state["done"], 5)
    app.click_on("app-import-go")
    app.wait(lambda s: s["count"] == 5)
    app.send("ready")
    with_preset = settled(app)
    tag = rows(app, "select id from tags where name = 'darktable|style|Portraits|Doux'", "data.db")[0][0]
    new = [r[0] for r in rows(app, "select id from images") if r[0] not in old]
    check.equal("the preset is on each", [r[0] for r in rows(app, styled % tag)], sorted(new))
    for turn in ("once", "again"):
        app.key("ctrl+z")
        app.send("ready")
        without = settled(app)
        check.equal("one Cmd Z, %s: off all of them" % turn, rows(app, styled % tag), [])
        check.equal("the photos stay", len(rows(app, "select id from images")), len(old) + 5)
        # those of the other tests were imported without a preset
        check.equal("they are as without a preset", [r[3] is None for r in without[0] if r[0] in new],
                    [r[3] is None for r in without[0] if r[0] in old][:1] * 5)
        app.key("ctrl+shift+z")
        app.send("ready")
        for what, found, expected in zip(("photos", "history", "order", "tags", "hashes"),
                                         settled(app), with_preset):
            check("redo, %s: same %s" % (turn, what), found == expected,
                  [(a, b) for a, b in zip(found, expected) if a != b][:2] or (len(found), len(expected)))
    app.capture("preset")


def test_second_copy(app, check):
    second = os.path.join(app.home, "deux")
    os.mkdir(second)
    ticked = "app-import-second"
    app.click_on("app-tool-importer")
    app.send("sleep 0.3")
    check.equal("no second folder yet: not ticked", importer(app)["with_second"], False)
    app.quit()
    app.start({"app/import_disks": os.path.join(app.home, "disks"), "app/import_second_disk": second})
    app.click_on("app-tool-importer")
    app.send("sleep 0.3")
    check.equal("chosen once: ticked", importer(app)["with_second"], True)
    app.capture("deuxieme-copie")
    app.click_on(ticked)
    check.equal("can be unticked", importer(app)["with_second"], False)
    close(app)
    app.click_on("app-tool-importer")
    app.send("sleep 0.3")
    check.equal("ticked for the next import", importer(app)["with_second"], True)
    close(app)
