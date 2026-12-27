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


def text(app, name):
    return app.send("text " + name).strip()


def choose(app, name, index):
    """the line of a list, from its first one"""
    app.click_on(name)
    app.send("sleep 0.4")
    app.xdotool("key", "--delay", "40", "Home", *["Down"] * index, "Return")
    app.send("sleep 0.3")


def fill(app, name, value):
    for turn in range(5):
        app.click_on(name)
        app.key("ctrl+a")
        app.xdotool("type", "--delay", "25", value)
        app.send("sleep 0.2")
        if text(app, name) == value:
            return
    raise AssertionError("%s is not typed: %s" % (value, text(app, name)))


def open_sheet(app, album_id):
    menu_row(app, album_id, 3)
    assert app.wait(lambda s: s["sheet"] == "exporter")["sheet"] == "exporter"
    app.send("sleep 0.3")


def preset(app, index):
    x, y, width, height = app.where("app-exporter-presets")
    app.click(x + width * (2 * index + 1) // 6, y + height // 2)
    app.send("sleep 0.2")


def test_all_of_it_whatever_is_shown(app, check):
    """a filter hides every photo of the album"""
    app.click_on("app-search")
    app.xdotool("type", "photo_02")
    until(app, lambda a: len(a["grid"]) == 1)
    menu_row(app, app.mer, 1)
    check.equal("the hidden ones are exported", done(app)["text"], "3 photos exportées")
    check.equal("the filter is still there", len(albums(app)["grid"]), 1)
    app.click_on("app-search")
    app.key("ctrl+a", "BackSpace")
    until(app, lambda a: len(a["grid"]) == 6)
    app.key("Escape")


def test_the_sheet(app, check):
    open_sheet(app, app.mer)
    said = text(app, "app-sheet-exporter")
    check("the title counts the photos", "Exporter l’album « Mer d'hiver » (3 photos)" in said, said)
    example = text(app, "app-exporter-example")
    check("an example and the weight", "Exemple : %s_tirage.tif · environ 151 Mo en tout" % app.names[0] in example,
          example)
    check.equal("the folder", text(app, "app-exporter-folder"), "Images / Exports / Mer d'hiver"
                if "Images" in text(app, "app-exporter-folder") else "Exports / Mer d'hiver")
    app.capture("fenetre-tirage")
    preset(app, 1)
    said = text(app, "app-sheet-exporter")
    check("the place is said", "Le lieu de prise de vue est retiré." in said)
    check("the name follows", "_web.jpg" in text(app, "app-exporter-example"))
    app.capture("fenetre-web")
    preset(app, 2)
    check("the settings go with it", app.where("app-exporter-xmp"))
    app.capture("fenetre-archive")
    for word in ("size", "color", "sharpen", "export ", "profile", "none"):
        check("no English: " + word, word not in text(app, "app-sheet-exporter").lower().replace("exports ", ""))
    app.key("Escape")
    check("Escape closes it", app.wait(lambda s: not s["sheet"]))
    check.equal("nothing started", export(app)["running"], 0)


def test_numbers_and_sizes(app, check):
    """in the order of the album, on another paper with a margin"""
    folder = os.path.join(exports(app), "Mer d'hiver")
    open_sheet(app, app.mer)
    app.click_on("app-exporter-number")
    choose(app, "app-exporter-size", 4)
    check("a size can be written", app.where("app-exporter-size-text"))
    fill(app, "app-exporter-size-text", "grand")
    check("one that means nothing is said", "Écris une taille" in text(app, "app-exporter-problem"))
    fill(app, "app-exporter-size-text", "10 x 15 cm, 200 dpi")
    choose(app, "app-exporter-border", 1)
    fill(app, "app-exporter-name", "{nom} labo")
    check("the example", "01_%s labo.tif" % app.names[0] in text(app, "app-exporter-example"),
          text(app, "app-exporter-example"))
    app.capture("autre-taille")
    app.click_on("app-exporter-go")
    check.equal("exported", done(app)["text"], "3 photos exportées")
    made = ["%02d_%s labo.tif" % (i + 1, n) for i, n in enumerate(app.names)]
    check.equal("numbered", [f for f in listing(folder) if f.endswith(" labo.tif")], made)
    found = tiff(folder + "/" + made[0])
    # 15 x 10 cm at 200 dpi is 1181 x 787; 3:2 inside 1 cm (79 px) of white
    check("inside the paper, margin included",
          (found[256] <= 1181 and found[257] <= 787 and (found[256] == 1181 or found[257] == 787)),
          (found[256], found[257]))
    check.equal("its dpi", round(found[282]), 200)


def test_the_chosen_photos(app, check):
    pick(app, 0, 1)
    app.click_on("app-export")
    app.wait(lambda s: s["sheet"] == "exporter")
    app.send("sleep 0.3")
    said = text(app, "app-sheet-exporter")
    check("two photos", "Exporter 2 photos" in said, said)
    check("no order to number", not app.where("app-exporter-number"))
    preset(app, 1)
    check("the folder follows the preset", text(app, "app-exporter-folder").endswith("Exports / Web"))
    app.click_on("app-exporter-go")
    check.equal("exported", done(app)["text"], "2 photos exportées")
    check.equal("there", len(listing(os.path.join(exports(app), "Web"))), 2)
    # the open one
    app.send("show photo")
    app.send("ready")
    app.click_on("app-export")
    app.wait(lambda s: s["sheet"] == "exporter")
    app.send("sleep 0.3")
    check("one photo", "Exporter 1 photo" in text(app, "app-sheet-exporter"))
    preset(app, 1)
    app.click_on("app-exporter-go")
    check.equal("one is singular", done(app)["text"], "1 photo exportée")
    app.capture("photo-ouverte")
    app.send("show grid")


def test_what_goes_on_the_web(app, check):
    """title and author, and nothing of the place, whatever the original says"""
    app.quit()
    xmp = ('<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">'
           '<rdf:Description xmlns:photoshop="http://ns.adobe.com/photoshop/1.0/"'
           ' xmlns:exif="http://ns.adobe.com/exif/1.0/"'
           ' xmlns:Iptc4xmpCore="http://iptc.org/std/Iptc4xmpCore/1.0/xmlns/"'
           ' xmlns:Iptc4xmpExt="http://iptc.org/std/Iptc4xmpExt/2008-02-29/" photoshop:Headline="PourLaPresse"'
           ' photoshop:City="Quimper1" photoshop:State="Quimper2" photoshop:Country="Quimper3"'
           ' Iptc4xmpCore:Location="Quimper4" exif:GPSLatitude="47,59.7N" exif:GPSLongitude="4,6.1W"'
           ' exif:GPSImgDirection="100/1" exif:GPSAreaInformation="Quimper5">'
           '<Iptc4xmpExt:LocationCreated><rdf:Bag><rdf:li rdf:parseType="Resource">'
           '<Iptc4xmpExt:City>Quimper6</Iptc4xmpExt:City></rdf:li></rdf:Bag></Iptc4xmpExt:LocationCreated>'
           '<Iptc4xmpExt:LocationShown><rdf:Bag><rdf:li rdf:parseType="Resource">'
           '<Iptc4xmpExt:City>Quimper7</Iptc4xmpExt:City></rdf:li></rdf:Bag></Iptc4xmpExt:LocationShown>'
           '</rdf:Description></rdf:RDF></x:xmpmeta>').encode()
    path = os.path.join(app.photos, "photo_01.png")
    data = open(path, "rb").read()
    body = b"iTXtXML:com.adobe.xmp\0\0\0\0\0" + xmp
    open(path, "wb").write(data[:33] + struct.pack(">I", len(body) - 4) + body
                           + struct.pack(">I", gui.zlib.crc32(body)) + data[33:])
    db = sqlite3.connect(base(app))
    first, = db.execute("select id from images where filename = 'photo_01.png'").fetchone()
    db.execute("update images set longitude = -4.1, latitude = 47.99, altitude = 12")
    db.executemany("insert or replace into meta_data (id, key, value) values (?, ?, ?)",
                   [(first, 0, "Zoé & Cie"), (first, 2, "Marée <basse>")])
    db.commit()
    db.close()
    app.empty = True
    app.start()
    folder = os.path.join(exports(app), "Mer d'hiver")
    shutil.rmtree(folder)

    def made(kind):
        paths = glob.glob(folder + "/photo_01_" + kind)
        return open(paths[-1], "rb").read()

    app.send("export album %d 1" % app.mer)
    done(app)
    data = made("web.jpg")
    check("title and author", "Marée &lt;basse&gt;".encode() in data and "Zoé &amp; Cie".encode() in data)
    for word in (b"Quimper", b"GPS", b"Exif\0", b"PourLaPresse", b"darktable:", b"photo_01"):
        check("nothing else: %r" % word, word not in data)
    for index, what in ((1, "Tout"), (2, "Aucune")):
        shutil.rmtree(folder)
        open_sheet(app, app.mer)
        preset(app, 1)
        choose(app, "app-exporter-metadata", index)
        app.click_on("app-exporter-go")
        done(app)
        data = made("web.jpg")
        check("%s: no place" % what, b"Quimper" not in data and b"GPS" not in data, places(data))
        check("%s: the rest" % what, (b"PourLaPresse" in data, b"Zo\xc3\xa9" in data) == (index == 1,) * 2,
              (b"PourLaPresse" in data, b"Zo\xc3\xa9" in data))
        if index == 1:
            tags = exif_tags(data)
            check("Tout: no GPS directory in the EXIF", tags and 0x8825 not in tags, tags)
    open_sheet(app, app.mer)
    preset(app, 1)
    choose(app, "app-exporter-format", 3)
    choose(app, "app-exporter-metadata", 1)
    app.click_on("app-exporter-go")
    check.equal("a PNG", done(app)["failed"], 0)
    data = made("web.png")
    check("PNG: no place, and the rest", not places(data) and b"PourLaPresse" in data)
    app.send("export album %d 2" % app.mer)
    done(app)
    check("Archive keeps the place", 0x8825 in tiff(folder + "/photo_01_archive.tif"))
    check("and in the settings", b"GPSLatitude" in made("archive.xmp"))
    check("so the place of the original is a real trap", places(made("archive.tif")) == list(range(1, 8)),
          places(made("archive.tif")))
    app.send("export album %d 0" % app.mer)
    done(app)
    data = made("tirage.tif")
    check("Tirage does not say the place", b"Quimper" not in data and b"GPSL" not in data
          and 0x8825 not in tiff(folder + "/photo_01_tirage.tif"),
          [data[max(at - 60, 0):at + 60] for at in (data.find(b"Quimper"), data.find(b"GPSL")) if at >= 0])


def places(data):
    return [i for i in range(1, 8) if b"Quimper%d" % i in data]


def exif_tags(data):
    at = data.find(b"Exif\0\0")
    if at < 0:
        return []
    data = data[at + 6:]
    end = "<" if data[:2] == b"II" else ">"
    at, = struct.unpack(end + "I", data[4:8])
    count, = struct.unpack(end + "H", data[at:at + 2])
    return [struct.unpack(end + "H", data[at + 2 + 12 * i:at + 4 + 12 * i])[0] for i in range(count)]


def test_the_profile_of_the_paper(app, check):
    folder = os.path.join(exports(app), "Mer d'hiver")
    # a profile that darktable wrote, under another name: the one of a lab
    data = tiff(glob.glob(folder + "/photo_01_archive.tif")[0])[34675]
    lab = os.path.join(app.home, "Labo été.icc")
    open(lab, "wb").write(data)
    wrong = os.path.join(app.home, "faux.icc")
    open(wrong, "wb").write(b"pas un profil" * 20)
    open_sheet(app, app.mer)
    choose(app, "app-exporter-color", 3)
    app.choose(wrong)
    app.send("sleep 0.5")
    check("a file that is no profile is refused", not app.where("app-exporter-icc")
          and "pas un profil ICC" in text(app, "app-exporter-icc-problem"))
    app.capture("faux-profil")
    choose(app, "app-exporter-color", 3)
    app.choose(lab)
    app.send("sleep 0.5")
    check("its name is shown", app.where("app-exporter-icc-text"), text(app, "app-sheet-exporter"))
    app.capture("profil-papier")
    app.click_on("app-exporter-go")
    check.equal("exported", done(app)["failed"], 0)
    app.send("export album %d 0" % app.mer)
    check.equal("one click uses it too", done(app)["failed"], 0)
    for name in ("photo_01_tirage_1.tif", "photo_01_tirage_2.tif"):
        check.equal("the file holds it: " + name, tiff(folder + "/" + name)[34675], data)
    app.quit()
    app.empty = True
    app.start()
    app.send("export album %d 0" % app.mer)
    check.equal("after a restart", done(app)["failed"], 0)
    check.equal("the same profile", tiff(folder + "/photo_01_tirage_3.tif")[34675], data)


def test_darktable_is_silent(app, check):
    log = app.send("log")
    check("no message of darktable", not log, log)
    # gtk_widget_event: GTK's own, when a list or a dialog closes under a key
    said = [line for line in open(app.log.name, errors="replace")
            if "CRITICAL" in line and "gtk_widget_event" not in line]
    check("nor GTK", not said, said[:4])
    conf = open(glob.glob(os.path.dirname(base(app)) + "/darktablerc")[0]).read()
    check("its own export settings are as they were", "format/tiff/bpp=16" not in conf)
