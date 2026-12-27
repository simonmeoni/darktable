"""lot 8, the export: an album in one click, whole, read again on the disk, and
the sheet with its settings."""

import glob
import json
import os
import shutil
import sqlite3
import struct
import subprocess
import sys
import time

import app as gui

sys.path.insert(0, gui.HERE)
from test_lot8_albums import (albums, album, base, cell, everything, menu_row, new, on_screen,  # noqa: E402
                              pick, rows, until)

APP = {"pictures": 6, "raw": False}


def export(app):
    return json.loads(app.send("export"))


def exports(app):
    """as the app: the Pictures folder of the person"""
    return os.path.join(app.home, "Pictures", "Exports")


def done(app, timeout=120):
    """the answer at the end of all the exports"""
    end = time.time() + timeout
    while time.time() < end:
        found = export(app)
        if not found["running"]:
            return found
        time.sleep(0.1)
    raise AssertionError("the export does not end: %s" % found)


def listing(folder):
    """hidden ones too"""
    return sorted(os.path.relpath(os.path.join(d, f), folder)
                  for d, _, names in os.walk(folder) for f in names)


def tiff(path):
    """tags of the first directory, without any library"""
    with open(path, "rb") as f:
        data = f.read()
    end = "<" if data[:2] == b"II" else ">"
    at, = struct.unpack(end + "I", data[4:8])
    count, = struct.unpack(end + "H", data[at:at + 2])
    found = {}
    for i in range(count):
        tag, kind, n = struct.unpack(end + "HHI", data[at + 2 + 12 * i:at + 10 + 12 * i])
        raw = data[at + 10 + 12 * i:at + 14 + 12 * i]
        where, = struct.unpack(end + "I", raw)
        if kind == 3:
            found[tag] = struct.unpack(end + "H", raw[:2] if n < 3 else data[where:where + 2])[0]
        elif kind == 4:
            found[tag] = struct.unpack(end + "I", raw if n == 1 else data[where:where + 4])[0]
        elif kind == 5:
            a, b = struct.unpack(end + "II", data[where:where + 8])
            found[tag] = a / b
        else:
            found[tag] = data[where:where + n] if n > 4 else raw[:n]
    return found


def jpeg_size(path):
    with open(path, "rb") as f:
        data = f.read()
    at = 2
    while data[at + 1] not in (0xc0, 0xc1, 0xc2):
        at += 2 + struct.unpack(">H", data[at + 2:at + 4])[0]
    return struct.unpack(">HH", data[at + 5:at + 9])[::-1]


def names(app, ids):
    found = dict(rows(app, "select id, filename from images"))
    return [os.path.splitext(found[i])[0] for i in ids]


def test_an_album_in_one_click(app, check):
    pick(app, 0, 2, 5)
    found = new(app, "Mer d'hiver")
    mer = album(found, "Mer d'hiver")
    app.names = names(app, mer["photos"])
    app.mer = mer["id"]
    # a filter hides them all, and another photo is chosen
    app.click_on("app-all-photos")
    pick(app, 1)
    chosen = app.state()["photo"]
    before = everything(app)
    menu_row(app, mer["id"], 1)
    answer = done(app)
    check.equal("the message", answer["text"], "3 photos exportées")
    check.equal("no failure", (answer["exported"], answer["failed"], answer["problem"]), (3, 0, ""))
    app.capture("web")
    folder = os.path.join(exports(app), "Mer d'hiver")
    check.equal("the files", listing(folder), sorted(n + "_web.jpg" for n in app.names))
    check.equal("the longest side", max(jpeg_size(folder + "/" + app.names[0] + "_web.jpg")), 300)
    check("the chosen photo did not change", app.state()["photo"] == chosen and app.state()["photos"] == 1)
    check.equal("nor did the album", everything(app), before)


def test_the_three_presets(app, check):
    folder = os.path.join(exports(app), "Mer d'hiver")
    menu_row(app, app.mer, 0)
    check.equal("Tirage", done(app)["text"], "3 photos exportées")
    found = tiff(folder + "/" + app.names[0] + "_tirage.tif")
    check.equal("30 x 20 cm at 300 dpi, 16 bits", (found[256], found[257], found[258], round(found[282])),
                (3543, 2362, 16, 300))
    check("the Adobe profile", b"Adobe RGB" in found[34675])
    menu_row(app, app.mer, 2)
    check.equal("Archive", done(app)["text"], "3 photos exportées")
    found = tiff(folder + "/" + app.names[0] + "_archive.tif")
    check.equal("size of the photo, 16 bits", (found[256], found[257], found[258]), (300, 200, 16))
    check("the ProPhoto profile", b"ProPhoto" in found[34675])
    check("the settings beside it", os.path.getsize(folder + "/" + app.names[0] + "_archive.xmp") > 500)
    check.equal("nothing else, nothing hidden", len(listing(folder)), 3 * 4)


def test_never_replaced(app, check):
    folder = os.path.join(exports(app), "Mer d'hiver")
    before = {f: open(os.path.join(folder, f), "rb").read() for f in listing(folder)}
    menu_row(app, app.mer, 1)
    menu_row(app, app.mer, 1)
    check.equal("again, twice in a hurry", done(app)["text"], "3 photos exportées")
    after = listing(folder)
    check.equal("with a number", [f for f in after if f not in before],
                sorted(n + "_web_%d.jpg" % k for n in app.names for k in (1, 2)))
    check("the first ones did not move", all(open(os.path.join(folder, f), "rb").read() == v
                                             for f, v in before.items()))
