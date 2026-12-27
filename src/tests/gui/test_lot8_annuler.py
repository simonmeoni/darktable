"""lot 8, the albums: what other parts of darktable do to the tags between a step
and its undo. An album never gets the photos, the name nor the number of another."""

import sqlite3
import sys

import app as gui

sys.path.insert(0, gui.HERE)
from test_lot8_albums import (album, albums, base, menu_row, new, on_screen, pick, rows, type_name,  # noqa: E402
                              until)
from test_lot8_export import done  # noqa: E402

APP = {"pictures": 6, "raw": False}


def titles(found):
    return [a["tag"].split("|")[-1] for a in found["albums"]]


def write(app, query, data=False):
    db = sqlite3.connect(base(app, "data.db" if data else "library.db"), timeout=20)
    try:
        db.execute(query)
        db.commit()
    finally:
        db.close()


def renamed(app, name):
    on_screen(app, "app-album-entry")
    app.wait(lambda s: s["focus"] == "app-album-entry")
    app.send("sleep 0.2")
    type_name(app, name)


def remove_album(app, album_id):
    menu_row(app, album_id, 5)


def test_undo_when_the_number_is_taken(app, check):
    """darktable gives the number of a tag that is gone to the next one"""
    pick(app, 0, 1)
    old = album(new(app, "Avant"), "Avant")
    app.send("sleep 0.4")
    pick(app, 2, 3)
    first = album(new(app, "Dossier / Nombre"), "Nombre")
    app.send("sleep 0.4")
    pick(app, 4)
    menu_row(app, first["id"], 4)
    renamed(app, "Nombre deux")
    until(app, lambda a: "Nombre deux" in titles(a))
    remove_album(app, first["id"])
    until(app, lambda a: "Nombre deux" not in titles(a))
    # another part of darktable makes a tag, and marks a photo with it
    write(app, "insert into tags (name) values ('autre')", data=True)
    other, = rows(app, "select id from data.tags where name = 'autre'")[0]
    check.equal("the same number", other, first["id"])
    write(app, "insert into tagged_images (imgid, tagid, position) values (%d, %d, 0)" % (old["photos"][0], other))

    app.key("ctrl+z")
    found = until(app, lambda a: "Nombre deux" in titles(a))
    back = album(found, "Nombre deux") if "Nombre deux" in titles(found) else None
    check("the album is back, under its name", back and back["tag"] == "albums|Dossier|Nombre deux", found["albums"])
    check.equal("with its photos", back and back["photos"], first["photos"])
    if not back:
        return
    check("under another number", back["id"] != other)
    check.equal("the other tag has its own photo only",
                [i for i, in rows(app, "select imgid from tagged_images where tagid = %d" % other)],
                [old["photos"][0]])
    # the steps before that one know its new number
    app.key("ctrl+z")
    check("the name before", "Nombre" in titles(until(app, lambda a: "Nombre" in titles(a))))
    app.key("ctrl+z")
    until(app, lambda a: "Nombre" not in titles(a))
    check.equal("its creation is undone, not that of another",
                rows(app, "select name from data.tags where id = %d" % other), [("autre",)])
    # the number of the creation is taken again, and so is the name
    write(app, "insert into tags (name) values ('albums|Dossier|Nombre')", data=True)
    app.key("ctrl+shift+z")
    found = until(app, lambda a: "Nombre (2)" in titles(a))
    again = album(found, "Nombre (2)")
    check.equal("done again beside the one that took its name", again and again["photos"], first["photos"])
    check.equal("that one gets nothing", album(found, "Nombre")["photos"], [])
    app.key("ctrl+shift+z")
    check.equal("renamed again", album(until(app, lambda a: "Nombre deux" in titles(a)), "Nombre deux")["photos"],
                first["photos"])
    app.key("ctrl+shift+z")
    until(app, lambda a: "Nombre deux" not in titles(a))
    app.key("ctrl+z")
    check.equal("and back", album(until(app, lambda a: "Nombre deux" in titles(a)), "Nombre deux")["photos"],
                first["photos"])
    check.equal("the other tag never moved",
                [i for i, in rows(app, "select imgid from tagged_images where tagid = %d" % other)],
                [old["photos"][0]])


def test_undo_after_an_export(app, check):
    """the first export makes tags of its own"""
    web = album(albums(app), "Avant")["id"]
    pick(app, 1, 5)
    last = album(new(app, "Dernier"), "Dernier")
    app.send("sleep 0.4")
    remove_album(app, last["id"])
    until(app, lambda a: "Dernier" not in titles(a))
    app.send("export album %d 1" % web)
    check.equal("exported", done(app)["failed"], 0)
    app.key("ctrl+z")
    found = until(app, lambda a: "Dernier" in titles(a))
    check.equal("the album is back with its photos", [a["photos"] for a in found["albums"]
                                                      if a["tag"] == "albums|Dernier"], [last["photos"]])
    check.equal("the tag of the export is on what was exported only",
                sorted(i for i, in rows(app, "select imgid from tagged_images i join data.tags t on t.id = i.tagid"
                                             " where t.name = 'darktable|exported'")),
                sorted(album(found, "Avant")["photos"]))
    log = app.send("log")
    check("darktable said nothing", not log, log)
