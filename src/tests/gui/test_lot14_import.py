"""a folder of this computer is not copied unless it is asked, a card always is."""

import os

import app as gui
from test_lot9_surete import close, files_choice, go, importer, make, media, open_source, rows

APP = {"pictures": 1, "raw": False}


def test_choice(app, check):
    media(app, CARTE="1")
    card = make(app, "CARTE", ["DCIM/1/C1.PNG"], 10)
    folder, other = (os.path.join(app.home, name) for name in ("scans", "autres"))
    for k, path in enumerate((folder, other)):
        os.makedirs(path)
        gui._png(path + "/S%d.PNG" % k, 300, 200, 20 + k)
    open_source(app, folder, 1, own=True)
    check.equal("a folder stays where it is", files_choice(app), "in place")
    app.capture("dossier")
    open_source(app, card, 1, own=True)
    check.equal("a card is copied", (importer(app)["copy"], importer(app)["in_place"]), (True, False))
    open_source(app, folder, 1, own=True)
    check.equal("the folder again", files_choice(app), "in place")
    check.equal("copies may be asked", files_choice(app, "Up", "Return"), "copies")
    open_source(app, other, 1, own=True)
    check.equal("for that folder only", files_choice(app), "in place")
    state = go(app)
    check.equal("in the library", (state["phase"], state["done"]), ("finished", 1))
    check.equal("from where it is", rows(app, "select count(*) from images i join film_rolls f"
                                              " on f.id = i.film_id where f.folder = '%s'" % other), [(1,)])
    close(app)


def test_link(app, check):
    """a folder here with only links to the photos of a card"""
    folder = os.path.join(app.home, "raccourcis")
    os.makedirs(folder)
    os.symlink(os.path.join(app.home, "disks", "CARTE", "DCIM", "1", "C1.PNG"), folder + "/L1.PNG")
    open_source(app, folder, 1, own=True)
    check.equal("copied: they are on the card", (importer(app)["copy"], importer(app)["in_place"]),
                (True, False))
    close(app)
