"""lot 8: what may go wrong during an export. No file is lost, replaced nor
announced when it is not whole, and the rest goes on."""

import glob
import os
import random
import shutil
import sqlite3
import struct
import subprocess
import sys
import time

import app as gui

sys.path.insert(0, gui.HERE)
from test_lot8_albums import albums, base, everything, on_screen, pick, rows, until  # noqa: E402
from test_lot8_export import (choose, done, export, exports, listing, open_sheet, preset, text)  # noqa: E402

APP = {"pictures": 300, "raw": False}
LONG = "Très long " + "é" * 300


def noise(path, width, height):
    """a picture that no format makes smaller"""
    r = random.Random(1)
    data = b"".join(b"\0" + r.randbytes(3 * width) for _ in range(height))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", gui.zlib.crc32(kind + body))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", gui.zlib.compress(data, 1)) + chunk(b"IEND", b""))


def test_make_the_albums(app, check):
    """written in the library: some of these names cannot be typed"""
    app.quit()
    db = sqlite3.connect(base(app))
    db.execute("attach database ? as data", (base(app, "data.db"),))
    ids = [i for i, in db.execute("select id from images order by filename")]
    app.ids = {}

    def make(name, photos):
        tag = db.execute("insert into data.tags (name) values (?)", ("albums|" + name,)).lastrowid
        db.executemany("insert into tagged_images (imgid, tagid, position) values (?, ?, ?)",
                       [(p, tag, (k + 1) << 32) for k, p in enumerate(photos)])
        app.ids[name] = tag

    make("Tout", ids)
    make("Vide", [])
    make("Six", ids[:6])
    make("Bretagne|Été 24/25", ids[:1])
    make("Corse|Été 24:25", ids[1:2])
    make("été 24-25", ids[2:3])
    make("..", ids[:1])
    make(LONG, ids[:1])
    db.commit()
    db.close()
    app.empty = True
    app.start()
    check.equal("all there", len(albums(app)["albums"]), 8)
    # who opens the folders of this home
    share = os.path.join(app.home, ".local", "share", "applications")
    os.makedirs(share, exist_ok=True)
    opener = os.path.join(app.home, "opener")
    with open(opener, "w") as f:
        f.write("#!/bin/sh\necho \"$1\" >> '%s/opened'\n" % app.home)
    os.chmod(opener, 0o755)
    with open(share + "/opener.desktop", "w") as f:
        f.write("[Desktop Entry]\nType=Application\nName=opener\nExec=%s %%f\nMimeType=inode/directory;\n" % opener)
    with open(share + "/mimeapps.list", "w") as f:
        f.write("[Default Applications]\ninode/directory=opener.desktop\n")


def run(app, name, kind=1):
    close_messages(app)
    app.send("export album %d %d" % (app.ids[name], kind))


def test_names(app, check):
    for name in ("Bretagne|Été 24/25", "Corse|Été 24:25", "été 24-25", "..", LONG):
        run(app, name)
        answer = done(app)
        check.equal("%s: exported" % name[:20], (answer["exported"], answer["failed"]), (1, 0))
    found = listing(exports(app))
    check.equal("each has its own folder", len({os.path.dirname(f) for f in found}), 5)
    check.equal("one file in each, none elsewhere", [os.path.basename(f) for f in found if "/" in f].__len__(), 5)
    shown = sorted({os.path.dirname(f) for f in found})
    check("no album goes in the folder of another", len({n.lower() for n in shown}) == 5, shown)
    check("none is hidden nor out of Exports", not [n for n in shown if n.startswith(".")], shown)
    check.equal("nothing beside", os.listdir(os.path.dirname(exports(app))), ["Exports"])


def test_empty_album(app, check):
    run(app, "Vide")
    app.send("sleep 0.3")
    check.equal("nothing runs", export(app)["running"], 0)
    check("no folder is made", not os.path.exists(exports(app) + "/Vide"))
    check("it is said", "L’album « Vide » est vide" in app.send("text app-messages"))
    # its menu does not offer it. And the button at the top, with nothing chosen:
    app.send("sheet exporter")
    app.send("sleep 0.3")
    check("the sheet too", app.state()["photos"] > 0
          or "Aucune photo n’est choisie." in text(app, "app-exporter-problem"))
    app.click_on("app-exporter-go") if not app.state()["photos"] else None
    check.equal("its button does nothing", export(app)["running"], 0)
    app.key("Escape")


def test_missing_and_unreadable(app, check):
    folder = exports(app) + "/Six"
    lost, bad = app.photos + "/photo_002.png", app.photos + "/photo_004.png"
    if not os.path.exists(lost):
        lost, bad = app.photos + "/photo_02.png", app.photos + "/photo_04.png"
    os.rename(lost, app.home + "/lost.png")
    whole = open(bad, "rb").read()
    open(bad, "wb").write(whole[:60])
    run(app, "Six", 2)
    answer = done(app)
    check.equal("the others are exported", (answer["exported"], answer["failed"]), (4, 2))
    check("both are named, and why", os.path.basename(lost) in answer["problem"]
          and "original introuvable" in answer["problem"] and os.path.basename(bad) in answer["problem"],
          answer["problem"])
    check.equal("only whole files", len(listing(folder)), 8)
    app.capture("echecs")
    os.rename(app.home + "/lost.png", lost)
    open(bad, "wb").write(whole)
    retry(app)
    until_true(lambda: export(app)["exported"] == 2 and not export(app)["running"])
    answer = done(app)
    check.equal("again: only those two", (answer["exported"], answer["failed"], answer["text"]),
                (2, 0, "2 photos exportées"))
    check.equal("all of them, once", len(listing(folder)), 12)


def until_true(test, timeout=60):
    end = time.time() + timeout
    while not test() and time.time() < end:
        time.sleep(0.05)
    return test()


def click_message(app, name="app-message-button"):
    """the button of the last message"""
    app.send("sleep 0.3")
    app.click_on(name)


def close_messages(app, most=20):
    """by the cross at their right end"""
    for turn in range(most):
        place = app.where("app-message")
        if not place:
            return
        app.click(place[0] + place[2] - 30, place[1] + place[3] // 2)
        app.send("sleep 0.2")


def retry(app):
    """the first message says what was exported, the next one what was not"""
    app.send("sleep 0.3")
    close_messages(app, 1)
    app.click_on("app-message-button")


def test_full_disk(app, check):
    small = exports(app) + "/Six"
    shutil.rmtree(small)
    os.makedirs(small)
    if subprocess.run(["mount", "-t", "tmpfs", "-o", "size=1m", "tmpfs", small],
                      capture_output=True).returncode:
        print("  (no right to mount: not tested)")
        return
    try:
        run(app, "Six", 2)
        answer = done(app)
        made = listing(small)
        check("some of them", 0 < answer["exported"] < 6 and answer["exported"] + answer["failed"] == 6, answer)
        check("what is missing is said", answer["problem"].startswith("Il manque "), answer["problem"])
        check.equal("no half file, nothing hidden", len(made), 2 * answer["exported"])
        check("each one is whole", all(os.path.getsize(small + "/" + f) > 360000 for f in made
                                       if f.endswith(".tif")))
        app.capture("disque-plein")
        subprocess.run(["mount", "-o", "remount,size=20m", small], check=True)
        first = answer["exported"]
        retry(app)
        until_true(lambda: export(app)["exported"] == 6 - first and not export(app)["running"])
        check.equal("the rest once there is room", len(listing(small)), 12)
        # one whose weight is not known before it is written
        for f in listing(small):
            os.unlink(small + "/" + f)
        subprocess.run(["mount", "-o", "remount,size=136k", small], check=True)
        original = sorted(glob.glob(app.photos + "/photo_*.png"))[0]
        keep = open(original, "rb").read()
        noise(original, 300, 200)
        open_sheet_of(app, "Six")
        preset(app, 1)
        choose(app, "app-exporter-format", 3)
        app.click_on("app-exporter-go")
        answer = done(app)
        check("full while writing: said", answer["failed"] and
              ("disque" in answer["problem"]), answer)
        check("and no half file", len(listing(small)) == answer["exported"], listing(small))
        open(original, "wb").write(keep)
    finally:
        subprocess.run(["umount", "-l", small])


def open_sheet_of(app, name):
    app.send("sheet -")
    row = "app-album-%d" % app.ids[name]
    app.wait(lambda s: not s["sheet"])
    on_screen(app, row)
    open_sheet(app, app.ids[name])


def test_no_folder(app, check):
    shutil.rmtree(exports(app))
    open(exports(app), "w").write("a file of the person")
    run(app, "Six")
    answer = done(app)
    check.equal("nothing exported", (answer["exported"], answer["failed"], answer["text"]), (0, 6, ""))
    check("why", "dossier impossible à écrire" in answer["problem"], answer["problem"])
    check.equal("the file is as it was", open(exports(app)).read(), "a file of the person")
    os.unlink(exports(app))


def test_stop(app, check):
    folder = exports(app) + "/Tout"
    before = everything(app)
    run(app, "Tout")
    until_true(lambda: export(app)["done"] >= 5)
    app.capture("en-cours")
    # the app stays usable: a photo is opened and left meanwhile
    app.send("show photo")
    app.send("ready")
    check.equal("a photo can be opened", app.state()["view"], "photo")
    app.send("run annuler")
    app.send("show grid")
    check("still running", export(app)["running"] == 1, export(app))
    click_message(app, "app-stop")
    answer = done(app)
    check("it says how many", 5 <= answer["exported"] < 300
          and answer["text"] == "Export arrêté : %d photos exportées sur 300" % answer["exported"], answer)
    check.equal("and that is true", len(listing(folder)), answer["exported"])
    check.equal("no failure is told", answer["problem"], "")
    check.equal("the albums did not move", everything(app), before)
    app.capture("arrete")


def test_the_folder_opens(app, check):
    click_message(app)
    until_true(lambda: os.path.exists(app.home + "/opened"), 10)
    check.equal("the right one", open(app.home + "/opened").read().strip(), exports(app) + "/Tout")


def test_changes_during_the_job(app, check):
    """an album emptied, renamed and brought back while it is exported"""
    shutil.rmtree(exports(app))
    run(app, "Tout")
    app.send("export album %d 2" % app.ids["Six"])
    until_true(lambda: export(app)["done"] >= 3)
    before = everything(app)
    app.click_on("app-album-%d" % app.ids["Six"])
    until(app, lambda a: len(a["grid"]) == 6)
    pick(app, 0, 1, 2)
    app.click_on("app-selection-remove")
    found = until(app, lambda a: len(a["grid"]) == 3)
    check.equal("three are out", len(found["grid"]), 3)
    app.key("ctrl+z")
    until(app, lambda a: len(a["grid"]) == 6)
    check.equal("undone during the export", everything(app), before)
    pick(app, 0, 1, 2)
    app.click_on("app-selection-remove")
    until(app, lambda a: len(a["grid"]) == 3)
    answer = done(app, 300)
    check.equal("those asked for at the click", (len(listing(exports(app) + "/Tout")),
                                                 len(listing(exports(app) + "/Six"))), (300, 12))
    check.equal("no failure", (answer["failed"], answer["problem"]), (0, ""))
    app.key("ctrl+z")
    until(app, lambda a: len(a["grid"]) == 6)
    check.equal("undone after it", everything(app), before)
    app.click_on("app-all-photos")
    names = sorted(os.path.splitext(os.path.basename(p))[0] for p in glob.glob(app.photos + "/*.png"))
    check.equal("300 files, one for each photo", listing(exports(app) + "/Tout"),
                sorted(n + "_web.jpg" for n in names))


def test_quit_and_kill(app, check):
    folder = exports(app) + "/Tout"
    for how in ("quit", "kill"):
        shutil.rmtree(exports(app))
        run(app, "Tout", 2)
        until_true(lambda: export(app)["done"] >= 3)
        if how == "quit":
            check.equal("quit: a clean end", app.quit(), 0)
        else:
            app.process.kill()
            app.process.wait()
        seen = [f for f in listing(folder) if not f.startswith(".")]
        check("%s: every photo that has a name is whole" % how, seen and all(
            os.path.getsize(folder + "/" + f) > 360000 for f in seen if f.endswith(".tif")))
        check("%s: and has its settings" % how, all(f[:-4] + ".xmp" in seen for f in seen if f.endswith(".tif")))
        app.empty = True
        app.start()
        until_true(lambda: not [f for f in os.listdir(folder) if f.startswith(".")], 20)
        check.equal("%s: nothing hidden is left" % how, [f for f in os.listdir(folder) if f.startswith(".")], [])
        check("%s: the named ones are still there" % how, set(seen) - {f for f in seen if f.endswith(".xmp")}
              <= set(listing(folder)))


def test_a_place_that_cannot_be_taken_away(app, check):
    """more places than the app looks for: no file rather than one that tells"""
    shutil.rmtree(exports(app))
    app.quit()
    place = ('<rdf:li rdf:parseType="Resource"><Iptc4xmpExt:City>Quimper</Iptc4xmpExt:City></rdf:li>')
    xmp = ('<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">'
           '<rdf:Description xmlns:Iptc4xmpExt="http://iptc.org/std/Iptc4xmpExt/2008-02-29/">'
           '<Iptc4xmpExt:LocationShown><rdf:Bag>' + place * 7 + '</rdf:Bag></Iptc4xmpExt:LocationShown>'
           '</rdf:Description></rdf:RDF></x:xmpmeta>').encode()
    path = sorted(glob.glob(app.photos + "/photo_*.png"))[0]
    data = open(path, "rb").read()
    body = b"iTXtXML:com.adobe.xmp\0\0\0\0\0" + xmp
    open(path, "wb").write(data[:33] + struct.pack(">I", len(body) - 4) + body
                           + struct.pack(">I", gui.zlib.crc32(body)) + data[33:])
    app.empty = True
    app.start()
    open_sheet_of(app, "Six")
    preset(app, 1)
    choose(app, "app-exporter-metadata", 1)
    app.click_on("app-exporter-go")
    answer = done(app)
    check.equal("the five others", (answer["exported"], answer["failed"]), (5, 1))
    check("why", "le lieu n’a pas pu être retiré" in answer["problem"], answer["problem"])
    check.equal("no file tells it", [f for f in listing(exports(app) + "/Six")
                                     if b"Quimper" in open(exports(app) + "/Six/" + f, "rb").read()], [])


def test_the_originals(app, check):
    check.equal("all the photos are there", len(glob.glob(app.photos + "/*.png")), 300)
    log = app.send("log")
    check("darktable said nothing", not log, log)
    # gtk_widget_event: GTK's own, when a list or a dialog closes under a key
    said = [line for line in open(app.log.name, errors="replace")
            if "CRITICAL" in line and "gtk_widget_event" not in line]
    check("nor GTK", not said, said[:4])
