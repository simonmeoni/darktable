"""an original that is away for a while: once it is back, all works again
without a new start."""

import os

from test_lot8_albums import album, cell, new, pick
from test_lot8_export import done

APP = {"pictures": 3}


def _colors(app, name):
    """of its picture in the grid: the sign of a lost photo is black and white"""
    x, y = cell(app, 0)
    seen = app.pixels(name, x - 40, y - 25, 80, 50)
    return sum(max(p) - min(p) > 24 for p in seen) / len(seen)


def test_back(app, check):
    pick(app, 0)
    app.mer = album(new(app, "Mer"), "Mer")["id"]
    app.send("show photo")
    app.send("ready")
    path = os.path.join(app.photos, app.state()["title"])
    app.send("show grid")
    app.quit()
    # no picture of it is kept from one run to the next
    os.system("rm -rf %s/.cache/*/mipmaps*" % app.home)
    for broken in (False, True):
        whole = open(path, "rb").read()
        os.unlink(path)
        if broken:
            with open(path, "wb") as f:
                f.write(whole[:60])
        app.start()
        app.send("sleep 1")
        app.send("export album %d 1" % app.mer)
        found = done(app)
        check.equal("the export fails", (found["exported"], found["failed"]), (0, 1))
        pick(app, 0)
        app.send("show photo")
        app.send("sleep 0.5")
        check.equal("it does not open", app.state()["view"], "grid")
        with open(path, "wb") as f:
            f.write(whole)
        app.send("show photo")
        app.send("ready")
        check.equal("it opens again", app.state()["view"], "photo")
        check("and is seen", app.state()["shown"][2] > 100, app.state()["shown"])
        app.capture("rouverte")
        app.send("show grid")
        app.send("sleep 1")
        found = _colors(app, "grille-abimee" if broken else "grille")
        check("the grid shows it", found > 0.2, found)
        app.send("export album %d 1" % app.mer)
        found = done(app)
        check.equal("it is exported", (found["exported"], found["failed"]), (1, 0))
        app.quit()
    app.start()


def test_while_browsing(app, check):
    """the photo is missing when the arrow comes to it"""
    app.send("show grid")
    pick(app, 0)
    app.send("show photo")
    app.send("ready")
    path = os.path.join(app.photos, app.state()["title"])
    app.send("show grid")
    pick(app, 1)
    app.send("show photo")
    app.send("ready")
    os.rename(path, path + ".away")
    app.send("run precedente")
    app.send("sleep 1.5")
    app.send("show grid")
    app.send("sleep 0.5")
    os.rename(path + ".away", path)
    pick(app, 0)
    app.send("show photo")
    app.send("ready")
    check.equal("it opens again", (app.state()["view"], app.state()["title"]),
                ("photo", os.path.basename(path)))
    check("and is seen", app.state()["shown"][2] > 100, app.state()["shown"])
    app.send("show grid")
    app.send("sleep 1")
    app.capture("grille-parcours")
