"""the grid by the keys, the photos rejected, the film strip by one click."""

APP = {"pictures": 40, "raw": False}


def _photo(app):
    """its number: they came in the order of the names"""
    return app.state()["photo"]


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


def test_keys(app, check):
    app.click(app.grid[0] + 80, app.grid[1] + 80)
    app.move(1300, 700)
    app.send("sleep 0.3")
    check.equal("where it begins", _photo(app), 1)
    # five in a row, 40 in all
    for key, name in (("Down", 6), ("Right", 7), ("Down", 12),
                      ("Up", 7), ("End", 40), ("Down", 40),
                      ("Up", 35), ("Home", 1), ("Up", 1),
                      ("Next", 21), ("Prior", 1), ("Next", 21)):
        app.key(key)
        app.send("sleep 0.2")
        check.equal(key, _photo(app), name)
    app.capture("page")
    app.key("Return")
    app.send("ready")
    check.equal("Enter opens it", (app.state()["view"], _photo(app)), ("photo", 21))
    app.key("Down", "End", "Home", "Prior", "Next", "Return")
    app.send("ready")
    check.equal("nothing of that in the photo", (app.state()["view"], _photo(app)), ("photo", 21))
    app.key("g")
    app.send("sleep 0.5")
    app.key("Down")
    app.send("sleep 0.2")
    check.equal("back in the grid", _photo(app), 26)
