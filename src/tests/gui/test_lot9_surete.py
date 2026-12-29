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


def open_source(app, folder, cells, own=False):
    """copies are asked for, unless own: what the app chooses by itself"""
    if app.state()["sheet"] != "importer":
        app.click_on("app-tool-importer")
        app.send("sleep 0.5")
        if importer(app)["phase"] == "finished":
            # it was opened on what the last import left
            close(app)
            app.click_on("app-tool-importer")
    app.send("importer source " + folder)
    found = until(app, lambda s: not s["scanning"] and len(s["cells"]) == cells)
    if not own and not importer(app)["copy"]:
        assert files_choice(app, "Up", "Return") == "copies"
    return found


def photos(folder):
    """without the small files that darktable writes when it likes"""
    return {name: v for name, v in files(folder).items() if not name.endswith(".xmp")}


def to(app, folder):
    for turn in range(5):
        app.click_on("app-import-to")
        app.key("ctrl+a")
        app.xdotool("type", folder)
        app.send("sleep 0.2")
        # letters can be lost on a loaded machine: the copies would go elsewhere
        if text(app, "app-import-to") == folder:
            return
    raise AssertionError("the folder is not typed: " + text(app, "app-import-to"))


def album(app, name):
    app.click_on("app-import-album")
    app.key("ctrl+a")
    app.xdotool("type", name)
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


def media(app, **disks):
    """what the system says of each disk: "1" if its media can be taken out of
    its reader, "0" if not. It says nothing of the others."""
    top = os.path.join(app.home, "media")
    for disk, removable in disks.items():
        os.makedirs(os.path.join(top, disk), exist_ok=True)
        with open(os.path.join(top, disk, "removable"), "w") as f:
            f.write(removable + "\n")
    os.makedirs(top, exist_ok=True)
    app.quit()
    app.start({"app/import_disks": os.path.join(app.home, "disks"), "app/import_media": top})


def files_choice(app, *keys):
    if keys:
        # the list was just made again for this source
        app.send("sleep 0.5")
        app.click_on("app-import-files")
        app.key(*keys)
        app.send("sleep 0.3")
    return "copies" if importer(app)["copy"] else "in place"


def text(app, name):
    return app.send("text " + name).strip()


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
    media(app, SANSDCIM="1")
    plain = make(app, "SANSDCIM", ["MISC/P1.PNG", "MISC/P2.PNG"], 40)
    card = make(app, "LIEN", ["DCIM/1/L1.PNG"], 50)
    link = os.path.join(app.home, "raccourci")
    os.symlink(os.path.join(card, "DCIM", "1"), link)
    for what, folder, cells in (("a card without DCIM", plain, 2), ("a link to a card", link, 1)):
        open_source(app, folder, cells)
        check.equal("%s: copies only" % what, importer(app)["in_place"], False)
        to(app, folder + "/x")
        check("%s: not onto it" % what, text(app, "app-import-problem") != "")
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


def test_external_disk(app, check):
    media(app, SSD="0", CLE="1", BOITIER="0")
    ssd = make(app, "SSD", ["Photos/E1.PNG", "Photos/E2.PNG"], 100)
    # the copy of a card, in a folder of that disk
    make(app, "SSD", ["Sauvegarde/DCIM/1/S1.PNG"], 104)
    stick = make(app, "CLE", ["Photos/F1.PNG"], 110)
    body = make(app, "BOITIER", ["DCIM/1/G1.PNG"], 120)
    mute = make(app, "MUET", ["Photos/H1.PNG"], 130)
    place = os.path.join(ssd, "Photos")
    before = files(place)

    for what, folder in (("a USB stick", stick), ("a disk with a DCIM folder", body)):
        open_source(app, folder, 1)
        check.equal("%s: copies only" % what, importer(app)["in_place"], False)
        to(app, folder + "/x")
        check("%s: not onto it" % what, "carte" in text(app, "app-import-problem"))
        open_source(app, place, 2)
        check("%s: not onto it either from elsewhere" % what,
              "carte" in text(app, "app-import-problem"))
        close(app)

    open_source(app, os.path.join(ssd, "Sauvegarde"), 1)
    check.equal("the copy of a card is an ordinary folder", importer(app)["in_place"], True)
    open_source(app, place, 2)
    to(app, ssd + "/Rangees")
    check.equal("to another folder of the disk", text(app, "app-import-problem"), "")
    app.capture("disque-externe")
    state = go(app)
    check.equal("copied", (state["phase"], state["done"]), ("finished", 2))
    check.equal("no word of taking out the disk they are on", state["text"], "Terminé, fichiers vérifiés.")
    check.equal("whole", {k: v[0] for k, v in files(ssd + "/Rangees").items() if k in before},
                {k: v[0] for k, v in before.items()})
    check.equal("the originals are as before", files(place), before)
    close(app)

    make(app, "SSD", ["Autres/E3.PNG"], 140)
    open_source(app, ssd + "/Autres", 1, own=True)
    check.equal("a folder of a known disk stays where it is", files_choice(app), "in place")
    check.equal("nothing to say of a known disk", text(app, "app-import-stay"), "")
    state = go(app)
    check.equal("in the library", (state["phase"], state["done"], state["text"]),
                ("finished", 1, "Terminé."))
    check.equal("from where it is",
                rows(app, "select count(*) from images i join film_rolls f on f.id = i.film_id"
                          " where f.folder = '%s/Autres'" % ssd), [(1,)])
    close(app)

    open_source(app, mute, 1, own=True)
    check.equal("a disk nobody knows: copies at first", files_choice(app), "copies")
    check.equal("nothing to say of copies", text(app, "app-import-stay"), "")
    check.equal("they may stay too", files_choice(app, "Down", "Return"), "in place")
    check(".xmp files are told", ".xmp" in text(app, "app-import-stay"))
    app.capture("disque-inconnu")
    close(app)


def test_check_the_card(app, check):
    media(app, VERIF="1")
    card = make(app, "VERIF", ["DCIM/1/V%d.PNG" % i for i in range(3)], 150)
    label = "Vérifier la carte"
    open_source(app, card, 3)
    check("not while there is something to import", text(app, "app-import-go") != label)
    to(app, "verif")
    go(app)
    close(app)
    before = files(card)
    folder = os.path.join(app.home, "Pictures", "verif")
    copies = photos(folder)

    state = open_source(app, card, 3)
    check.equal("all known", [c["known"] for c in state["cells"]], [True] * 3)
    check.equal("the button", text(app, "app-import-go"), label)
    to(app, "jamais")
    app.capture("verifier-la-carte")
    state = go(app)
    check.equal("same message", (state["phase"], state["text"]),
                ("finished", "Terminé, fichiers vérifiés. Tu peux éjecter la carte."))
    check.equal("nothing was copied", (photos(folder), os.path.exists(folder + "/../jamais")),
                (copies, False))
    app.capture("carte-verifiee")
    close(app)

    open_source(app, card, 3)
    click_cell(app, "V1.PNG")
    check.equal("one is ticked: imported", text(app, "app-import-go"), "Importer 1 photo")
    click_cell(app, "V1.PNG")
    check.equal("no more", text(app, "app-import-go"), label)
    rotten = os.path.join(folder, "V1.PNG")
    stat = os.stat(rotten)
    with open(rotten, "r+b") as f:
        f.seek(100)
        f.write(b"rot")
    os.utime(rotten, (stat.st_atime, stat.st_mtime))
    state = go(app)
    check("a spoiled copy: the card may not go", "éjecter" not in state["text"], state["text"])
    check("it is named", "V1.PNG" in importer(app)["detail"], importer(app)["detail"])
    app.click_on("app-import-cancel")
    state = until(app, lambda s: s["phase"] == "none" and not s["scanning"] and len(s["cells"]) == 3)
    check.equal("and can be imported", text(app, "app-import-go"), "Importer 1 photo")
    check.equal("the card is unchanged", files(card), before)
    close(app)
    plain = os.path.join(app.home, "deja")
    shutil.copytree(os.path.join(card, "DCIM", "1"), plain)
    open_source(app, plain, 3)
    check("an ordinary folder has nothing to be checked for",
          text(app, "app-import-go") != label)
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


def test_message_of_the_card(app, check):
    """"Tu peux éjecter" is about one card, and only as long as nothing begins"""
    media(app, MSG1="1", MSG2="1")
    first = make(app, "MSG1", ["DCIM/1/M%d.PNG" % i for i in range(3)], 200)
    with open(os.path.join(first, "DCIM", "1", "M9.PNG"), "wb") as f:
        f.write(os.urandom(150 << 20))

    def said():
        return app.send("text app-messages")

    def import_closed(name):
        to(app, name)
        app.click_on("app-import-go")
        app.send("sleep 0.2")
        close(app)
        until(app, lambda s: s["phase"] != "running")
        app.send("sleep 0.5")

    open_source(app, first, 4)
    import_closed("msg1")
    check("said once the sheet is closed", "éjecter" in said(), said())
    app.send("sleep 5")
    check("it stays", "éjecter" in said(), said())
    app.capture("message-ejecter")
    second = make(app, "MSG2", ["DCIM/1/N1.PNG"], 210)
    with open(os.path.join(second, "DCIM", "1", "N9.PNG"), "wb") as f:
        f.write(os.urandom(400 << 20))
    app.send("sleep 6")
    check("not once another card is there", "éjecter" not in said(), said())

    open_source(app, first, 4)
    check.equal("a check of the first one", text(app, "app-import-go"), "Vérifier la carte")
    app.click_on("app-import-go")
    app.send("sleep 0.1")
    close(app)
    until(app, lambda s: s["phase"] != "running")
    app.send("sleep 0.5")
    check("it may go", "éjecter" in said(), said())
    open_source(app, second, 2)
    to(app, "msg2")
    app.click_on("app-import-go")
    app.send("sleep 0.2")
    close(app)
    check.equal("the second one is being copied", importer(app)["phase"], "running")
    check("not said while a card is read", "éjecter" not in said(), said())
    app.capture("deuxieme-carte")
    until(app, lambda s: s["phase"] != "running")
    app.send("sleep 0.5")
    check("said again", "éjecter" in said(), said())
    shutil.rmtree(first)
    app.send("sleep 6")
    check("not once a card is gone", "éjecter" not in said(), said())
    shutil.rmtree(second)


def test_the_whole_card(app, check):
    media(app, ENTIERE="1")
    card = make(app, "ENTIERE", ["DCIM/100A/W1.PNG", "DCIM/100A/W2.PNG", "DCIM/101B/W3.PNG"], 220)
    folder = os.path.join(card, "DCIM", "100A")
    open_source(app, folder, 2)
    to(app, "entiere")
    state = go(app)
    check.equal("the folder is copied", (state["phase"], state["done"]), ("finished", 2))
    check("another folder of the card is not", "éjecter" not in state["text"], state["text"])
    check("how many", "1 autre photo de la carte" in state["text"], state["text"])
    check("which one", "DCIM/101B/W3.PNG" in importer(app)["detail"], importer(app)["detail"])
    app.capture("autre-dossier")
    close(app)
    open_source(app, folder, 2)
    state = go(app)
    check("nor when the folder is checked", "éjecter" not in state["text"], state["text"])
    close(app)
    open_source(app, os.path.join(card, "DCIM", "101B"), 1)
    to(app, "entiere")
    state = go(app)
    check("all is in the library: it may go", "éjecter" in state["text"], state["text"])
    close(app)
    # the copy of a photo of another folder is compared too
    copy = os.path.join(app.home, "Pictures", "entiere", "W3.PNG")
    stat = os.stat(copy)
    with open(copy, "r+b") as f:
        f.seek(100)
        f.write(b"rot")
    os.utime(copy, (stat.st_atime, stat.st_mtime))
    open_source(app, folder, 2)
    state = go(app)
    check("a spoiled one elsewhere: no", "éjecter" not in state["text"], state["text"])
    close(app)


def import_closed(app, folder, name, big=0):
    """started, and the sheet closed while it runs"""
    to(app, name)
    app.click_on("app-import-go")
    app.send("sleep 0.1")
    close(app)
    until(app, lambda s: s["phase"] != "running")
    app.send("sleep 0.5")


def test_a_warning_stays(app, check):
    media(app, AVERT="1", AUTRE="1")
    first = make(app, "AVERT", ["DCIM/1/T%d.PNG" % i for i in range(3)], 300)
    # long enough to close the sheet
    with open(os.path.join(first, "DCIM", "1", "T0.PNG"), "wb") as f:
        f.write(os.urandom(100 << 20))
    warning = "N’efface pas la carte"

    def said():
        return app.send("text app-messages")

    open_source(app, first, 3)
    os.unlink(os.path.join(first, "DCIM", "1", "T1.PNG"))
    import_closed(app, first, "avert")
    check("a warning", warning in said(), said())
    app.send("sleep 3")
    second = make(app, "AUTRE", ["DCIM/1/U%d.PNG" % i for i in range(2)], 310)
    with open(os.path.join(second, "DCIM", "1", "U0.PNG"), "wb") as f:
        f.write(os.urandom(100 << 20))
    app.send("sleep 6")
    check("it stays when another card comes", warning in said(), said())
    app.capture("avertissement")
    for turn in ("once", "again"):
        app.click_on("app-tool-importer")
        app.send("sleep 0.8")
        shown = app.send("text app-import-state") + app.send("text app-import-detail")
        check("the sheet opened %s: the list" % turn, "T1.PNG" in shown, shown)
        app.capture("avertissement-feuille-" + turn)
        close(app)
        check("closed %s: the warning is still there" % turn, warning in said(), said())
    open_source(app, second, 2)
    import_closed(app, second, "autre")
    check("the other card is imported: it stays", warning in said(), said())
    check("each message names its card", "AVERT : " in said() and "AUTRE : " in said(), said())
    app.capture("deux-cartes")
    away = os.path.join(app.home, "sortie")
    os.rename(first, away)
    app.send("sleep 6")
    check("the card out: it stays", warning in said(), said())
    check("but the other sentence goes", "éjecter" not in said(), said())
    os.rename(away, first)
    app.click_on("app-message-button")
    app.send("sleep 0.8")
    shown = app.send("text app-import-state") + app.send("text app-import-detail")
    check("Ouvrir: the list", "T1.PNG" in shown, shown)
    close(app)
    check("closing the sheet is not closing the warning", warning in said(), said())
    # the same file again, as the card had it
    make(app, "AVERT", ["DCIM/1/T1.PNG"], 301)
    os.utime(os.path.join(first, "DCIM", "1", "T1.PNG"), (1700000060, 1700000060))
    open_source(app, first, 3)
    import_closed(app, first, "avert")
    check("the same card again: gone", warning not in said(), said())
    check("and it may go", "éjecter" in said(), said())
    shutil.rmtree(first)
    shutil.rmtree(second)


def heavy(card, name):
    """long enough to close the sheet, or to stop"""
    with open(os.path.join(card, "DCIM", "1", name), "wb") as f:
        f.write(os.urandom(100 << 20))


def sheet(app):
    app.click_on("app-tool-importer")
    app.send("sleep 0.8")
    return importer(app)["shown"]


def test_warnings_go_when_safe(app, check):
    """never because another card, or another photo, went well"""
    media(app, NIKON="1", CANON="1")
    warning = "N’efface pas la carte"

    def said():
        return app.send("text app-messages")

    names = ["DCIM/1/K%d.PNG" % i for i in range(3)]
    first = make(app, "NIKON", names, 400)
    heavy(first, "K0.PNG")
    lost, kept = os.path.join(first, "DCIM/1/K1.PNG"), os.path.join(app.home, "K1.PNG")
    open_source(app, first, 3)
    os.rename(lost, kept)
    import_closed(app, first, "nikon")
    check("a warning", said().count(warning) == 1, said())

    # another card of the same camera, that has another photo of that name
    away = os.path.join(app.home, "premiere")
    os.rename(first, away)
    app.send("sleep 5")
    make(app, "NIKON", names, 420)
    for name in names:
        os.utime(os.path.join(first, name), (1700090000, 1700090000))
    heavy(first, "K0.PNG")
    open_source(app, first, 3)
    import_closed(app, first, "nikon2")
    check("a card of the same name went well", "éjecter" in said(), said())
    check("the warning about the first one stays", said().count(warning) == 1, said())
    check("they are told apart", "NIKON : " in said() and "NIKON (import de " in said(), said())
    app.capture("meme-nom")
    shutil.rmtree(first)
    os.rename(away, first)
    app.send("sleep 5")

    # the same card again, stopped and given up
    heavy(first, "K5.PNG")
    heavy(first, "K6.PNG")
    open_source(app, first, 4)
    to(app, "nikon")
    app.click_on("app-import-go")
    app.send("sleep 0.1")
    app.click_on("app-import-cancel")
    state = until(app, lambda s: s["phase"] != "running")
    check.equal("stopped", state["phase"], "stopped")
    app.click_on("app-import-cancel")
    app.send("sleep 0.8")
    check("given up: the list is there", "K1.PNG" in text(app, "app-import-detail"))
    close(app)
    check("and the warning", said().count(warning) == 1, said())

    # a second card, with its own
    second = make(app, "CANON", ["DCIM/1/L%d.PNG" % i for i in range(3)], 440)
    heavy(second, "L0.PNG")
    open_source(app, second, 3)
    os.unlink(os.path.join(second, "DCIM/1/L1.PNG"))
    import_closed(app, second, "canon")
    check("two warnings", said().count(warning) == 2, said())
    for turn in (1, 2):
        shown = sheet(app)
        check("both, with their cards, %d" % turn,
              "NIKON / K1.PNG" in shown and "CANON / L1.PNG" in shown, shown)
        app.capture("deux-listes-%d" % turn)
        close(app)
    check("still two", said().count(warning) == 2, said())

    # still not there: one message about it, not two
    heavy(first, "K7.PNG")
    os.rename(kept, lost)
    open_source(app, first, 6)
    os.rename(lost, kept)
    import_closed(app, first, "nikon")
    check("again: not doubled", said().count("NIKON") == 1 and said().count(warning) == 2, said())
    os.rename(kept, lost)
    open_source(app, first, 6)
    state = go(app)
    check("safe now", "éjecter" in state["text"], state["text"])
    close(app)
    check("its warning goes, the other stays",
          "NIKON" not in said() and said().count(warning) == 1, said())
    shutil.rmtree(first)
    shutil.rmtree(second)


def spoil(path):
    """another content, that only reading it shows"""
    stat = os.stat(path)
    with open(path, "r+b") as f:
        f.seek(100)
        f.write(b"rot")
    os.utime(path, ns=(stat.st_atime_ns, stat.st_mtime_ns))


def contents(folder):
    found = []
    for top, _, names in os.walk(folder):
        for name in names:
            if ".xmp" not in name:
                with open(os.path.join(top, name), "rb") as f:
                    found.append(f.read())
    return found


def test_spoilt_before_going_on(app, check):
    """what a first pass copied is compared again before the card may go"""
    media(app, REPRISE="1")
    lib, second = os.path.join(app.home, "Pictures", "reprise"), os.path.join(app.home, "double")
    os.makedirs(second)
    card = make(app, "REPRISE", ["DCIM/1/P%d.PNG" % i for i in range(5)], 500)
    lost, kept = os.path.join(card, "DCIM/1/P1.PNG"), os.path.join(app.home, "P1.PNG")
    open_source(app, card, 5)
    app.send("importer second " + second)
    to(app, "reprise")
    os.rename(lost, kept)
    state = go(app)
    check.equal("one failed", (state["done"], state["failed"]), (4, 1))
    spoil(os.path.join(lib, "P0.PNG"))
    os.unlink(os.path.join(lib, "P2.PNG"))
    spoil(glob.glob(second + "/**/P3.PNG", recursive=True)[0])
    os.rename(kept, lost)

    def all_there(what):
        wanted = contents(card)
        for place in (lib, second):
            there = contents(place)
            check("%s: all in %s" % (what, os.path.basename(place)), all(c in there for c in wanted))

    app.click_on("app-import-cancel")
    state = until(app, lambda s: s["phase"] not in ("none", "running"))
    check.equal("tried again", (state["done"], state["failed"]), (5, 0))
    check("it may go", "éjecter" in state["text"], state["text"])
    all_there("tried again")
    known = {f + "/" + n for f, n in rows(app, "select f.folder, i.filename from images i"
                                          " join film_rolls f on f.id = i.film_id")}
    check("the new copies are in the library", all(os.path.join(lib, n) in known for n in photos(lib)),
          (known, list(photos(lib))))
    app.capture("reprise")
    close(app)

    # stopped, then unreadable when it goes on
    for name in ("Y0", "Y1", "Y2"):
        heavy(card, name + ".PNG")
    open_source(app, card, 8)
    app.send("importer second")
    to(app, "reprise")
    app.click_on("app-import-go")
    until(app, lambda s: s["done"] >= 1 or s["phase"] != "running")
    app.click_on("app-import-cancel")
    state = until(app, lambda s: s["phase"] != "running")
    check.equal("stopped", state["phase"], "stopped")
    done = [n for n in ("Y0.PNG", "Y1.PNG", "Y2.PNG") if os.path.exists(os.path.join(lib, n))][0]
    spoil(os.path.join(lib, done))
    os.rename(os.path.join(card, "DCIM/1", done), kept)
    app.click_on("app-import-go")
    app.send("sleep 0.3")
    state = until(app, lambda s: s["phase"] != "running", 60)
    check("cannot be compared: no", "éjecter" not in state["text"], state["text"])
    check("which one", done in state["detail"], state["detail"])
    check.equal("counted once", (state["done"], state["failed"]), (2, 1))
    os.rename(kept, os.path.join(card, "DCIM/1", done))
    app.click_on("app-import-cancel")
    app.send("sleep 0.3")
    state = until(app, lambda s: s["phase"] != "running", 60)
    check("then it may go", "éjecter" in state["text"], state["text"])
    wanted, there = contents(card), contents(lib)
    check("all there", all(c in there for c in wanted))
    close(app)
    shutil.rmtree(card)


def test_failure_seen_in_the_sheet(app, check):
    media(app, **{"VUE": "1", "VUE 1": "1"})

    def said():
        return app.send("text app-messages")

    card = make(app, "VUE", ["DCIM/1/V%d.PNG" % i for i in range(3)], 520)
    # the same name, size and date in another folder
    twin = os.path.join(card, "DCIM", "2", "V1.PNG")
    os.makedirs(os.path.dirname(twin))
    first = os.path.join(card, "DCIM", "1", "V1.PNG")
    shutil.copy2(first, twin)
    spoil(twin)
    open_source(app, card, 4)
    to(app, "vue")
    os.rename(first, os.path.join(app.home, "V1.PNG"))
    state = go(app)
    check.equal("one failed", state["failed"], 1)
    close(app)
    check("still said once the sheet is closed", said().count("N’efface pas") == 1, said())
    shown = sheet(app)
    check("its twin is safe, not this one", "V1.PNG" in shown, shown)
    close(app)
    check("once", said().count("N’efface pas") == 1, said())
    os.rename(os.path.join(app.home, "V1.PNG"), first)
    # elsewhere, as another reader gives it
    media_top = os.path.join(app.home, "disks", "VUE 1")
    os.rename(card, media_top)
    app.send("sleep 5")
    open_source(app, media_top, 4)
    state = go(app)
    check("its twin is no copy of it", "éjecter" not in state["text"] and "V1.PNG" in state["detail"],
          (state["text"], state["detail"]))
    check.equal("the button", text(app, "app-import-cancel"), "Les importer")
    app.click_on("app-import-cancel")
    until(app, lambda s: s["phase"] == "none" and not s["scanning"] and len(s["cells"]) == 4)
    app.send("sleep 0.5")
    state = go(app)
    check("safe now", "éjecter" in state["text"], state["text"])
    close(app)
    check("safe, from another place: gone", "VUE" not in said(), said())
    shutil.rmtree(media_top)


def test_unreadable_folder_warning(app, check):
    """what an unreadable folder has is not known: all of the card must be safe"""
    media(app, DOSSIER="1")
    card = make(app, "DOSSIER", ["DCIM/1/N1.PNG", "DCIM/1/N2.PNG"], 460)
    heavy(card, "N1.PNG")
    hidden = os.path.join(card, "DCIM", "2")
    os.symlink(os.path.join(app.home, "nulle-part"), hidden)
    open_source(app, card, 2)
    import_closed(app, card, "dossier")
    check("a warning", "Garde la carte" in app.send("text app-messages"), app.send("text app-messages"))
    shown = sheet(app)
    check("which folder", "DCIM/2" in shown, shown)
    close(app)
    check("it stays", "Garde la carte" in app.send("text app-messages"))
    app.click(*[int(v) for v in cross(app)])
    app.send("sleep 0.4")
    check("closed by the user", "Garde la carte" not in app.send("text app-messages"))
    shown = sheet(app)
    check("and gone from the sheet", "DCIM/2" not in shown, shown)
    close(app)
    shutil.rmtree(card)


def cross(app):
    x, y, width, height = app.where("app-message")
    return x + width - 20, y + height // 2


def test_a_picture_that_cannot_be_shown(app, check):
    folder = os.path.join(app.home, "abime")
    os.makedirs(folder)
    for i in range(2):
        with open(os.path.join(folder, "Q%d.PNG" % i), "wb") as f:
            f.write(os.urandom(5000))
    open_source(app, folder, 2)
    to(app, "abime")
    album(app, "abime")
    go(app)
    app.click_on("app-import-go")
    app.send("sleep 1")
    said = app.send("text app-log")
    check("in our words", "Photo illisible : Q" in said and "support" not in said, said)
    app.capture("photo-illisible")
    app.send("sleep 8")
    for name in glob.glob(os.path.join(app.home, "Pictures", "abime", "*.PNG")):
        os.unlink(name)
    # in the grid, beside the panel of the albums
    app.click(340, 100)
    app.send("show photo")
    app.send("sleep 1")
    said = app.send("text app-log")
    check("a file that is gone", "Photo introuvable : Q" in said and "available" not in said, said)
    app.capture("photo-introuvable")


def test_import_the_others(app, check):
    """what is missing in another folder of the card, from the sheet"""
    media(app, RESTE="1")
    card = make(app, "RESTE", ["DCIM/100A/X1.PNG", "DCIM/101B/Y1.PNG", "DCIM/101B/Y2.PNG",
                               "DCIM/102C/Z1.PNG"], 320)
    before = files(card)
    folder = os.path.join(card, "DCIM", "100A")
    open_source(app, os.path.join(card, "DCIM", "101B"), 2)
    to(app, "reste")
    go(app)
    close(app)
    copy = os.path.join(app.home, "Pictures", "reste", "Y1.PNG")
    stat = os.stat(copy)
    with open(copy, "r+b") as f:
        f.seek(100)
        f.write(b"rot")
    os.utime(copy, (stat.st_atime, stat.st_mtime))
    open_source(app, folder, 1)
    to(app, "reste")
    state = go(app)
    check("not all is safe", "éjecter" not in state["text"], state["text"])
    check.equal("the button", text(app, "app-import-cancel"), "Les importer")
    app.click_on("app-import-cancel")
    state = until(app, lambda s: s["phase"] == "none" and not s["scanning"] and len(s["cells"]) == 4)
    check.equal("the whole card, those that miss are ticked",
                [c["name"] for c in state["cells"] if c["chosen"]], ["Y1.PNG", "Z1.PNG"])
    app.capture("les-autres")
    state = go(app)
    check("then the card may go", "éjecter" in state["text"], state["text"])
    check.equal("the card is unchanged", files(card), before)
    close(app)


def test_a_late_photo(app, check):
    media(app, TARD="1")
    card = make(app, "TARD", ["DCIM/1/V1.PNG", "DCIM/1/V2.PNG"], 340)
    open_source(app, card, 2)
    to(app, "tard")
    late = os.path.join(card, "DCIM", "1", "V3.PNG")
    gui._png(late, 300, 200, 343)
    state = go(app)
    check("a photo came since: not said", "éjecter" not in state["text"], state["text"])
    check("it is named", "V3.PNG" in state["detail"], state["detail"])
    app.click_on("app-import-cancel")
    state = until(app, lambda s: s["phase"] == "none" and not s["scanning"] and len(s["cells"]) == 3)
    check.equal("and ticked", [c["name"] for c in state["cells"] if c["chosen"]], ["V3.PNG"])
    click_cell(app, "V3.PNG")
    click_cell(app, "V1.PNG")
    state = go(app)
    check("one left out on purpose is not a surprise", "éjecter" in state["text"]
          and "1 autre fichier" in state["text"], state["text"])
    close(app)


def test_find_on_a_card(app, check):
    media(app, TROUVE="1")
    card = make(app, "TROUVE", ["DCIM/1/F%d.PNG" % i for i in range(3)], 240)
    before = files(card)
    open_source(app, card, 3)
    to(app, "trouve")
    album(app, "trouve")
    go(app)
    app.click_on("app-import-go")
    app.wait(lambda s: s["count"] == 3)
    app.send("sleep 0.5")
    query = "select f.folder, i.filename from images i join film_rolls f on f.id = i.film_id order by i.id"
    known = rows(app, query)
    os.rename(os.path.join(app.home, "Pictures", "trouve"), os.path.join(app.home, "perdu"))
    zone = app.state()["zones"]["photo"]
    app.click(zone[0] + 80, zone[1] + 80)
    app.wait(lambda s: s["tools"]["selection"]["missing"])
    app.send("sleep 0.3")
    app.click_on("app-selection-find")
    app.choose(os.path.join(card, "DCIM", "1", "F0.PNG"))
    app.wait(lambda s: not s["tools"]["selection"]["searching"])
    app.send("sleep 0.5")
    said = app.send("text app-messages")
    check("refused, with what to do", "carte" in said and "mporte" in said, said)
    app.capture("retrouver-sur-la-carte")
    check.equal("the library is as before", rows(app, query), known)
    app.click(zone[0] + 80, zone[1] + 80)
    app.key("4")
    app.send("sleep 2")
    check.equal("the card is unchanged", files(card), before)


def test_failed_ones_are_named(app, check):
    media(app, RATEE="1")
    card = make(app, "RATEE", ["DCIM/1/R%d.PNG" % i for i in range(3)], 250)
    open_source(app, card, 3)
    to(app, "ratee")
    os.unlink(os.path.join(card, "DCIM", "1", "R1.PNG"))
    with open(os.path.join(card, "DCIM", "1", "R0.PNG"), "wb") as f:
        f.write(os.urandom(100 << 20))
    app.click_on("app-import-go")
    app.send("sleep 0.1")
    close(app)
    until(app, lambda s: s["phase"] != "running")
    app.send("sleep 0.5")
    check("said", "importée" in app.send("text app-messages"), app.send("text app-messages"))
    app.click_on("app-message-button")
    app.send("sleep 0.5")
    state = importer(app)
    check.equal("the sheet still knows", (app.state()["sheet"], state["phase"]), ("importer", "finished"))
    check("the photo is named", "R1.PNG" in state["detail"], state["detail"])
    app.capture("ratees")
    close(app)
    app.click_on("app-tool-importer")
    app.send("sleep 0.5")
    check.equal("the next time is a new import", importer(app)["phase"], "none")
    close(app)


def test_links_are_no_copies(app, check):
    media(app, LIENS="1")
    card = make(app, "LIENS", ["DCIM/1/S%d.PNG" % i for i in range(2)], 260)
    before = files(card)
    folder = os.path.join(app.home, "Pictures", "liens")
    os.makedirs(folder)
    os.symlink(os.path.join(card, "DCIM", "1", "S0.PNG"), os.path.join(folder, "S0.PNG"))
    open_source(app, card, 2)
    to(app, "liens")
    state = go(app)
    check.equal("both are copied", state["done"], 2)
    real = {v[0] for k, v in files(folder).items() if not os.path.islink(os.path.join(folder, k))}
    check("a file for each of them", {v[0] for v in before.values()} <= real, sorted(files(folder)))
    app.send("sleep 2")
    check.equal("the card is unchanged", files(card), before)
    close(app)


def test_cells_after_a_preset(app, check):
    card = make(app, "ICONE", ["DCIM/1/J%d.PNG" % i for i in range(2)], 270)
    app.quit()
    config = os.path.dirname(glob.glob(app.home + "/.config/*/library.db")[0])
    with open(os.path.join(config, "luarc"), "w") as f:
        f.write('dt = require "darktable"\ndt.styles.import("%s/doux.dtstyle")\n' % gui.HERE)
    app.start({"app/import_disks": os.path.join(app.home, "disks")})
    app.send("sleep 1")
    open_source(app, card, 2)
    to(app, "icone")
    album(app, "icone")
    app.click_on("app-import-preset")
    app.key("Down", "Return")
    app.send("sleep 0.3")
    go(app)
    app.click_on("app-import-go")
    app.wait(lambda s: s["count"] == 2)
    app.send("ready")
    settled(app)
    app.move(900, 700)
    app.send("sleep 1")
    x, y, width, height = app.state()["zones"]["photo"]
    top = x + 90, y + 6, 80, 24
    live = app.pixels("modifiee", *top)
    app.key("ctrl+z")
    app.send("ready")
    settled(app)
    app.send("sleep 1")
    undone = app.pixels("modifiee-annulee", *top)
    app.key("ctrl+shift+z")
    app.send("ready")
    settled(app)
    app.quit()
    app.start({"app/import_disks": os.path.join(app.home, "disks")})
    app.send("ready")
    app.move(900, 700)
    app.send("sleep 2")
    check("the word alone, as after a restart", live == app.pixels("modifiee-redemarre", *top))
    check.equal("no word any more once undone", len(set(undone)), 1)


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


def test_second_copy_on_a_stick(app, check):
    """a stick is a usual place for a backup, the card of a camera is not"""
    media(app, CARTE="1", SECOURS="1", AUTRE="1", BOITIER="0")
    card = make(app, "CARTE", ["DCIM/1/T1.PNG", "DCIM/1/T2.PNG"], 200)
    stick = make(app, "SECOURS", ["Vieux/U1.PNG"], 210)
    other = make(app, "AUTRE", ["DCIM/1/V1.PNG"], 220)
    body = make(app, "BOITIER", ["DCIM/1/W1.PNG"], 230)
    for what, folder in (("the card itself", card), ("the card of another camera", other),
                         ("a disk with a DCIM folder", body)):
        open_source(app, card, 2)
        app.send("importer second " + folder)
        app.send("sleep 0.3")
        check("%s: refused" % what, "carte" in text(app, "app-import-problem"))
        close(app)
    open_source(app, stick, 1)
    app.send("importer second " + stick)
    app.send("sleep 0.3")
    check("the stick that is read: refused", "source" in text(app, "app-import-problem"))
    close(app)

    open_source(app, card, 2)
    app.send("importer second " + stick)
    app.send("sleep 0.3")
    check.equal("the stick: accepted", text(app, "app-import-problem"), "")
    state = go(app)
    check.equal("copied", (state["phase"], state["done"]), ("finished", 2))
    names = [os.path.basename(name) for name in photos(stick)]
    check.equal("twice, next to what was there", sorted(names), ["T1.PNG", "T2.PNG", "U1.PNG"])
    close(app)
