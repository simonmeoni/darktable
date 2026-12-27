"""lot 8, the albums: made, filled, put in order, renamed, deleted, and each
step taken back exactly."""

import glob
import json
import os
import sqlite3
import time

APP = {"pictures": 6, "raw": False}


def base(app, name="library.db"):
    return [p for d in (".config", "") for p in
            glob.glob(os.path.join(app.home, d, "**", name), recursive=True)][0]


def rows(app, query):
    db = sqlite3.connect("file:%s?mode=ro" % base(app), uri=True, timeout=20)
    try:
        db.execute("attach database 'file:%s?mode=ro' as data" % base(app, "data.db"))
        return db.execute(query).fetchall()
    finally:
        db.close()


def albums(app):
    return json.loads(app.send("albums"))


def until(app, test, timeout=15):
    """the last answer once test(answer) is true, or at the end of the time"""
    end = time.time() + timeout
    while True:
        found = albums(app)
        if test(found) or time.time() > end:
            return found
        time.sleep(0.05)


def tags(found):
    return [a["tag"] for a in found["albums"]]


def album(found, title):
    return [a for a in found["albums"] if a["tag"].split("|")[-1] == title][0]


def on_screen(app, name, there=True, timeout=10):
    end = time.time() + timeout
    while time.time() < end:
        if bool(app.where(name)) == there:
            return True
        time.sleep(0.05)
    return False


def everything(app):
    """all that an album is, position by position"""
    return (rows(app, "select id, name, synonyms, flags from data.tags where name like 'albums|%' order by id"),
            rows(app, "select imgid, tagid, position from tagged_images where tagid in"
                      " (select id from data.tags where name like 'albums|%') order by tagid, imgid"),
            # the place too: darktable's map takes it off what is dropped on the grid
            rows(app, "select id, position, longitude, latitude from images order by id"))


def type_name(app, text):
    """letters can be lost on a loaded machine"""
    for turn in range(5):
        app.key("ctrl+a")
        app.xdotool("type", "--delay", "25", text)
        app.send("sleep 0.2")
        if app.send("text app-album-entry").strip() == text:
            app.key("Return")
            return
    raise AssertionError("the name is not typed: " + app.send("text app-album-entry"))


def new(app, name):
    on_screen(app, "app-album-new")
    app.click_on("app-album-new")
    on_screen(app, "app-album-entry")
    app.wait(lambda s: s["focus"] == "app-album-entry")
    before = len(albums(app)["albums"])
    type_name(app, name)
    return until(app, lambda a: len(a["albums"]) > before)


def cell(app, index):
    """the middle of a photo of the grid"""
    state = app.state()
    columns = state["columns"]
    x, y, width, _ = state["zones"]["photo"]
    size = width / columns
    return round(x + (index % columns + 0.5) * size), round(y + (index // columns + 0.5) * size)


def pick(app, *indexes):
    app.click(*cell(app, indexes[0]))
    for i in indexes[1:]:
        app.xdotool("keydown", "ctrl")
        app.click(*cell(app, i))
        app.xdotool("keyup", "ctrl")
    return app.wait(lambda s: s["photos"] == len(indexes))["photos"]


def drag(app, a, b):
    """slowly enough for GTK to see a drag and what is under it"""
    app.xdotool("mousemove", a[0], a[1])
    app.send("sleep 0.3")
    app.xdotool("mousedown", 1)
    for i in range(1, 13):
        app.xdotool("mousemove", a[0] + (b[0] - a[0]) * i // 12, a[1] + (b[1] - a[1]) * i // 12)
        time.sleep(0.04)
    time.sleep(0.4)
    app.xdotool("mouseup", 1)
    app.send("sleep 0.4")


def take_keyboard(app):
    """after a restart app.window may be a window of the start, gone since: the
    arrows then stay on the first row of a menu"""
    end = time.time() + 10
    while time.time() < end:
        windows = app.xdotool("search", "--onlyvisible", "--class", "darktable").split()
        if windows:
            # the main one is made first
            app.window = min(windows, key=int)
            app.xdotool("windowfocus", app.window)
            if app.xdotool("getwindowfocus").strip() == app.window:
                return
        time.sleep(0.05)
    raise AssertionError("the window does not take the keyboard")


def menu_row(app, album_id, row, button=3):
    """right click on an album, then a row of its menu by the keyboard"""
    app.click_on("app-album-%d" % album_id, button)
    take_keyboard(app)
    time.sleep(0.4)
    app.xdotool("key", *["Tab"] * 0 + ["Down"] * row + ["Return"])
    app.send("sleep 0.3")


def test_nothing_at_first(app, check):
    app.quit()
    db = sqlite3.connect(base(app))
    db.execute("update images set longitude = 4.5 + id, latitude = 45.25, altitude = 12")
    db.commit()
    db.close()
    app.empty = True
    app.start()
    app.places = rows(app, "select id, longitude, latitude, altitude from images order by id")
    check.equal("no album", albums(app)["albums"], [])
    check("Nouvel album is there", on_screen(app, "app-album-new"))
    check("nothing is to come any more", "venir" not in app.send("text app-zone-left"))
    check("no button to leave an album", not on_screen(app, "app-selection-remove", True, 0.5))
    app.capture("vide")


def test_new_album(app, check):
    check.equal("two photos chosen", pick(app, 1, 3), 2)
    found = new(app, "Mer d'hiver à lété")
    check.equal("the album", tags(found), ["albums|Mer d'hiver à lété"])
    grid = found["grid"]
    check.equal("with the chosen photos", album(found, "Mer d'hiver à lété")["photos"], [grid[1], grid[3]])
    found = new(app, "Tirages / à imprimer")
    check.equal("in its folder", tags(found), ["albums|Mer d'hiver à lété", "albums|Tirages|à imprimer"])
    app.send("sleep 0.4")
    text = app.send("text app-zone-left")
    check("folders are written", "Mes albums" in text and "Tirages" in text, text)
    app.capture("deux-albums")


def test_refused_names(app, check):
    before = everything(app)
    on_screen(app, "app-album-new")
    app.click_on("app-album-new")
    app.wait(lambda s: s["focus"] == "app-album-entry")
    type_name(app, "mer D'HIVER à lété")
    app.send("sleep 0.3")
    check("the name is taken: the field stays", app.where("app-album-entry"))
    app.capture("nom-pris")
    app.key("Escape")
    check("Escape leaves it", on_screen(app, "app-album-entry", False))
    check.equal("nothing was written", everything(app), before)
    app.click_on("app-album-new")
    app.wait(lambda s: s["focus"] == "app-album-entry")
    app.key("Return")
    check("an empty name is no album", on_screen(app, "app-album-entry", False))
    check.equal("still nothing", everything(app), before)


def test_show(app, check):
    found = albums(app)
    mer = album(found, "Mer d'hiver à lété")
    app.click_on("app-album-%d" % mer["id"])
    found = until(app, lambda a: len(a["grid"]) == 2)
    check.equal("the grid shows it", (found["shown"], found["grid"]), (mer["id"], mer["photos"]))
    check("Retirer de l'album is there", on_screen(app, "app-selection-remove"))
    app.capture("album-montre")
    app.click_on("app-all-photos")
    found = until(app, lambda a: len(a["grid"]) == 6)
    check.equal("all the photos again", (found["shown"], len(found["grid"])), (0, 6))


def test_add_by_drag_and_undo(app, check):
    found = albums(app)
    prints = album(found, "à imprimer")
    grid = found["grid"]
    states = [everything(app)]
    pick(app, 0, 2)
    place = app.where("app-album-%d" % prints["id"])
    drag(app, cell(app, 0), (place[0] + 60, place[1] + 12))
    found = until(app, lambda a: len(album(a, "à imprimer")["photos"]) == 4)
    was = prints["photos"]
    check.equal("dropped at the end, in their order", album(found, "à imprimer")["photos"],
                was + [p for p in (grid[0], grid[2]) if p not in was])
    states.append(everything(app))
    app.capture("ajout")
    app.key("ctrl+z")
    until(app, lambda a: len(album(a, "à imprimer")["photos"]) == 2)
    check.equal("undone to the last position", everything(app), states[0])
    app.key("ctrl+shift+z")
    until(app, lambda a: len(album(a, "à imprimer")["photos"]) == 4)
    check.equal("done again, the same", everything(app), states[1])
    drag(app, cell(app, 0), (place[0] + 60, place[1] + 12))
    check.equal("twice is once", everything(app), states[1])


def test_order_by_hand(app, check):
    prints = album(albums(app), "à imprimer")
    app.click_on("app-album-%d" % prints["id"])
    until(app, lambda a: a["shown"] == prints["id"] and len(a["grid"]) == 4)
    if app.state()["sort"] != 0:
        app.click_on("app-sort")
        app.send("sleep 0.3")
        app.key("Home", "Return")
        app.wait(lambda s: s["sort"] == 0)
    app.send("sleep 0.5")
    before, a = everything(app), prints["photos"]
    check.equal("the grid is in the order of the album", albums(app)["grid"], a)
    # the last one before the first one
    pick(app, 3)
    first = cell(app, 0)
    drag(app, cell(app, 3), (first[0] - 40, first[1]))
    found = until(app, lambda s: s["grid"] != a)
    check.equal("the last is now the first", found["grid"], [a[3]] + a[:3])
    check.equal("so does the album", album(found, "à imprimer")["photos"], [a[3]] + a[:3])
    app.capture("ordre")
    moved = everything(app)
    check.equal("the photos keep the place they were taken at",
                rows(app, "select id, longitude, latitude, altitude from images order by id"),
                app.places)
    app.key("ctrl+z")
    until(app, lambda s: s["grid"] == a)
    check.equal("undone exactly", everything(app), before)
    app.key("ctrl+shift+z")
    until(app, lambda s: s["grid"] != a)
    check.equal("done again exactly", everything(app), moved)


def test_remove(app, check):
    before = everything(app)
    now = albums(app)["grid"]
    pick(app, 1, 2)
    app.click_on("app-selection-remove")
    found = until(app, lambda a: len(a["grid"]) == 2)
    check.equal("two left the album", found["grid"], [now[0], now[3]])
    check.equal("not the library", rows(app, "select count(*) from images"), [(6,)])
    app.capture("retrait")
    app.key("ctrl+z")
    until(app, lambda a: len(a["grid"]) == 4)
    check.equal("back at their own place", (everything(app), albums(app)["grid"]), (before, now))


def test_menu_rename(app, check):
    before = everything(app)
    prints = album(albums(app), "à imprimer")
    app.click_on("app-album-%d" % prints["id"], 3)
    time.sleep(0.6)
    app.screenshot("menu")
    app.xdotool("key", "Escape")
    time.sleep(0.3)
    app.click_on("app-album-menu-%d" % prints["id"])
    time.sleep(0.6)
    app.screenshot("menu-points")
    # Renommer is the fifth row
    app.xdotool("key", "Tab", "Tab", "Tab", "Tab", "Return")
    on_screen(app, "app-album-entry")
    app.wait(lambda s: s["focus"] == "app-album-entry")
    app.send("sleep 0.2")
    app.capture("renommer")
    type_name(app, "Expo mars")
    found = until(app, lambda a: "albums|Tirages|Expo mars" in tags(a))
    check.equal("renamed in its folder", tags(found)[-1], "albums|Tirages|Expo mars")
    app.send("sleep 0.5")
    found = albums(app)
    check.equal("still on screen", (found["shown"], len(found["grid"])), (prints["id"], 4))
    app.key("ctrl+z")
    until(app, lambda a: "albums|Tirages|à imprimer" in tags(a))
    app.send("sleep 0.5")
    check.equal("undone", everything(app), before)
    check.equal("and still on screen", (albums(app)["shown"], len(albums(app)["grid"])), (prints["id"], 4))


def test_delete(app, check):
    before = everything(app)
    prints = album(albums(app), "à imprimer")
    app.click_on("app-album-menu-%d" % prints["id"])
    time.sleep(0.6)
    app.xdotool("key", "Tab", "Tab", "Tab", "Tab", "Tab", "Return")
    found = until(app, lambda a: len(a["albums"]) == 1 and len(a["grid"]) == 6)
    check.equal("the album is gone", tags(found), ["albums|Mer d'hiver à lété"])
    check.equal("all the photos are there", (len(found["grid"]), rows(app, "select count(*) from images")),
                (6, [(6,)]))
    check.equal("and their files", len(glob.glob(app.photos + "/*.png")), 6)
    app.capture("supprime")
    app.key("ctrl+z")
    until(app, lambda a: len(a["albums"]) == 2)
    check.equal("undone: same photos, same order, same album", everything(app), before)


def test_hurry(app, check):
    """undo and redo of everything, as fast as the keys go"""
    after = everything(app)
    for turn in range(3):
        app.xdotool("key", "--delay", "15", *["ctrl+z"] * 12)
        app.send("ready")
        first = until(app, lambda a: not a["albums"])
        check.equal("turn %d: no album any more" % turn, first["albums"], [])
        app.xdotool("key", "--delay", "15", *["ctrl+shift+z"] * 12)
        app.send("ready")
        app.send("sleep 0.5")
        app.key("ctrl+z")
        until(app, lambda a: len(a["albums"]) == 2)
        check.equal("turn %d: all of it back" % turn, everything(app), after)


def test_after_a_restart(app, check):
    prints = album(albums(app), "à imprimer")
    app.click_on("app-album-%d" % prints["id"])
    shown = until(app, lambda a: a["shown"] == prints["id"] and len(a["grid"]) == 4)["grid"]
    check.equal("a clean end", app.quit(), 0)
    app.empty = True
    app.start()
    found = until(app, lambda a: len(a["grid"]) == 4)
    check.equal("the same album in the same order", (found["shown"], found["grid"]), (prints["id"], shown))
    # the names of the albums are in the .xmp of the photos too
    text = "".join(open(p, encoding="utf-8").read() for p in glob.glob(app.photos + "/*.xmp"))
    check("the .xmp files name the albums", "albums|Tirages|à imprimer" in text)
    log = app.send("log")
    check("darktable said nothing", not log, log)
