"""lot 11, a photo of a card is opened from the Finder: the app asks to import
it, and writes nothing on the card."""

import os

from test_lot9_import import files, importer
from test_lot9_surete import make, media, rows

APP = {"pictures": 2}


def start(app, *paths):
    app.quit()
    ordinary, app.photos = app.photos, paths[0]
    app.conf = dict(app.conf, **{"app/import_disks": os.path.join(app.home, "disks"),
                                 "app/import_media": os.path.join(app.home, "media")})
    app.more = paths[1:]
    app.start()
    app.photos, app.more = ordinary, ()


def test_from_a_card(app, check):
    card = make(app, "CANON", ["DCIM/100A/A1.PNG", "DCIM/100A/A2.PNG", "DCIM/200A/B1.PNG"])
    media(app, CANON="1")
    before = files(card)
    for what, paths in (("one", ["DCIM/100A/A2.PNG"]), ("two", ["DCIM/100A/A1.PNG", "DCIM/100A/A2.PNG"])):
        start(app, *[os.path.join(card, p) for p in paths])
        state = app.wait(lambda s: s["sheet"] == "importer")
        check.equal(what + ": the import opens", state["sheet"], "importer")
        app.send("sleep 1")
        app.capture("importer-" + what)
        found = importer(app)
        check.equal(what + ": on the folder of the photo", found["source"], os.path.join(card, "DCIM/100A"))
        check.equal(what + ": with its photos", len(found["cells"]), 2)
        check.equal(what + ": the library does not have them",
                    rows(app, "select filename from images where filename glob 'A[12]*'"), [])
        app.key("Escape")
    check.equal("the card has nothing new", files(card), before)


def test_from_elsewhere(app, check):
    start(app, app.photos + "/photo_02.png")
    state = app.wait(lambda s: s["title"] == "photo_02.png")
    check.equal("an ordinary photo opens", (state["view"], state["title"]), ("photo", "photo_02.png"))
    check.equal("without a sheet", app.state()["sheet"], "")
