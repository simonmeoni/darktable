"""lot 8, what a second look found, in the smallest window: an edit during an
export, what a TIFF says of the computer, failures before "Arrêter", keys of the
sheet, menus while a name is typed, quitting too early."""

import os
import re
import sqlite3
import subprocess
import sys
import time

import app as gui

sys.path.insert(0, gui.HERE)
from test_lot8_albums import album, albums, base, menu_row, new, on_screen, pick, tags, until  # noqa: E402
from test_lot8_export import (choose, done, export, exports, fill, listing, open_sheet, preset, tiff)  # noqa: E402
from test_lot8_pixels import cli, same  # noqa: E402
from test_lot8_surete import close_messages  # noqa: E402

APP = {"pictures": 40, "raw": True, "width": 1180, "height": 740}


def test_an_edit_during_the_export(app, check):
    """the TIFF and the .xmp of an archive are the same photo"""
    app.send("ready")
    pick(app, 0)
    # opened once: its settings are in the library
    app.send("show photo")
    app.send("ready")
    app.send("show grid")
    # darktable keeps the library to itself once a photo was opened
    app.quit()
    app.empty = True
    app.start()
    pick(app, 0)
    mire = album(new(app, "Mire"), "Mire")["id"]
    folder = exports(app) + "/Mire"
    for turn, delay in enumerate((0.1, 0.5, 1.0)):
        app.send("export album %d 2" % mire)
        time.sleep(delay)
        db = sqlite3.connect(base(app), timeout=20)
        changed = db.execute("update history set enabled = 1 - enabled where operation = 'exposure'").rowcount
        db.commit()
        db.close()
        running = export(app)["running"]
        answer = done(app)
        check("the edit came during the export", changed and running, (changed, running))
        check.equal("exported", (answer["exported"], answer["problem"]), (1, ""))
        name = "a_raw_archive" + ("_%d" % turn if turn else "")
        os.replace(app.photos + "/a_raw.cr2.xmp", app.home + "/before.xmp")
        with open(folder + "/" + name + ".xmp", "rb") as f, open(app.photos + "/a_raw.cr2.xmp", "wb") as g:
            g.write(f.read())
        check("its .xmp gives its pixels", same(folder + "/" + name + ".tif", cli(
            app, "c%d.tif" % turn, "--icc-type", "PROPHOTO_RGB",
            conf=("plugins/imageio/format/tiff/bpp=16", "plugins/imageio/format/tiff/compress=0"))))
        os.replace(app.home + "/before.xmp", app.photos + "/a_raw.cr2.xmp")
    check.equal("nothing else in the folder", len(listing(folder)), 6)


def test_a_tiff_does_not_say_where_it_was_made(app, check):
    pick(app, 1, 2)
    app.mer = album(new(app, "Mer d'hiver à la pointe"), "Mer d'hiver à la pointe")["id"]
    folder = exports(app) + "/Mer d'hiver à la pointe"
    for kind in range(3):
        open_sheet(app, app.mer)
        preset(app, kind)
        choose(app, "app-exporter-format", 0)
        app.click_on("app-exporter-go")
        check.equal("exported", done(app)["failed"], 0)
    found = [f for f in listing(folder) if f.endswith(".tif")]
    check.equal("six TIFF", len(found), 6)
    for f in found:
        with open(folder + "/" + f, "rb") as g:
            data = g.read()
        check("no path in " + f, os.fsencode(app.home) not in data and b".app-" not in data
              and tiff(folder + "/" + f).get(269, b"\0").strip(b"\0") == b"", tiff(folder + "/" + f).get(269))
        said = subprocess.run(["identify", folder + "/" + f], capture_output=True, text=True)
        check("and it is a good file", said.returncode == 0, said.stderr[:300])


def test_failures_before_the_stop(app, check):
    app.click_on("app-all-photos")
    until(app, lambda a: len(a["grid"]) == 41)
    app.key("ctrl+a")
    app.wait(lambda s: s["photos"] == 41)
    app.tout = album(new(app, "Tout"), "Tout")["id"]
    away = [app.photos + "/photo_%02d.png" % i for i in (1, 2, 3)]
    for path in away:
        os.rename(path, path + ".away")
    app.send("export album %d 0" % app.tout)
    while export(app)["done"] < 3:
        time.sleep(0.02)
    app.click_on("app-stop")
    answer = done(app)
    check("the stop is said", answer["text"].startswith("Export arrêté : ") and answer["text"].endswith("sur 41"),
          answer["text"])
    check.equal("and the failures", answer["problem"],
                "3 photos non exportées original introuvable photo_01.png, photo_02.png et 1 autre")
    app.send("sleep 0.3")
    app.capture("arret-et-echecs")
    for path in away:
        os.rename(path + ".away", path)
    # the first message is on top of the other one: "Ouvrir le dossier"
    x, y, width, height = app.where("app-message")
    app.click(x + width - 30, y + height // 2)
    app.send("sleep 0.3")
    app.click_on("app-message-button")
    end = time.time() + 30
    while export(app)["exported"] != 3 and time.time() < end:
        time.sleep(0.05)
    check.equal("Réessayer does those three", done(app)["text"], "3 photos exportées")


def test_keys_of_the_sheet(app, check):
    before = len(listing(exports(app)))
    open_sheet(app, app.mer)
    fill(app, "app-exporter-name", "{nom}_x")
    app.capture("nom-choisi")
    app.key("Escape")
    check("one Escape closes it, from a field", app.wait(lambda s: not s["sheet"])["sheet"] == "")
    open_sheet(app, app.mer)
    app.click_on("app-exporter-size")
    app.send("sleep 0.4")
    app.key("Escape")
    app.send("sleep 0.3")
    check.equal("an open list closes alone", app.state()["sheet"], "exporter")
    app.key("Escape")
    check("then the sheet", app.wait(lambda s: not s["sheet"])["sheet"] == "")
    check.equal("nothing was exported", len(listing(exports(app))), before)
    open_sheet(app, app.mer)
    app.key("Return")
    check("Return exports", app.wait(lambda s: not s["sheet"])["sheet"] == "")
    check.equal("the photos", done(app)["text"], "2 photos exportées")
    open_sheet(app, app.mer)
    fill(app, "app-exporter-name", "{nom}_entree")
    app.key("Return")
    check("from a field too", app.wait(lambda s: not s["sheet"])["sheet"] == "")
    done(app)
    check.equal("under that name", len([f for f in listing(exports(app)) if "_entree." in f]), 2)
    open_sheet(app, app.mer)
    choose(app, "app-exporter-size", 4)
    fill(app, "app-exporter-size-text", "grand")
    app.key("Return")
    app.send("sleep 0.3")
    check.equal("not when something is wrong", (app.state()["sheet"], export(app)["running"]), ("exporter", 0))
    app.key("Escape")
    app.wait(lambda s: not s["sheet"])


def test_the_grid_starts_at_its_first_row(app, check):
    """from an album in its own order to all the photos"""
    close_messages(app)
    # a whole row
    pick(app, *range(app.state()["columns"]))
    three = album(new(app, "Trois"), "Trois")["id"]
    app.click_on("app-album-%d" % three)
    until(app, lambda a: a["shown"] == three)
    app.click_on("app-sort")
    app.send("sleep 0.3")
    app.key("Home", "Return")
    app.send("sleep 0.5")
    app.click_on("app-all-photos")
    until(app, lambda a: not a["shown"])
    app.send("sleep 0.5")
    app.capture("premiere-ligne")
    pick(app, 0)
    check.equal("the first photo is at the top", app.state()["photo"], albums(app)["grid"][0])


def test_a_menu_ends_the_typing(app, check):
    menu_row(app, app.tout, 4)
    on_screen(app, "app-album-entry")
    app.wait(lambda s: s["focus"] == "app-album-entry")
    app.send("sleep 0.2")
    app.capture("renommer")
    app.key("ctrl+a")
    app.xdotool("type", "--delay", "30", "Nouveau")
    app.send("sleep 0.2")
    app.click_on("app-album-menu-%d" % app.mer)
    found = until(app, lambda a: "albums|Nouveau" in tags(a))
    check("the name is used", "albums|Nouveau" in tags(found), tags(found))
    check("and the menu is open at the first click", on_screen(app, "app-menu"))
    app.send("sleep 0.6")
    app.screenshot("menu-apres-nom")
    # its fifth row
    app.xdotool("key", *["Down"] * 4, "Return")
    check("it is the menu of that album", on_screen(app, "app-album-entry"))
    app.wait(lambda s: s["focus"] == "app-album-entry")
    check.equal("whose name is typed", app.send("text app-album-entry").strip(), "Mer d'hiver à la pointe")
    app.key("Escape")
    on_screen(app, "app-album-entry", False)
    # a row, too
    menu_row(app, app.tout, 4)
    app.wait(lambda s: s["focus"] == "app-album-entry")
    app.click_on("app-album-%d" % app.mer)
    check.equal("a click on another album shows it", until(app, lambda a: a["shown"] == app.mer)["shown"], app.mer)
    # a name that is cut has a tooltip: not over the title of the menu
    x, y, width, height = app.where("app-album-%d" % app.mer)
    app.move(x + 60, y + height // 2)
    time.sleep(1.5)
    app.screenshot("info-bulle")
    app.click(x + 60, y + height // 2, 3)
    time.sleep(1.5)
    app.move(x + 64, y + height // 2 + 1)
    time.sleep(1.5)
    app.screenshot("menu-nom-long")
    app.key("Escape")


def test_an_album_comes_behind_an_open_menu(app, check):
    """the rows are built again only once the menu is closed"""
    card = app.home + "/carte"
    os.mkdir(card)
    for i in range(60):
        gui._png(card + "/IMG_%02d.png" % i, 900, 600, 30 + i)
    app.send("sheet importer")
    app.send("importer source " + card)
    app.wait(lambda s: s["tools"]["importer"]["chosen"] == 60)
    on_screen(app, "app-import-album")
    for _ in range(5):
        app.click_on("app-import-album")
        app.key("ctrl+a")
        app.xdotool("type", "--delay", "30", "Bord de mer")
        app.send("sleep 0.3")
        if app.send("text app-import-album").strip() == "Bord de mer":
            break
    check.equal("the name of the new album", app.send("text app-import-album").strip(), "Bord de mer")
    app.click_on("app-import-go")
    app.send("sheet -")
    # the window has to be laid out without the sheet, no hand is that fast
    app.send("sleep 0.2")
    app.click_on("app-album-menu-%d" % app.mer)
    check("the menu is open", on_screen(app, "app-menu"))
    check("the album comes", "albums|Bord de mer" in tags(until(app, lambda a: "albums|Bord de mer" in tags(a))))
    app.wait(lambda s: s["tools"]["importer"]["phase"] not in ("copying", "running"))
    app.send("sleep 1")
    app.screenshot("menu-et-import")
    check("the menu is still there", app.where("app-menu"))
    app.key("Escape")
    on_screen(app, "app-menu", False)
    new_id = album(albums(app), "Bord de mer")["id"]
    check("then the list has it", on_screen(app, "app-album-%d" % new_id))


def test_a_slow_click_during_an_import(app, check):
    """the rows change under the hand: the click counts all the same"""
    missed = 0
    for turn in range(3):
        card = app.home + "/carte%d" % turn
        os.mkdir(card)
        for i in range(30):
            gui._png(card + "/L%d_%02d.png" % (turn, i), 700, 500, 40 + i + turn)
        app.send("sheet importer")
        app.send("importer source " + card)
        app.wait(lambda s: s["tools"]["importer"]["chosen"] == 30)
        app.send("sleep 0.3")
        app.click_on("app-import-go")
        app.send("sheet -")
        app.send("sleep 0.2")
        for _ in range(6):
            x, y, width, height = app.where("app-album-menu-%d" % app.mer)
            app.xdotool("mousemove", x + width // 2, y + height // 2, "mousedown", 1)
            time.sleep(0.15)
            app.xdotool("mouseup", 1)
            missed += not on_screen(app, "app-menu", timeout=2)
            app.key("Escape")
            on_screen(app, "app-menu", False)
        app.wait(lambda s: s["tools"]["importer"]["phase"] not in ("copying", "running"), timeout=30)
    check.equal("no click is lost", missed, 0)
    close_messages(app)


def test_quitting_too_early(app, check):
    close_messages(app)
    app.send("export album %d 0" % app.tout)
    while export(app)["done"] < 2:
        time.sleep(0.02)
    app.key("ctrl+q")
    app.send("sleep 0.3")
    app.capture("quitter")
    check("Ctrl+Q asks", app.where("app-message-button"))
    check("the app is still there, and the export goes on", export(app)["running"] == 1)
    said = app.send("log")
    check("no message of darktable", not re.search("[a-z]", said), said)
    app.click_on("app-message-button")
    try:
        check.equal("Quitter quand même quits", app.process.wait(timeout=60), 0)
    finally:
        app.empty = True
        app.start()
    end = time.time() + 20
    while [f for f in listing(exports(app)) if "/." in "/" + f] and time.time() < end:
        time.sleep(0.1)
    check.equal("nothing is left half done", [f for f in listing(exports(app)) if "/." in "/" + f], [])
    said = [line for line in open(app.log.name, errors="replace")
            if "CRITICAL" in line and "gtk_widget_event" not in line]
    check("no error of GTK", not said, said[:4])
