"""lot 2: the frame. Zones, panels, keys, sheets, advanced mode."""

import os
import re

import app as gui

RIGHT = ["reglages", "prereglages", "versions", "recadrer", "retouche", "masques", "infos"]


def _zones(app):
    return app.state()["zones"]


def _size(zone):
    return zone[2:]


def _grid(app):
    app.send("show grid")
    app.send("ready")


def _photo(app):
    app.send("show photo")
    app.send("ready")
    app.send("sleep 0.2")


def _cell(app, column, row):
    """the middle of a cell of the grid, from the size of the thumbnails"""
    x, y, width, _ = _zones(app)["photo"]
    size = width // (width // 170)
    return x + size * column + size // 2, y + size * row + size // 2


def test_zones_in_the_grid(app, check):
    state = app.state()
    zones = state["zones"]
    check.equal("window", state["window"], [1500, 950])
    check.equal("opens on the grid", state["view"], "grid")
    check.equal("top bar", zones["top"], [0, 0, 1500, 46])
    check.equal("left rail", zones["left_rail"], [0, 46, 48, 904])
    check.equal("albums", zones["left"], [48, 46, 204, 904])
    check.equal("right panel", zones["right"], [1152, 46, 300, 904])
    check.equal("right rail", zones["right_rail"], [1452, 46, 48, 904])
    check.equal("bottom bar", zones["bottom"], [252, 904, 900, 46])
    check.equal("no film strip", _size(zones["film"]), [0, 0])
    check("darktable's panels are hidden", not any(state["darktable_panels"].values()),
          state["darktable_panels"])
    check("the panel of the chosen photos", state["tools"]["selection"]["shown"])
    check("no photo tool is lit", not any(state["tools"][t]["lit"] for t in RIGHT))
    app.capture("grille-1500x950")


def test_open_a_photo_and_come_back(app, check):
    x, y = _cell(app, 1, 1)
    app.xdotool("mousemove", x, y, "click", "--repeat", 5, "--delay", 60, 5)
    app.send("sleep 0.5")
    before = app.state()
    check("the wheel moves the grid", before["grid"] != [1, 0], before["grid"])
    app.click(x, y, repeat=2)
    state = app.wait(lambda s: s["view"] == "photo" and s["photo"] > 0)
    app.send("ready")
    check.equal("double click opens", state["view"], "photo")
    opened = state["photo"]
    zones = _zones(app)
    check.equal("film strip", _size(zones["film"]), [900, 74])
    check.equal("photo zone", _size(zones["photo"]), [900, 950 - 46 - 46 - 74])
    app.key("Escape")
    app.wait(lambda s: s["view"] == "grid")
    app.send("sleep 0.6")
    state = app.state()
    check.equal("Escape goes back to the grid", state["view"], "grid")
    check.equal("at the same place", state["grid"], before["grid"])
    check.equal("on the same photo", state["photo"], opened)
    app.xdotool("click", "--repeat", 8, "--delay", 60, 4)


def test_photo_on_the_raw(app, check):
    app.click(*_cell(app, 0, 0))
    app.key("d")
    state = app.wait(lambda s: s["view"] == "photo")
    app.send("ready")
    check.equal("D opens the chosen photo", state["view"], "photo")
    app.key("g")
    check.equal("G shows the grid", app.wait(lambda s: s["view"] == "grid")["view"], "grid")
    app.key("d")
    app.wait(lambda s: s["view"] == "photo")
    app.send("ready")
    check("retouche is the first tool", app.state()["tools"]["retouche"]["shown"])
    app.send("sleep 0.5")
    app.capture("photo-1500x950")


def test_right_icons(app, check):
    _photo(app)
    wide = _zones(app)["photo"][2] + 300
    for tool in RIGHT:
        app.send("close " + tool)
        app.send("sleep 0.1")
        app.click_on("app-tool-" + tool)
        state = app.state()
        shown = [t for t in RIGHT if state["tools"][t]["shown"]]
        lit = [t for t in RIGHT if state["tools"][t]["lit"]]
        check("%s opens" % tool, shown == [tool] and lit == [tool], (shown, lit))
        app.click_on("app-tool-" + tool)
        state = app.state()
        check("%s closes" % tool, not state["tools"][tool]["shown"]
              and _size(state["zones"]["right"]) == [0, 0]
              and state["zones"]["photo"][2] == wide, state["zones"])
    for key, tool in (("e", "reglages"), ("t", "retouche"), ("m", "masques"), ("c", "recadrer")):
        app.key(key)
        check("%s opens %s" % (key.upper(), tool), app.state()["tools"][tool]["shown"])


def test_retouch_module(app, check):
    _photo(app)
    app.send("tool reglages")
    app.send("sleep 0.2")
    state = app.state()
    check.equal("no module without the tool", state["module"], "")
    check.equal("no dot before", state["tools"]["retouche"]["used"], False)
    history = state["history"]
    app.key("t")
    check.equal("darktable's retouch is active",
                app.wait(lambda s: s["module"] == "retouch")["module"], "retouch")
    place = app.where("app-module-retouch")
    check("its controls are in the panel", place and place[2] > 200 and place[3] > 100, place)
    # the circle, first of its shapes
    app.click(place[0] + place[2] - 94, place[1] + 32)
    x, y, width, height = _zones(app)["photo"]
    app.click(x + width // 3, y + height // 3)
    app.send("ready")
    state = app.wait(lambda s: s["tools"]["retouche"]["used"])
    check("a spot is corrected, the icon has its dot", state["tools"]["retouche"]["used"])
    marks = app.state()["marks"]
    app.key("h")
    check("H hides or shows its marks", app.state()["marks"] != marks, marks)
    app.key("h")
    check.equal("H again", app.state()["marks"], marks)
    app.key("Right")
    app.send("ready")
    state = app.wait(lambda s: s["module"] == "retouch")
    check("the next photo has the tool, not the dot",
          state["module"] == "retouch" and not state["tools"]["retouche"]["used"], state["module"])
    app.key("Left")
    app.send("ready")
    check("the first one has it", app.wait(lambda s: s["tools"]["retouche"]["used"])
          ["tools"]["retouche"]["used"])
    app.key("Escape")
    app.wait(lambda s: s["view"] == "grid")
    _photo(app)
    check.equal("still there after the grid",
                app.wait(lambda s: s["module"] == "retouch")["module"], "retouch")
    # darktable forgets the undo steps of a photo that is left
    app.click(place[0] + place[2] - 94, place[1] + 32)
    app.click(x + width // 2, y + height // 2)
    app.send("ready")
    after = app.wait(lambda s: s["undo"])
    check("one more can be undone", after["undo"])
    app.key("ctrl+z")
    app.send("ready")
    state = app.state()
    check("undone", state["redo"] and state["history"] < after["history"] + 1, state["history"])
    app.key("ctrl+shift+z")
    app.send("ready")
    check.equal("redone", app.state()["history"], after["history"])
    check("history is not empty", after["history"] > history, after["history"])


def test_ratings(app, check):
    _photo(app)
    for key in "34050":
        app.key(key)
        check.equal("note " + key, app.state()["stars"], int(key))
    for key, flag in (("p", 1), ("x", 2), ("p", 1), ("u", 0)):
        app.key(key)
        check.equal("%s: flag" % key.upper(), app.state()["flag"], flag)
    app.key("3")
    app.key("ctrl+z")
    check.equal("a note is undone", app.state()["stars"], 0)
    app.key("ctrl+shift+z")
    check.equal("and redone", app.state()["stars"], 3)
    # the keys of a French keyboard: the digits need Shift there
    app.xdotool("key", "--clearmodifiers", "0")
    app.run("setxkbmap", "fr")
    try:
        for code, stars in ((10, 1), (11, 2), (12, 3), (13, 4), (14, 5), (19, 0)):
            app.xdotool("key", code)
            app.send("sleep 0.1")
            check.equal("AZERTY, key of %d without Shift" % stars, app.state()["stars"], stars)
    finally:
        app.run("setxkbmap", "us")
    app.click_on("app-advance")
    before = app.state()["photo"]
    app.key("2")
    state = app.wait(lambda s: s["photo"] != before)
    check("goes on after a note", state["photo"] != before)
    app.click_on("app-advance")
    app.key("Left")
    state = app.wait(lambda s: s["photo"] == before)
    check.equal("the note went to the first one", state["stars"], 2)
    x, y, _, height = app.where("app-stars")
    app.click(x + 19 * 3 + 9, y + height // 2)
    check.equal("the fourth star", app.state()["stars"], 4)
    app.click(x + 19 * 3 + 9, y + height // 2)
    check.equal("again: no note", app.state()["stars"], 0)


def test_arrows_stop_at_the_ends(app, check):
    _photo(app)
    first = app.state()["photo"]
    app.key("Left")
    app.send("ready")
    check.equal("nothing before the first", app.state()["photo"], first)


def test_zoom_and_space(app, check):
    _photo(app)
    app.key("z")
    app.send("ready")
    state = app.state()
    check("Z: detail", state["detail"])
    x, y, width, height = state["zones"]["photo"]
    app.xdotool("mousemove", x + width // 2, y + height // 2, "keydown", "space")
    app.drag(x + width // 2, y + height // 2, x + width // 2 - 150, y + height // 2 - 90)
    app.xdotool("keyup", "space")
    app.send("ready")
    moved = app.state()
    check("Space + drag moves the photo", moved["zoom"] != state["zoom"], moved["zoom"])
    check.equal("without a correction", moved["history"], state["history"])
    app.key("z")
    app.send("ready")
    check("Z again: whole photo", not app.state()["detail"])
    app.click_on("app-detail")
    app.send("ready")
    check("Détail", app.state()["detail"])
    app.click_on("app-fit")
    app.send("ready")
    check("Ajuster", not app.state()["detail"])


def test_before_after(app, check):
    _photo(app)
    app.key("y")
    app.send("ready")
    check("Y: before / after", app.state()["before_after"])
    app.send("sleep 0.5")
    app.capture("avant-apres")
    app.key("y")
    app.send("ready")
    check("Y again", not app.state()["before_after"])


def test_photo_alone(app, check):
    _photo(app)
    before = _zones(app)
    app.key("f")
    app.send("sleep 0.2")
    zones = _zones(app)
    check.equal("F: only the photo", zones["photo"], [0, 0, 1500, 950])
    app.key("f")
    app.send("sleep 0.2")
    check.equal("F again: all is back", _zones(app), before)
    app.key("f", "Escape")
    app.send("sleep 0.2")
    state = app.state()
    check("Escape leaves it, not the photo", state["zones"] == before and state["view"] == "photo")


def test_film_strip_and_width(app, check):
    _photo(app)
    app.click_on("app-film")
    check.equal("film strip off", _size(_zones(app)["film"]), [0, 0])
    app.click_on("app-film")
    check.equal("film strip on", _size(_zones(app)["film"]), [900, 74])
    x, y, _, height = _zones(app)["right"]
    for dx, width in ((-50, 350), (-400, 380), (500, 270)):
        x = _zones(app)["right"][0]
        app.drag(x + 2, y + height // 2, x + 2 + dx, y + height // 2)
        check.equal("the panel dragged by %d" % dx, _zones(app)["right"][2], width)
    x = _zones(app)["right"][0]
    app.drag(x + 2, y + height // 2, x - 28, y + height // 2)
    check.equal("back to its width", _zones(app)["right"][2], 300)


def test_narrow_window(app, check):
    _photo(app)
    check("albums are open", _zones(app)["left"][2] == 204)
    app.resize(1300, 800)
    zones = _zones(app)
    check.equal("under 1400 px the albums fold", _size(zones["left"]), [0, 0])
    check.equal("the tool stays", zones["right"][2], 300)
    app.click_on("app-tool-albums")
    check.equal("their icon opens them again", _zones(app)["left"][2], 204)
    app.key("e")
    app.send("sleep 0.2")
    check.equal("opening a tool folds them", _size(_zones(app)["left"]), [0, 0])
    app.resize(1180, 740)
    app.send("ready")
    zones = _zones(app)
    check.equal("smallest window, photo", zones["photo"], [48, 46, 784, 574])
    app.send("tool retouche")
    app.send("sleep 0.5")
    app.capture("photo-1180x740")
    _grid(app)
    app.send("sleep 0.5")
    check.equal("smallest window, grid", _zones(app)["bottom"], [252, 694, 580, 46])
    app.capture("grille-1180x740")
    app.resize(1500, 950)
    check.equal("wide again: albums", _zones(app)["left"][2], 204)


def test_search(app, check):
    _grid(app)
    count = app.state()["count"]
    app.click_on("app-search")
    app.xdotool("type", "photo_12")
    state = app.wait(lambda s: s["count"] == 1)
    check.equal("the search keeps one photo", state["count"], 1)
    app.key("Escape")
    check("Escape leaves the field", app.state()["focus"] != "app-search")
    app.click_on("app-search")
    app.key("ctrl+a", "BackSpace", "Return")
    check.equal("all the photos again", app.wait(lambda s: s["count"] == count)["count"], count)


def test_size_and_order_of_the_grid(app, check):
    _grid(app)
    columns = app.state()["columns"]
    x, y, width, height = app.where("app-thumb-size")
    app.drag(x + width * 60 // 190, y + height // 2, x + width - 8, y + height // 2)
    big = app.wait(lambda s: s["columns"] < columns)["columns"]
    check("dragging the size makes larger photos", big < columns, (columns, big))
    app.click(x + width // 2, y + height // 2, repeat=2)
    check.equal("double click: the usual size",
                app.wait(lambda s: s["columns"] == columns)["columns"], columns)
    sort = app.state()["sort"]
    for keys, wanted in ((("End",), 2), (("Home",), 0), (("Home", "Down"), 1)):
        app.click_on("app-sort")
        app.send("sleep 0.3")
        app.key(*keys, "Return")
        check.equal("order %d" % wanted, app.wait(lambda s: s["sort"] == wanted)["sort"], wanted)
    check.equal("back to the names", app.state()["sort"], sort)


def test_messages(app, check):
    _photo(app)
    app.events.clear()
    app.send("toast Annulé")
    app.send("sleep 0.2")
    check("a message", app.where("app-message"))
    app.send("progress Recherche des poussières…")
    app.send("progress 0.4")
    app.send("sleep 0.2")
    app.capture("message")
    app.click_on("app-stop")
    check.equal("Arrêter is heard", app.events, ["stopped"])
    app.send("progress end")
    app.send("sleep 0.2")
    check.equal("then it leaves", app.where("app-message"), None)
    app.send("error La retouche n’a pas abouti")
    app.send("sleep 0.2")
    app.capture("erreur")
    app.click_on("app-message-button")
    check.equal("Réessayer is heard", app.events, ["stopped"] * 2)
    app.send("sleep 0.2")
    check.equal("and the error leaves", app.where("app-message"), None)


def test_contrast(app, check):
    """every text color on every background it is put on: 4.5 at least"""
    with open(os.path.join(gui.SOURCE, "data", "themes", "app.css")) as f:
        colors = dict(re.findall(r"@define-color (\w+) (#[0-9a-f]{6});", f.read()))

    def light(color):
        parts = [int(color[i:i + 2], 16) / 255 for i in (1, 3, 5)]
        parts = [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in parts]
        return 0.2126 * parts[0] + 0.7152 * parts[1] + 0.0722 * parts[2]

    pairs = [(text, ground) for text in ("app_text", "app_muted", "app_attention")
             for ground in ("app_photo", "app_panel", "app_card", "app_strip", "app_hover")]
    pairs += [("app_on_active", "app_active"), ("app_white", "app_hover")]
    for text, ground in pairs:
        a, b = sorted((light(colors[text]), light(colors[ground])), reverse=True)
        ratio = (a + 0.05) / (b + 0.05)
        check("%s on %s: %.1f" % (text, ground, ratio), ratio >= 4.5)


def test_sheet_and_menu(app, check):
    _grid(app)
    app.click(*_cell(app, 1, 0))
    app.click_on("app-tool-raccourcis")
    state = app.state()
    check.equal("the keys sheet", state["sheet"], "raccourcis")
    app.send("sleep 0.2")
    app.capture("raccourcis")
    app.key("d")
    check.equal("keys do nothing behind it", app.state()["view"], "grid")
    app.key("Tab", "Tab", "Return")
    check.equal("Tab reaches its buttons", app.wait(lambda s: not s["sheet"])["sheet"], "")
    app.click_on("app-tool-raccourcis")
    app.key("Escape")
    check.equal("Escape closes it", app.state()["sheet"], "")
    app.click_on("app-all-photos", button=3)
    app.send("sleep 0.3")
    check("right click: a menu", app.where("app-menu") is not None)
    app.screenshot("menu")
    app.key("Down", "Return")
    app.send("sleep 0.3")
    check.equal("its row opens the export", app.state()["sheet"], "exporter")
    app.key("Escape")


def test_tab_moves_the_focus(app, check):
    _photo(app)
    before = app.state()
    app.key("Tab")
    first = app.state()
    app.key("Tab")
    second = app.state()
    check("Tab goes from one button to the next", first["focus"] != second["focus"],
          (first["focus"], second["focus"]))
    check.equal("and hides nothing", second["zones"], before["zones"])


def test_advanced_mode(app, check):
    _photo(app)
    app.send("tool reglages")
    app.send("sleep 0.2")
    before = _zones(app)
    # the button is under all the sections
    x, y, width, height = before["right"]
    app.move(x + width // 2, y + height // 2)
    for _ in range(40):
        app.xdotool("click", "5")
    app.send("sleep 0.5")
    app.click_on("app-enter-advanced")
    app.send("ready")
    app.send("sleep 0.5")
    state = app.state()
    zones = state["zones"]
    hidden = ["top", "left_rail", "left", "right", "right_rail", "bottom"]
    check("the frame is hidden", all(_size(zones[z]) == [0, 0] for z in hidden), zones)
    check("darktable's panels are there", state["darktable_panels"]["dt_left"]
          and state["darktable_panels"]["dt_right"], state["darktable_panels"])
    app.capture("mode-avance")
    app.key("l")
    check.equal("darktable's keys work", app.wait(lambda s: s["view"] == "grid")["view"], "grid")
    app.click_on("app-leave-advanced")
    app.send("sleep 0.5")
    state = app.state()
    check("back to the app", not state["advanced"] and not any(state["darktable_panels"].values()),
          state["darktable_panels"])
    _photo(app)
    check.equal("as it was", _zones(app), before)


def test_kept_for_the_next_run(app, check):
    _grid(app)
    count = app.state()["count"]
    app.click_on("app-search")
    app.xdotool("type", "photo_12")
    app.wait(lambda s: s["count"] == 1)
    app.key("Return")
    _photo(app)
    app.click_on("app-film")
    check.equal("quits", app.quit(), 0)
    app.start()
    check.equal("the search does not stay", app.state()["count"], count)
    _photo(app)
    state = app.state()
    check.equal("the film strip is still off", _size(state["zones"]["film"]), [0, 0])
    app.click_on("app-film")
    app.send("advanced on")
    app.send("sleep 0.3")
    check.equal("quits in advanced mode", app.quit(), 0)
    app.start()
    check("starts in advanced mode", app.state()["advanced"])
    app.send("advanced off")
    app.send("sleep 0.5")
    check.equal("and leaves it", _size(_zones(app)["top"]), [1500, 46])


def test_no_complaint_of_gtk(app, check):
    with open(app.log.name, errors="replace") as f:
        lines = [line.strip() for line in f if "CRITICAL" in line or "Gtk-WARNING" in line]
    check("no GTK error in the log", not lines, lines[:5])
