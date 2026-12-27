"""lot 2, a library without any photo, and a search that finds nothing."""

import os

APP = {"pictures": 3, "empty": True}


def test_first_start(app, check):
    check.equal("no photo", app.state()["count"], 0)
    check("it says what to do", app.where("app-empty-import"))
    app.capture("bibliotheque-vide")


def test_advanced_mode_without_a_photo(app, check):
    app.click_on("app-tool-raccourcis")
    app.click_on("app-sheet-advanced")
    check("advanced mode", app.wait(lambda s: s["advanced"])["advanced"])
    app.click_on("app-leave-advanced")
    check("and back", not app.wait(lambda s: not s["advanced"])["advanced"])


def test_import(app, check):
    app.click_on("app-empty-import")
    check.equal("the button opens the sheet", app.state()["sheet"], "importer")
    app.capture("importer")
    check("a folder or photos", app.where("app-import-folder") and app.where("app-import-photos"))
    app.click_on("app-import-photos")
    app.choose(os.path.join(app.photos, "photo_01.png"))
    check.equal("one photo", app.wait(lambda s: s["count"] == 1)["count"], 1)
    app.send("sleep 0.3")
    check.equal("the sheet closes", app.state()["sheet"], "")
    check.equal("and the text leaves", app.where("app-empty"), None)
    app.click_on("app-tool-importer")
    app.click_on("app-import-folder")
    app.choose(app.photos)
    check.equal("its folder", app.wait(lambda s: s["count"] == 4)["count"], 4)
    app.send("ready")
    app.capture("importees")


def test_search_without_answer(app, check):
    app.click_on("app-search")
    app.xdotool("type", "zzz")
    check.equal("nothing found", app.wait(lambda s: s["count"] == 0)["count"], 0)
    app.send("sleep 0.3")
    check("it says so", app.where("app-empty"))
    check.equal("without asking for an import", app.where("app-empty-import"), None)
    app.capture("recherche-vide")
    app.key("ctrl+a", "BackSpace")
    check.equal("all of them again", app.wait(lambda s: s["count"] == 4)["count"], 4)
    check.equal("no text", app.where("app-empty"), None)
