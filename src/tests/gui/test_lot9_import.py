"""lot 9, the import sheet, from a folder that plays the card of a camera."""

import glob
import hashlib
import os
import shutil
import sqlite3
import subprocess

import app as gui

APP = {"pictures": 0, "raw": False, "empty": True}
SECOND = "app-import-second"


def files(folder):
    """what a folder holds: every path with its content and its date"""
    found = {}
    for top, _, names in os.walk(folder):
        for name in names:
            path = os.path.join(top, name)
            with open(path, "rb") as f:
                digest = hashlib.sha256(f.read()).hexdigest()
            found[os.path.relpath(path, folder)] = (digest, int(os.stat(path).st_mtime))
    return found


def rows(app, query, base="library.db"):
    path = glob.glob(os.path.join(app.home, "**", base), recursive=True)
    path += glob.glob(os.path.join(app.home, ".config", "**", base), recursive=True)
    base = sqlite3.connect("file:%s?mode=ro" % path[0], uri=True, timeout=20)
    try:
        return base.execute(query).fetchall()
    finally:
        base.close()


def importer(app):
    return app.state()["tools"]["importer"]


def until(app, test, timeout=30):
    return app.wait(lambda s: test(s["tools"]["importer"]), timeout)["tools"]["importer"]


def click_cell(app, name):
    cell = [c for c in importer(app)["cells"] if c["name"] == name][0]
    area = app.where("app-import-photos")
    x, y, width, height = cell["place"]
    app.click(area[0] + x + width // 2, area[1] + y + height // 2)


def make_card(app):
    """12 photos in two folders, a film, and what a Mac leaves"""
    disks = os.path.join(app.home, "disks")
    card = os.path.join(disks, "CANON_EOS")
    for folder in ("100CANON", "101CANON"):
        os.makedirs(os.path.join(card, "DCIM", folder))
    for i in range(12):
        folder = "100CANON" if i < 7 else "101CANON"
        path = os.path.join(card, "DCIM", folder, "IMG_%04d" % (i + 1))
        if i < 2:
            path += ".CR2"
            shutil.copy(gui.RAW, path)
        else:
            path += ".PNG"
            gui._png(path, 300, 200, i + 1)
        os.utime(path, (1700000000 + 60 * i, 1700000000 + 60 * i))
    with open(os.path.join(card, "DCIM", "100CANON", "._IMG_0001.CR2"), "wb") as f:
        f.write(b"not a photo")
    with open(os.path.join(card, "DCIM", "100CANON", "MVI_0013.MP4"), "wb") as f:
        f.write(b"a film")
    return disks, card


def test_card(app, check):
    disks, card = make_card(app)
    app.card, app.before = card, files(card)
    app.quit()
    app.start({"app/import_disks": disks})
    app.click_on("app-tool-importer")
    state = until(app, lambda s: s["total"] == 0 and len(s["cells"]) == 12)
    check.equal("the card is found by itself", state["source"], card)
    check.equal("its photos, in all its folders", len(state["cells"]), 12)
    check.equal("all ticked", state["chosen"], 12)
    state = until(app, lambda s: all(c["picture"] for c in s["cells"][:6]))
    check("with their pictures", all(c["picture"] for c in state["cells"][:6]))
    app.capture("carte")
    click_cell(app, "IMG_0003.PNG")
    check.equal("a click unticks", importer(app)["chosen"], 11)
    click_cell(app, "IMG_0003.PNG")
    check.equal("and ticks", importer(app)["chosen"], 12)
    app.click_on("app-import-all")
    check.equal("none", importer(app)["chosen"], 0)
    app.key("ctrl+a")
    click_cell(app, "IMG_0001.CR2")
    app.key("ctrl+a")
    check.equal("Cmd A ticks them all", importer(app)["chosen"], 12)
    check.equal("nothing may be left on a card", importer(app)["in_place"], False)


def test_import(app, check):
    second = os.path.join(app.home, "second")
    os.mkdir(second)
    pictures = os.path.join(app.home, "Pictures")
    # a file with the name of one to come, that is another photo
    folder = os.path.join(pictures, "2026", "Test")
    os.makedirs(folder)
    with open(os.path.join(folder, "IMG_0004.PNG"), "wb") as f:
        f.write(b"mine")
    app.click_on("app-import-to")
    app.key("ctrl+a")
    app.xdotool("type", "Images / 2026 / Test")
    app.click_on("app-import-album")
    app.key("ctrl+a")
    app.xdotool("type", "Bord de mer")
    app.send("importer second " + second)
    app.capture("options")
    app.click_on("app-import-go")
    state = until(app, lambda s: s["phase"] == "finished")
    app.capture("termine")
    check.equal("all done", (state["phase"], state["done"], state["failed"]), ("finished", 12, 0))
    check("the card may go", "Tu peux éjecter la carte" in state["text"], state["text"])
    check("and the film is told", "1 autre fichier" in state["text"], state["text"])

    source = sorted(v[0] for k, v in app.before.items() if k.endswith(("CR2", "PNG")) and "._" not in k)
    copies = {k: v for k, v in files(folder).items() if not k.endswith(".xmp")}
    check.equal("the file that was there is intact", open(os.path.join(folder, "IMG_0004.PNG"), "rb").read(), b"mine")
    check.equal("its namesake has another name", "IMG_0004_1.PNG" in copies, True)
    copies.pop("IMG_0004.PNG")
    check.equal("12 copies, same checksums", sorted(v[0] for v in copies.values()), source)
    others = files(os.path.join(second, "2026", "Test"))
    check.equal("12 second copies, same checksums", sorted(v[0] for v in others.values()), source)
    check.equal("the card is unchanged", files(app.card), app.before)

    check.equal("12 photos in the library", rows(app, "select count(*) from images"), [(12,)])
    check.equal("without any star", rows(app, "select count(*) from images where flags & 7"), [(0,)])
    tag = rows(app, "select id from tags where name = 'albums|Bord de mer'", "data.db")
    check.equal("an album", len(tag), 1)
    check.equal("with them all", rows(app, "select count(*) from tagged_images where tagid = %d" % tag[0]), [(12,)])
    app.click_on("app-import-go")
    check.equal("they are shown", app.wait(lambda s: s["count"] == 12)["count"], 12)
    check.equal("sheet closed", app.state()["sheet"], "")
    app.send("ready")
    app.capture("grille")


def test_known_photos(app, check):
    app.click_on("app-tool-importer")
    state = until(app, lambda s: len(s["cells"]) == 12)
    check("all known", all(c["known"] for c in state["cells"]))
    check.equal("none ticked", state["chosen"], 0)
    app.capture("deja-importees")
    app.key("Escape")
    check.equal("closed", app.state()["sheet"], "")


def test_refused(app, check):
    path = os.path.join(app.card, "DCIM", "101CANON", "IMG_0020.PNG")
    gui._png(path, 300, 200, 99)
    app.before = files(app.card)
    app.click_on("app-tool-importer")
    until(app, lambda s: s["chosen"] == 1)
    for name, text in (("the card", app.card + "/copie"),
                       ("a new folder of it", app.card + "/a/b/c")):
        app.click_on("app-import-to")
        app.key("ctrl+a")
        app.xdotool("type", text)
        app.send("sleep 0.2")
        check("not onto " + name, "carte" in app.send("text app-import-problem"),
              app.send("text app-import-problem"))
        app.click_on("app-import-go")
        check.equal("nothing starts", importer(app)["phase"], "none")
    app.capture("refus")
    check.equal("the card is unchanged", files(app.card), app.before)
    app.key("Escape")
    app.key("Escape")


def test_full_disk(app, check):
    small = os.path.join(app.home, "small")
    os.mkdir(small)
    if subprocess.run(["mount", "-t", "tmpfs", "-o", "size=1m", "tmpfs", small],
                      capture_output=True).returncode:
        check("no right to make a small disk: not tested", True)
        return
    try:
        source = os.path.join(app.home, "folder", "inside")
        os.makedirs(source)
        gui._png(os.path.join(source, "one.png"), 300, 200, 201)
        with open(os.path.join(source, "two.png"), "wb") as f:
            f.write(os.urandom(3000000))
        gui._png(os.path.join(source, "three.png"), 300, 200, 203)
        app.click_on("app-tool-importer")
        app.send("importer source " + os.path.dirname(source))
        check.equal("the folders inside are read",
                    until(app, lambda s: s["chosen"] == 3)["chosen"], 3)
        # a folder stays where it is unless copies are asked for
        app.send("sleep 0.5")
        app.click_on("app-import-files")
        app.key("Up", "Return")
        app.send("sleep 0.3")
        app.click_on("app-import-to")
        app.key("ctrl+a")
        app.xdotool("type", os.path.join(small, "photos"))
        app.send("importer second " + small + "/nowhere")
        app.send("sleep 0.2")
        check("a second disk that is not there", "pas branché" in app.send("text app-import-problem"))
        app.click_on(SECOND)
        app.click_on("app-import-go")
        state = until(app, lambda s: s["phase"] not in ("none", "running"))
        check.equal("full", state["phase"], "full")
        check("how much is missing", state["text"].startswith("Il manque 2 Mo")
              and "Rien n’a été effacé" in state["text"], state["text"])
        app.capture("disque-plein")
        subprocess.run(["mount", "-o", "remount,size=20m", small], check=True)
        app.click_on("app-import-go")
        state = until(app, lambda s: s["phase"] not in ("none", "running", "full"))
        check.equal("resumed to its end", state["phase"], "finished")
        # two.png is noise: copied as it is, but not a photo
        check.equal("what can be opened is in", state["done"] >= 2, True)
        copies = {k: v[0] for k, v in files(os.path.join(small, "photos")).items() if not k.endswith(".xmp")}
        check.equal("three copies", copies, {k: v[0] for k, v in files(source).items()})
        app.capture("repris")
        app.send("importer second")
        app.key("Escape")
        app.send("ready")
    finally:
        subprocess.run(["umount", "-l", small])


def test_stop_and_lost_card(app, check):
    card = os.path.join(app.home, "disks", "GROSSE")
    folder = os.path.join(card, "DCIM", "100BIG")
    os.makedirs(folder)
    block = os.urandom(1 << 20)
    for i in range(3):
        with open(os.path.join(folder, "BIG_%d.PNG" % i), "wb") as f:
            for k in range(250):
                f.write(bytes([i, k]) + block)
    before = files(card)
    target = os.path.join(app.home, "Pictures", "big")
    app.click_on("app-tool-importer")
    app.send("importer source " + card)
    until(app, lambda s: s["chosen"] == 3)
    app.click_on("app-import-to")
    app.key("ctrl+a")
    app.xdotool("type", "big")
    app.click_on("app-import-go")
    app.click_on("app-import-cancel")
    state = until(app, lambda s: s["phase"] != "running")
    check.equal("stopped", state["phase"], "stopped")
    check("it does not say that the card may go", "éjecter" not in state["text"], state["text"])
    left = {k: v[0] for k, v in files(target).items() if not k.endswith(".xmp")}
    check.equal("only whole copies are left", len(left), state["done"])
    app.capture("arrete")
    app.click_on("app-import-go")
    app.key("Escape")
    app.send("sleep 0.3")
    app.capture("en-dessous")
    away = card + "-away"
    os.rename(card, away)
    state = until(app, lambda s: s["phase"] != "running")
    check.equal("the card was taken out", state["phase"], "gone")
    app.send("sleep 0.3")
    app.capture("carte-retiree")
    os.rename(away, card)
    app.click_on("app-tool-importer")
    app.click_on("app-import-go")
    state = until(app, lambda s: s["phase"] not in ("running", "gone"))
    check.equal("resumed", (state["phase"], state["done"]), ("finished", 3))
    copies = {k: v[0] for k, v in files(target).items() if not k.endswith(".xmp")}
    check.equal("same checksums", copies, {os.path.basename(k): v[0] for k, v in before.items()})
    check.equal("the card is unchanged", files(card), before)
    app.key("Escape")
    app.send("ready")
