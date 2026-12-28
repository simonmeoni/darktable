"""lot 11: after an undo the .xmp says what the library says."""

import os

from test_lot8_albums import cell

APP = {"pictures": 4, "raw": False}


def xmp(app, name):
    # the sidecars are written by a job that looks once a second
    app.send("sleep 2.5")
    with open(os.path.join(app.photos, name + ".xmp"), encoding="utf-8") as f:
        return f.read()


def kept(app, name):
    part = xmp(app, name).split("<darktable:colorlabels>")
    return len(part) == 2 and "<rdf:li>" in part[1].split("</darktable:colorlabels>")[0]


def test_kept(app, check):
    app.click(*cell(app, 1))
    app.key("p")
    check("kept", kept(app, "photo_02.png"))
    app.key("ctrl+z")
    check.equal("undone in the library", app.state()["flag"], 0)
    check("and in the .xmp", not kept(app, "photo_02.png"))
    app.key("ctrl+shift+z")
    check("redone in the .xmp", kept(app, "photo_02.png"))


def test_note(app, check):
    app.click(*cell(app, 2))
    app.key("4")
    check("a note", 'xmp:Rating="4"' in xmp(app, "photo_03.png"))
    app.key("ctrl+z")
    check("undone", 'xmp:Rating="0"' in xmp(app, "photo_03.png"))
