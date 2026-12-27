"""lot 9: sorting with the keyboard, filters, several photos, lost originals."""

import glob
import hashlib
import json
import os
import shutil
import sqlite3
import struct
import subprocess
import time

import app as gui

APP = {"pictures": 9, "keep": ("exposure",),
       "sidecar": os.path.join(gui.SOURCE, "src", "tests", "benchmark", "darktable-bench-4.2.xmp")}
GREEN = 2


def rows(app, query):
    path = [p for d in (".config", "") for p in
            glob.glob(os.path.join(app.home, d, "**", "library.db"), recursive=True)][0]
    base = sqlite3.connect("file:%s?mode=ro" % path, uri=True, timeout=20)
    try:
        return base.execute(query).fetchall()
    finally:
        base.close()


def shown(app):
    return json.loads(app.send("filtres"))


def by_name(app):
    return dict(rows(app, "select filename, id from images"))


def camera_jpeg(path):
    """a jpeg as a camera makes it: with a date and an exposure"""
    subprocess.run(["convert", "-size", "300x200", "gradient:orange-navy", path], check=True)
    date = b"2026:12:26 10:11:12\0"
    # one entry that leads to two others, then what they point to
    first = struct.pack(">H", 1) + struct.pack(">HHII", 0x8769, 4, 1, 26) + bytes(4)
    second = (struct.pack(">H", 2) + struct.pack(">HHII", 0x829A, 5, 1, 56)
              + struct.pack(">HHII", 0x9003, 2, len(date), 64) + bytes(4))
    tiff = b"MM\0*" + struct.pack(">I", 8) + first + second + struct.pack(">II", 1, 250) + date
    exif = b"Exif\0\0" + tiff
    with open(path, "rb") as f:
        data = f.read()
    with open(path, "wb") as f:
        f.write(data[:2] + b"\xff\xe1" + struct.pack(">H", len(exif) + 2) + exif + data[2:])


def digests(folder):
    found = {}
    for path in glob.glob(os.path.join(folder, "*")):
        if not path.endswith(".xmp"):
            with open(path, "rb") as f:
                found[os.path.basename(path)] = hashlib.sha256(f.read()).hexdigest()
    return found


def test_twelve_photos(app, check):
    app.quit()
    shutil.copy(gui.RAW, os.path.join(app.photos, "b_raw.cr2"))
    camera_jpeg(os.path.join(app.photos, "c_phone.jpg"))
    app.start()
    app.before = digests(app.photos)
    check.equal("12 photos", app.wait(lambda s: s["count"] == 12)["count"], 12)
    app.send("ready")


def test_sort_with_the_keyboard(app, check):
    """nothing but keys from here to the end of the function"""
    app.key("ctrl+a")
    check.equal("Cmd A chooses all of them", app.wait(lambda s: s["photos"] == 12)["photos"], 12)
    app.key("d")
    app.wait(lambda s: s["view"] == "photo")
    app.send("ready")
    order = shown(app)
    app.key("Home")
    while app.state()["photo"] != order[0]:
        app.key("Left")
        app.send("ready")
    keys = ["5", "3", "4", "0", "p", "x", "1", "2", "p", "x", "3", "u"]
    for i, key in enumerate(keys):
        state = app.wait(lambda s: s["photo"] == order[i])
        check.equal("photo %d" % (i + 1), state["photo"], order[i])
        app.key(key)
        if i < 11:
            app.key("Right")
            app.send("ready")
    app.key("g")
    check.equal("back in the grid", app.wait(lambda s: s["view"] == "grid")["view"], "grid")
    app.send("sleep 0.5")
    flags = dict(rows(app, "select id, flags from images"))
    kept = {r[0] for r in rows(app, "select imgid from color_labels where color = %d" % GREEN)}
    for i, key in enumerate(keys):
        found = flags[order[i]]
        if key.isdigit():
            check.equal("note %s of photo %d" % (key, i + 1), found & 15, int(key))
        elif key == "x":
            check("photo %d is rejected, not deleted" % (i + 1), found & 8)
        else:
            check.equal("photo %d kept: %s" % (i + 1, key == "p"), order[i] in kept, key == "p")
    check.equal("no file was touched", digests(app.photos), app.before)
    app.capture("triees")


def test_filters(app, check):
    app.click_on("app-tool-filtres")
    app.send("sleep 0.3")
    rating = "select id from images where flags & 8 = 0 and flags & 7 >= %d"
    changed = ("select imgid from history_hash where (basic_hash is null or current_hash <> basic_hash)"
               " and (auto_hash is null or current_hash <> auto_hash)")
    raw = "select id from images where filename like '%.cr2'"
    stars = app.where("app-filter-stars")

    def star(n):
        app.click(stars[0] + stars[2] * (2 * n - 1) // 10, stars[1] + stars[3] // 2)

    def same(what, query):
        wanted = sorted(r[0] for r in rows(app, query))
        found = sorted(app.wait(lambda s: s["count"] == max(len(wanted), 0)) and shown(app))
        check.equal("%s: %d in the database" % (what, len(wanted)), found, wanted)
        return wanted

    for n in (3, 5):
        star(n)
        check("some have %d stars" % n, same("%d stars or more" % n, rating % n))
    app.capture("filtre-note")
    check("the icon is lit", app.state()["tools"]["filtres"]["lit"])
    app.click_on("app-tool-filtres")
    app.send("sleep 0.2")
    state = app.state()["tools"]["filtres"]
    check("still lit when the bar is closed", state["lit"] and not state["open"])
    app.click_on("app-tool-filtres")
    app.send("sleep 0.2")
    star(5)
    check.equal("the same star again: all of them", app.wait(lambda s: s["count"] == 12)["count"], 12)

    for name, query in (
            ("kept", "select imgid from color_labels where color = %d" % GREEN),
            ("rejected", "select id from images where flags & 8"),
            ("changed", changed), ("raw", raw),
            ("scan", "select id from images where filename like '%.png'")):
        app.click_on("app-filter-" + name)
        check(name + " finds some", same(name, query))
        app.capture("filtre-" + name)
        app.click_on("app-filter-" + name)
    star(3)
    app.click_on("app-filter-raw")
    same("3 stars and raw", rating % 3 + " and filename like '%.cr2'")
    app.click_on("app-filter-clear")
    check.equal("all again", app.wait(lambda s: s["count"] == 12)["count"], 12)
    app.send("sleep 0.2")
    check("the icon is dark", not app.state()["tools"]["filtres"]["on"].count(True))
    app.click_on("app-tool-filtres")
    app.send("sleep 0.2")
    check("nothing lit", not app.state()["tools"]["filtres"]["lit"])


def test_hdr(app, check):
    ids = by_name(app)
    order = shown(app)
    app.key("ctrl+a")
    app.wait(lambda s: s["photos"] == 12)
    app.send("sleep 0.2")
    app.click_on("app-selection-hdr")
    app.send("sleep 0.3")
    app.capture("hdr-refus")
    check.equal("nothing is made of pictures", len(glob.glob(app.photos + "/*.dng")), 0)
    check.equal("the raws come first", order[:2], [ids["a_raw.cr2"], ids["b_raw.cr2"]])
    app.click_on("app-tool-filtres")
    app.send("sleep 0.3")
    app.click_on("app-filter-raw")
    app.wait(lambda s: s["count"] == 2)
    app.key("ctrl+a")
    app.wait(lambda s: s["photos"] == 2)
    app.send("sleep 0.3")
    app.click_on("app-selection-hdr")
    end = time.time() + 60
    while time.time() < end and not rows(app, "select id from images where filename like '%.dng'"):
        time.sleep(0.5)
    made = glob.glob(app.photos + "/*.dng")
    check.equal("one new photo", len(made), 1)
    now = digests(app.photos)
    check.equal("the originals are kept", {k: now.get(k) for k in app.before}, app.before)
    app.click_on("app-filter-clear")
    app.click_on("app-tool-filtres")
    check.equal("13 photos", app.wait(lambda s: s["count"] == 13)["count"], 13)
    check("said in the words of the app only", "HDR" not in app.send("log"), app.send("log"))
    app.send("sleep 0.2")
    app.capture("hdr")


def test_lost_original(app, check):
    query = ("select i.id, i.flags, f.folder || '/' || i.filename, h.current_hash from images i"
             " join film_rolls f on f.id = i.film_id left join history_hash h on h.imgid = i.id"
             " order by i.id")
    before = rows(app, query)
    moved = os.path.join(app.home, "ailleurs", "photos")
    os.makedirs(os.path.dirname(moved))
    os.rename(app.photos, moved)
    ids = by_name(app)
    app.key("ctrl+a")
    app.key("Escape")
    app.send("sleep 0.3")
    zone = app.state()["zones"]["photo"]
    # the second one: the new photo, a_raw-hdr.dng, comes before
    cell = zone[0] + zone[2] * 3 // 10, zone[1] + 80
    app.click(*cell)
    state = app.wait(lambda s: s["photos"] == 1 and s["tools"]["selection"]["missing"])
    check.equal("the photo is said to be lost", state["tools"]["selection"]["missing"], ids["a_raw.cr2"])
    app.send("sleep 0.3")
    app.capture("introuvable")
    app.click(*cell, repeat=2)
    app.send("sleep 1")
    app.capture("introuvable-ouverte")
    check.equal("it does not open", app.state()["view"], "grid")

    app.click_on("app-selection-find")
    app.choose(os.path.join(moved, "photo_01.png"))
    app.wait(lambda s: not s["tools"]["selection"]["searching"])
    app.send("sleep 0.3")
    app.capture("pas-la-bonne")
    check.equal("another photo is refused", rows(app, query), before)

    app.click_on("app-selection-find")
    app.choose(os.path.join(moved, "a_raw.cr2"))
    app.wait(lambda s: not s["tools"]["selection"]["missing"])
    app.send("sleep 0.5")
    after = rows(app, query)
    check.equal("found, and those of the same folder too",
                [r[2] for r in after], [r[2].replace(app.photos, moved) for r in before])
    check.equal("same notes, same settings", [(r[0], r[1], r[3]) for r in after],
                [(r[0], r[1], r[3]) for r in before])
    check.equal("still in the grid", app.wait(lambda s: s["count"] == 13)["count"], 13)
    app.capture("retrouvee")
    app.key("ctrl+z")
    app.send("sleep 0.5")
    check.equal("undone", rows(app, query), before)
    app.key("ctrl+shift+z")
    app.send("sleep 0.5")
    check.equal("redone", rows(app, query), after)
    app.send("ready")
    app.click(*cell)
    app.wait(lambda s: s["photos"] == 1)
    app.key("d")
    check.equal("it opens", app.wait(lambda s: s["view"] == "photo")["view"], "photo")
    app.send("ready")
    app.key("Escape")
    check.equal("Escape: the grid", app.wait(lambda s: s["view"] == "grid")["view"], "grid")


def test_lost_in_the_film_strip(app, check):
    """the next photo is not there: said once, with its button"""
    folder = os.path.join(app.home, "ailleurs", "photos")
    os.rename(os.path.join(folder, "b_raw.cr2"), os.path.join(app.home, "b_raw.cr2"))
    app.key("d")
    app.wait(lambda s: s["view"] == "photo")
    app.send("ready")
    before = app.state()["photo"]
    app.key("Right")
    app.send("sleep 1")
    app.capture("introuvable-photo")
    check("a message with Retrouver", "Original introuvable : b_raw.cr2" in app.send("text app-messages"),
          (before, app.state()["photo"]))
    app.key("Escape")
    app.wait(lambda s: s["view"] == "grid")
