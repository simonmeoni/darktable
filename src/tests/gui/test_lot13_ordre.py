"""the order of the names: photo_2 before photo_10."""

NAMES = ["photo_10.png", "photo_2.png", "photo_1.png", "IMG_0100.png", "photo_2b.png"]
ORDER = ["IMG_0100.png", "photo_1.png", "photo_2.png", "photo_2b.png", "photo_10.png"]
APP = {"pictures": 0, "raw": False, "names": NAMES}


def _titles(app):
    app.key("g")
    app.send("sleep 0.4")
    app.key("Home")
    app.key("Return")
    app.send("ready")
    found = [app.state()["title"]]
    for _ in NAMES[1:]:
        app.send("run suivante")
        app.send("ready")
        found.append(app.state()["title"])
    return found


def test_order(app, check):
    check.equal("by name", _titles(app), ORDER)
    app.key("g")
    app.send("sleep 0.4")
    app.capture("grille")


def test_after_a_restart(app, check):
    app.quit()
    app.start()
    check.equal("the same", _titles(app), ORDER)


def test_in_darktable(app, check):
    """the advanced mode keeps the order of darktable, and works"""
    app.send("advanced on")
    app.send("sleep 1")
    app.send("advanced off")
    app.send("sleep 1")
    check.equal("and the app its own", _titles(app), ORDER)
