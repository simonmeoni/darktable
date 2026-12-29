"""the name an import gives to its album: short, and that of the folder. The
whole name of an album is told on hover."""

import os

import app as gui
from test_lot13_details import _bubble
from test_lot9_import import make_card, until

APP = {"pictures": 0, "raw": False, "empty": True}
NAME = "Vacances en Bretagne, été 1998"


def _album(app):
    return app.send("text app-import-album").strip()


def _source(app, folder, cells):
    app.send("importer source " + folder)
    until(app, lambda s: not s["scanning"] and len(s["cells"]) == cells)
    app.send("sleep 0.3")


def test_name(app, check):
    folders = [os.path.join(app.home, n) for n in (NAME, "Rouleau 12")]
    for i, folder in enumerate(folders):
        os.mkdir(folder)
        gui._png(os.path.join(folder, "scan_%d.png" % i), 300, 200, i + 1)
    disks, card = make_card(app)
    app.quit()
    app.start({"app/import_disks": disks})
    app.click_on("app-tool-importer")
    app.send("sleep 0.5")
    check("a day, short", len(_album(app)) <= 10 and _album(app)[0].isdigit(), _album(app))
    day = _album(app)
    _source(app, card, 12)
    check.equal("a card has no name of its own", _album(app), day)
    _source(app, folders[1], 1)
    check.equal("the folder", _album(app), "Rouleau 12")
    app.click_on("app-import-album")
    app.key("ctrl+a")
    app.xdotool("type", "Le mien")
    _source(app, folders[0], 1)
    check.equal("what was typed stays", _album(app), "Le mien")
    app.key("ctrl+a")
    app.key("BackSpace")
    app.key("Escape", "Escape")
    app.send("sleep 0.4")
    if app.state()["sheet"] != "importer":
        app.click_on("app-tool-importer")
        app.send("sleep 0.5")
    _source(app, folders[0], 1)
    check.equal("the other one", _album(app), NAME)
    app.capture("import")
    app.click_on("app-import-go")
    until(app, lambda s: s["phase"] == "finished")
    app.key("Escape")
    app.send("sleep 0.6")
    app.capture("albums")


def test_hover(app, check):
    app.send("tool albums")
    app.send("sleep 0.4")
    if not app.where("app-zone-left"):
        app.send("tool albums")
        app.send("sleep 0.4")
    # the first album, under its title
    x, y, width, height = app.where("app-zone-left")
    found = _bubble(app, "survol", x + 80, y + 103)
    check("the whole name of a cut one", found[0] > 150, found)
