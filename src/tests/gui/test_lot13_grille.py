"""the grid by the keys, the photos rejected, the film strip by one click."""

APP = {"pictures": 40, "raw": False}


def _photo(app):
    return app.state()["title"]


def _middle(app, name):
    x, y, width, height = app.grid
    pixels = app.pixels(name, x + width // 2 - 10, y + height // 2 - 10, 20, 20)
    return sum(map(sum, pixels)) / len(pixels) / 3


def test_rejected(app, check):
    app.send("ready")
    app.move(1300, 700)
    app.grid = (254, 48, 178, 178)
    app.send("sleep 0.5")
    bright = _middle(app, "avant")
    x, y, width, height = app.grid
    app.click(x + width // 2, y + height // 2)
    app.key("x")
    app.move(1300, 700)
    app.send("sleep 0.6")
    chosen = _middle(app, "rejetee")
    app.click(x + width * 3, y + height // 2)
    app.move(1300, 700)
    app.send("sleep 0.6")
    grey = _middle(app, "rejetee-pas-choisie")
    check("clearly there, dimmer", 0.38 < (grey - 0x1c) / (bright - 0x1c) < 0.5, (bright, grey, chosen))
