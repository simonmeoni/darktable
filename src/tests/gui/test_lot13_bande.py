"""the film strip: one click opens a photo, Ctrl and Shift choose several."""

APP = {"pictures": 8, "raw": False}


def _click(app, place, *held):
    """on the photo at that place of the strip, the one that is shown is at 0"""
    x, y, width, height = app.strip
    for key in held:
        app.xdotool("keydown", key)
    app.click(x + width // 2 + place * height, y + height // 2)
    for key in held:
        app.xdotool("keyup", key)
    app.send("sleep 0.3")
    app.send("ready")


def test_click(app, check):
    app.send("show photo")
    app.send("ready")
    zone = app.state()["zones"]["film"]
    app.strip = zone if len(zone) == 4 else app.where("app-zone-film")
    first = app.state()["photo"]
    # the first photo is in the middle of the strip
    _click(app, 2)
    app.capture("ouverte")
    check.equal("one click opens it", app.state()["photo"], first + 2)
    _click(app, 0)
    check.equal("the same one again: nothing", app.state()["photo"], first + 2)
    app.move(700, 300)
    app.send("sleep 0.8")
    check.equal("no late change", app.state()["photo"], first + 2)


def test_several(app, check):
    here = app.state()["photo"]
    _click(app, 1, "ctrl")
    _click(app, 2, "ctrl")
    app.send("sleep 0.6")
    check.equal("Ctrl opens nothing", app.state()["photo"], here)
    app.key("g")
    app.send("sleep 0.6")
    app.capture("grille")


def test_double(app, check):
    app.send("show photo")
    app.send("ready")
    here = app.state()["photo"]
    x, y, width, height = app.strip
    app.click(x + width // 2 + height, y + height // 2, repeat=2)
    app.send("ready")
    app.send("sleep 0.8")
    check("two clicks are not two photos", app.state()["photo"] == here + 1, (here, app.state()["photo"]))
