"""lot 8, the saved versions of a photo: hidden rows of the library, that are
neither counted, nor exported, nor put in an album."""

import os
import sqlite3
import sys

import app as gui

sys.path.insert(0, gui.HERE)
from test_lot8_albums import album, albums, base, menu_row, new, on_screen, pick, rows, until  # noqa: E402
from test_lot8_export import done, exports, listing, open_sheet  # noqa: E402

APP = {"pictures": 6, "raw": False}


def mark(app, photo):
    """DT_IMAGE_REMOVE"""
    db = sqlite3.connect(base(app), timeout=20)
    try:
        db.execute("update images set flags = flags | 256 where id = %d" % photo)
        db.commit()
    finally:
        db.close()


def exported(app, folder):
    app.click_on("app-exporter-go")
    answer = done(app)
    return answer["exported"], answer["failed"], len([f for f in listing(exports(app)) if folder in f])


def open_export(app):
    app.send("sheet exporter")
    app.wait(lambda s: s["sheet"] == "exporter")
    app.send("sleep 0.3")


def test_hidden_while_chosen(app, check):
    """a list made before the version was saved"""
    app.send("ready")
    # with all six chosen, darktable has a read open that stops our write
    pick(app, 0, 1)
    two = album(new(app, "Deux"), "Deux")["photos"]
    check.equal("both in the album", len(two), 2)
    mark(app, two[1])
    check.equal("no longer chosen", app.state()["photos"], 1)
    check.equal("not put in an album", album(new(app, "Une"), "Une")["photos"], two[:1])
    open_export(app)
    check.equal("nor exported", exported(app, "")[:2], (1, 0))


def test_hidden_before_the_start(app, check):
    two_id = album(albums(app), "Deux")["id"]
    app.quit()
    db = sqlite3.connect(base(app), timeout=20)
    db.execute("update images set flags = flags & ~256")
    db.execute("insert or ignore into tagged_images (imgid, tagid, position) select id, %d, id << 32 from images"
               % two_id)
    hidden, = db.execute("select max(id) from images").fetchone()
    db.commit()
    db.close()
    mark(app, hidden)
    app.empty = True
    app.start()
    six = album(albums(app), "Deux")
    on_screen(app, "app-album-%d" % six["id"])
    app.send("sleep 0.5")
    words = app.send("text app-zone-left").split()
    check.equal("counts: all the photos, the two albums", [w for w in words if w.isdigit()], ["5", "5", "1"])
    check("photos of the album", len(six["photos"]) == 5 and hidden not in six["photos"], six["photos"])
    open_sheet(app, six["id"])
    check.equal("export of the album", exported(app, "Deux/"), (5, 0, 5))

    app.key("ctrl+a")
    check.equal("chosen by Cmd A", app.wait(lambda s: s["photos"] == 5)["photos"], 5)
    before = len(listing(exports(app)))
    open_export(app)
    check.equal("export of all", exported(app, "")[:2], (5, 0))
    check.equal("five more files", len(listing(exports(app))) - before, 5)

    # the album goes whole, and comes back whole. A .xmp of a hidden version
    # would show it at the next import
    name, = rows(app, "select filename from images where id = %d" % hidden)[0]
    side = app.photos + "/" + name + ".xmp"
    if os.path.exists(side):
        os.remove(side)
    menu_row(app, six["id"], 5)
    until(app, lambda a: len(a["albums"]) == 1)
    tagged = "select count(*) from tagged_images where tagid = %d" % six["id"]
    app.send("sleep 1")
    check("no .xmp of a hidden version", not os.path.exists(side))
    check.equal("deleted, nothing left behind", (len(albums(app)["albums"]), rows(app, tagged)), (1, [(0,)]))
    app.key("ctrl+z")
    until(app, lambda a: len(a["albums"]) == 2)
    check.equal("undone, the version is still of the album", rows(app, tagged), [(6,)])
    app.send("sleep 1")
    check("nor after the undo", not os.path.exists(side))
