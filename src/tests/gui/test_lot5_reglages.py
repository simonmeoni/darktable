"""Lot 5: the panel "Réglages" under the hand of a person."""

import os

APP = {"pictures": 2}


def _state(app):
    app.send("ready")
    return app.state()["tools"]["reglages"]["reglages"]


def _values(app):
    return _state(app)["values"]


def _rail(app, key, at):
    """a place on the rail of a slider, 0 to 1"""
    x, y, width, height = app.where("app-reglages-" + key)
    # the handle stops 7 px before the end of the rail
    return round(x + 7 + at * (width - 14)), y + height - 10


def _eye(app, section):
    x, y, width, height = app.where("app-reglages-" + section)
    app.click(x + width - 23, y + 20)
    # a mouse leaves a button before that button goes pale: GTK loses the next
    # click otherwise
    app.move(x - 100, y)


def _photo(app, name):
    app.send("ready")
    x, y, width, height = app.state()["shown"]
    return app.pixels(name, int(x) + 20, int(y) + 20, int(width) - 40, int(height) - 40)


def _mean(pixels):
    return [sum(p[c] for p in pixels) / len(pixels) for c in range(3)]


def test_open(app, check):
    app.send("show photo")
    app.send("tool reglages")
    values = _values(app)
    check("all is at zero", all(v == 0 for k, v in values.items()
                                    if k not in ("tmp", "len", "fra")), values)
    check("the optics are corrected", values["len"] == 1 and values["fra"] == 1)
    check("the temperature is the one of the camera", 4000 < values["tmp"] < 6500, values["tmp"])
    app.capture("neutre")


def test_drag_is_one_undo(app, check):
    before = _photo(app, "avant")
    app.drag(*_rail(app, "exp", 0.5), *_rail(app, "exp", 0.7), steps=25)
    state = _state(app)
    after = _photo(app, "apres")
    check("the value follows the hand", 1.2 < state["values"]["exp"] < 2, state["values"]["exp"])
    check("the photo is lighter", _mean(after)[1] > _mean(before)[1] + 20,
          (_mean(before), _mean(after)))
    app.key("ctrl+z")
    check("one undo brings the value back", _values(app)["exp"] == 0, _values(app)["exp"])
    check("and the very same photo", _photo(app, "annule") == before)
    app.key("ctrl+shift+z")
    check("redo does it again", _values(app)["exp"] == state["values"]["exp"])
    check("with the same photo", _photo(app, "refait") == after)
    app.key("ctrl+z")


def test_drag_back_to_the_start(app, check):
    # the slider says nothing then, and the next gesture has its own undo
    x, y = _rail(app, "exp", 0.5)
    app.click(x, y)
    start = _values(app)["exp"]
    # not a double click
    app.send("sleep 0.7")
    app.xdotool("mousemove", x, y, "mousedown", 1)
    for dx in (10, 30, 60, 30, 10, 1):
        app.xdotool("mousemove", x + dx, y)
        app.send("sleep 0.05")
    app.xdotool("mouseup", 1)
    app.send("sleep 0.5")
    # one pixel away: the slider of the frame does not say when it is on it
    check("back at the start", abs(_values(app)["exp"] - start) <= 0.05,
          (_values(app)["exp"], start))
    app.send("reglages-set exp 0")
    app.send("sleep 0.7")
    app.drag(*_rail(app, "vib", 0.5), *_rail(app, "vib", 0.8))
    vibrance = _values(app)["vib"]
    app.drag(*_rail(app, "exp", 0.5), *_rail(app, "exp", 0.6))
    app.key("ctrl+z")
    values = _values(app)
    check("only the last gesture is undone", values["exp"] == 0 and values["vib"] == vibrance
          and vibrance > 40, values)
    app.key("ctrl+z")
    check("then the one before", _values(app)["vib"] == 0)
    app.send("reglages-set exp 0")


def test_double_click_and_typing(app, check):
    app.send("reglages-set tmp 8000 exp 1")
    x, y = _rail(app, "tmp", 0.3)
    app.click(x, y - 25, repeat=2)
    state = _state(app)
    check("a double click: the temperature of the camera", state["values"]["tmp"] == state["camera"],
          state["values"]["tmp"])
    x, y, width, height = app.where("app-reglages-exp")
    app.click(x + width - 12, y + 10)
    app.key("ctrl+a")
    app.xdotool("type", "--", "-1,25")
    app.key("Return")
    check("a typed value", _values(app)["exp"] == -1.25, _values(app)["exp"])
    app.send("ready")
    app.key("ctrl+z")
    app.send("ready")
    check("Return gives the keys back: undo is for the photo", _values(app)["exp"] == 1,
          _values(app)["exp"])
    app.send("reglages-set exp 0")


def test_leaving_a_value(app, check):
    # the text is rounded, the value is not: looking at it must not change it
    app.send("reglages-set tmp 6497")
    app.send("ready")
    before = app.state()["history_hash"]
    value = _state(app)["values"]["tmp"]
    x, y, width, _ = app.where("app-reglages-tmp")
    for key in ("Tab", "Return", "Escape"):
        app.click(x + width - 14, y + 10)
        app.send("sleep 0.3")
        app.key(key)
        app.send("ready")
        check("%s: the value stays" % key, _state(app)["values"]["tmp"] == value,
              _state(app)["values"]["tmp"])
        check("  and the photo", app.state()["history_hash"] == before)
    app.send("reglages-set tmp %g" % _state(app)["camera"])
    app.send("ready")


def test_tab_from_value_to_value(app, check):
    app.send("reglages-set exp 0 con 0 hl 0")
    app.send("ready")
    app.send("sleep 0.7")
    stars = app.state()["stars"]
    x, y, width, _ = app.where("app-reglages-exp")
    app.click(x + width - 14, y + 10)
    app.send("sleep 0.3")
    # typed in one go, the digits are the ratings of the photo elsewhere
    app.xdotool("key", "ctrl+a", "1", "Tab", "2", "0", "Tab", "3", "0", "shift+Tab", "4", "0",
                "Return")
    app.send("ready")
    values = _state(app)["values"]
    check.equal("one value after the other, and back",
                [values["exp"], values["con"], values["hl"]], [1, 40, 30])
    check.equal("no rating", app.state()["stars"], stars)

    # before the first one comes the last one that is seen
    app.click(x + width - 14, y + 10)
    app.send("sleep 0.3")
    app.key("shift+Tab")
    check.equal("still in a value", app.state()["focus"], "GtkEntry")
    app.key("Tab")
    app.xdotool("key", "2", "Return")
    app.send("ready")
    check.equal("round and back", _state(app)["values"]["exp"], 2)
    app.send("reglages-set exp 0 con 0 hl 0")
    app.send("ready")


def test_eye(app, check):
    before = _photo(app, "avant")
    app.send("reglages-set exp 1 sh 40 tmp 8000 sat 50")
    after = _photo(app, "apres")
    values = _values(app)
    _eye(app, "lumiere")
    _eye(app, "couleur")
    state = _state(app)
    check("two eyes closed", state["off"] == ["lumiere", "couleur"], state["off"])
    check("the values stay", state["values"] == values, state["values"])
    check("the photo is the untouched one", _photo(app, "ferme") == before)
    app.capture("yeux")

    # the state is in the history: it stays when the photo is left
    app.send("show grid")
    app.send("show photo")
    state = _state(app)
    check("still so after the grid", state["off"] == ["lumiere", "couleur"]
          and state["values"] == values, state)
    _eye(app, "lumiere")
    _eye(app, "couleur")
    check("open again: the settings are back", _photo(app, "ouvert") == after)
    check("and nothing is off", _state(app)["off"] == [])
    app.send("reglages-set exp 0 sh 0 tmp %g sat 0" % state["camera"])
    check("all at zero: the untouched photo", _photo(app, "zero") == before)


def test_picker(app, check):
    app.send("reglages-set tmp 9000 tin 40")
    app.send("ready")
    app.click_on("app-reglages-pipette")
    app.capture("pipette")
    # the gray wall between the threads and the bottles
    app.click(*app.on_photo(0.45, 0.04))
    values = _values(app)
    check("the balance changed", values["tmp"] < 8000 and abs(values["tin"]) < 25, values)
    app.send("ready")
    x, y = app.on_photo(0.45, 0.04)
    gray = _mean(app.pixels("gris", x - 6, y - 6, 12, 12))
    check("what was clicked is gray", max(gray) - min(gray) < 8, gray)
    app.key("ctrl+z")
    check("one undo", _values(app)["tmp"] == 9000)
    app.click_on("app-reglages-pipette")
    app.key("Escape")
    check("Escape leaves the picker, not the photo", app.state()["view"] == "photo")
    app.send("reglages-set tmp %g tin 0" % _state(app)["camera"])


def test_answers_quickly(app, check):
    # the first move makes the modules
    slow = {}
    for key in ("exp", "con", "sh", "tmp", "vib"):
        app.drag(*_rail(app, key, 0.5), *_rail(app, key, 0.6))
        _state(app)
        frames = _state(app)["frames"]
        app.drag(*_rail(app, key, 0.55), *_rail(app, key, 0.8), steps=40)
        state = _state(app)
        slow[key] = (state["slowest_write"], state["shown"], state["slowest_shown"],
                     state["frames"] - frames)
    print("   ms to write, last and slowest photo, photos shown during the drag; load %.1f"
          % os.getloadavg()[0])
    for key, times in slow.items():
        print("    ", key, *times)
    # the time of the photo itself depends on what else this computer does
    check("the window is never held more than 60 ms", all(t[0] < 60 for t in slow.values()), slow)
    check("the photo follows the hand", all(t[3] >= 2 for t in slow.values()), slow)
    app.send("reglages-set exp 0 con 0 sh 0 vib 0 tmp %g" % _state(app)["camera"])


def test_the_histogram_follows(app, check):
    # it is left behind during a drag, not after it. With dehaze the full image
    # waits for the preview: nothing is left behind
    x, y, width, _ = app.state()["zones"]["right"]
    for haze in (0, 30):
        app.send("reglages-set haz %d exp 0" % haze)
        app.send("ready")
        before = app.pixels("histogramme", x, y, width, 84)
        app.drag(*_rail(app, "exp", 0.5), *_rail(app, "exp", 0.7), steps=30)
        app.send("ready")
        dragged = app.pixels("histogramme", x, y, width, 84)
        value = _state(app)["values"]["exp"]
        app.send("reglages-set exp 0")
        app.send("ready")
        check("back, haze %d" % haze, app.pixels("histogramme", x, y, width, 84) == before)
        app.send("reglages-set exp %g" % value)
        app.send("ready")
        check("the one of the last value, haze %d" % haze,
              dragged != before and app.pixels("histogramme", x, y, width, 84) == dragged, value)
    app.send("reglages-set haz 0 exp 0")
    app.send("ready")


def test_set_in_darktable(app, check):
    # a file of darktable: its own instances of our modules
    check("nothing is set elsewhere", _state(app)["elsewhere"] == [])


def test_no_darktable_widget(app, check):
    shown = app.state()["darktable_panels"]
    check("no panel of darktable is on screen", not any(shown.values()), shown)
