"""lot 2, what a first check of the frame found wrong."""

import os
import subprocess
import time

import app as gui

LONG = "un_nom_de_fichier_vraiment_tres_long_qui_ne_tient_pas.png"
APP = {"pictures": 6, "names": (LONG,)}


def _grid(app):
    app.send("show grid")
    app.send("ready")


def _photo(app):
    app.send("show photo")
    app.send("ready")
    app.send("sleep 0.2")


def _cell(app, column):
    """the middle of a photo of the first row"""
    x, y, width, _ = app.state()["zones"]["photo"]
    side = width // app.state()["columns"]
    return x + side * column + side // 2, y + side // 2, side


def test_no_word_about_styles(app, check):
    """darktable's own styles are read at the first start: not a thing to say"""
    check.equal("no message", app.send("log"), "")


def test_no_note_at_first(app, check):
    _grid(app)
    app.click(*_cell(app, 0)[:2])
    check.equal("a new photo has no note", app.state()["stars"], 0)


def test_hidden_buttons_are_dead(app, check):
    _grid(app)
    x, y, side = _cell(app, 1)
    app.click(*_cell(app, 0)[:2])
    if app.where("thumb-reject"):
        app.click_on("thumb-reject")
    check.equal("the hidden cross rejects nothing", app.state()["flag"], 0)
    app.click(x, y)
    photo = app.state()["photo"]
    for dx in range(4, 50, 6):
        for dy in (6, 14, 22):
            app.click(x - side // 2 + dx, y + side // 2 - dy)
    state = app.state()
    check.equal("the bottom left corner rejects nothing",
                (state["photo"], state["flag"]), (photo, 0))


def test_notes_can_always_be_undone(app, check):
    _grid(app)
    app.click(*_cell(app, 0)[:2])
    _photo(app)
    first = app.state()["photo"]
    app.click_on("app-advance")
    app.key("5")
    app.send("ready")
    state = app.wait(lambda s: s["photo"] != first)
    check("the note goes to the next photo", state["photo"] != first)
    app.key("ctrl+z")
    app.send("sleep 0.2")
    said = app.send("text app-message").strip()
    check("the message names the other photo", said.startswith("Annulé sur "), said)
    app.send("ready")
    app.key("Left")
    app.send("ready")
    state = app.wait(lambda s: s["photo"] == first)
    check.equal("the note of the photo before is undone", (state["photo"], state["stars"]), (first, 0))
    app.click_on("app-advance")

    app.key("4")
    app.key("g")
    app.send("ready")
    check.equal("noted", app.state()["stars"], 4)
    app.key("ctrl+z")
    check.equal("undone from the grid", app.wait(lambda s: s["stars"] == 0)["stars"], 0)
    app.send("sleep 0.2")
    check.equal("no name for the photo shown", app.send("text app-message").strip(), "Annulé")
    app.key("ctrl+shift+z")
    check.equal("and done again", app.wait(lambda s: s["stars"] == 4)["stars"], 4)
    app.key("ctrl+z")

    app.key("p")
    app.key("d")
    app.send("ready")
    check.equal("kept", app.state()["flag"], 1)
    app.key("ctrl+z")
    check.equal("a flag of the grid, undone from the photo",
                app.wait(lambda s: s["flag"] == 0)["flag"], 0)


def test_quick_notes_are_undone_one_by_one(app, check):
    _grid(app)
    app.click(*_cell(app, 1)[:2])
    before = app.state()["stars"]
    app.click(*_cell(app, 0)[:2])
    app.xdotool("key", "--delay", "30", "3", "Right", "2")
    app.send("sleep 0.3")
    check.equal("two notes in no time", app.state()["stars"], 2)
    app.key("ctrl+z")
    check.equal("the last one is undone", app.wait(lambda s: s["stars"] == before)["stars"], before)
    app.key("Left")
    check.equal("not the other", app.state()["stars"], 3)
    app.key("ctrl+z")
    check.equal("that comes next", app.wait(lambda s: s["stars"] == 0)["stars"], 0)


def test_the_same_key_again_and_again(app, check):
    _grid(app)
    app.click(*_cell(app, 0)[:2])
    flags = []
    for key in ("p", "x", "p", "x", "p", "x"):
        app.key(key)
        app.send("ready")
        flags.append(app.state()["flag"])
    check.equal("P and X answer every time", flags, [1, 2] * 3)
    app.key("u")
    app.send("ready")


def test_a_key_let_go_during_its_command(app, check):
    """a note lets GTK read what waits: the key goes up in the middle of it"""
    _grid(app)
    app.click(*_cell(app, 0)[:2])
    app.key("ctrl+a")
    wrong = []
    for i in range(40):
        app.xdotool("key", "--delay", str(i % 20), "4" if i % 2 == 0 else "3")
        app.send("sleep 0.15")
        if app.state()["stars"] != (3 if i % 2 else 4):
            wrong.append(i)
    check.equal("4 and 3 answer every time", wrong, [])
    app.key("0")
    app.send("sleep 0.3")
    app.click(*_cell(app, 0)[:2])


def test_nothing_to_undo_at_first(app, check):
    check.equal("quits", app.quit(), 0)
    app.start()
    _photo(app)
    for name in ("first", "next"):
        state = app.state()
        check("the %s photo: nothing to undo" % name, not state["undo"], state["photo"])
        app.key("ctrl+z")
        app.send("ready")
        check.equal("so Cmd Z changes nothing", app.state()["history_hash"], state["history_hash"])
        app.key("Right")
        app.send("ready")


def test_double_click_stays(app, check):
    _grid(app)
    app.click(*_cell(app, 1)[:2])
    app.key("d")
    app.send("ready")
    app.key("g")
    app.send("ready")
    app.key("d")
    app.send("ready")
    before = app.state()["photo"]
    app.key("Right")
    after = app.wait(lambda s: s["photo"] != before)["photo"]
    x, y, width, height = app.state()["zones"]["photo"]
    app.click(x + width // 2, y + height // 2, repeat=2)
    app.send("sleep 0.5")
    state = app.state()
    check.equal("a double click stays on the photo", (state["view"], state["photo"]),
                ("photo", after))
    if state["view"] == "photo":
        # without waiting for the photo to be computed
        app.key("Right", "Escape")
        state = app.wait(lambda s: s["view"] == "grid")
        check("Escape goes back to the photo that was on screen", state["photo"] > after,
              (state["photo"], after))


def test_escape_leaves_the_correction(app, check):
    _grid(app)
    app.click(*_cell(app, 0)[:2])
    _photo(app)
    app.send("tool retouche")
    app.wait(lambda s: s["tools"]["retouche"]["shown"])
    history = app.state()["history_hash"]
    x, y, width, height = app.state()["zones"]["photo"]
    app.click(x + width // 2, y + height // 2)
    app.send("ready")
    check("chosen", app.state()["tools"]["retouche"]["chosen"] > 0)
    app.key("Escape")
    state = app.state()
    check.equal("Escape lets the correction go, not the photo",
                (state["view"], state["tools"]["retouche"]["chosen"] > 0), ("photo", False))
    app.key("ctrl+z")
    app.send("ready")
    check.equal("the photo is as it was", app.state()["history_hash"], history)


def test_one_correction_is_one_step(app, check):
    _grid(app)
    app.click(*_cell(app, 0)[:2])
    _photo(app)
    app.send("tool retouche")
    app.wait(lambda s: s["tools"]["retouche"]["shown"])
    start = app.state()["history_hash"]
    x, y, width, height = app.state()["zones"]["photo"]
    hashes = []
    for i in (1, 2):
        app.click(x + width * i // 4, y + height // 2)
        app.send("ready")
        app.send("sleep 0.7")
        hashes.append(app.wait(lambda s: s["tools"]["retouche"]["used"])["history_hash"])
    check("two corrections", len({start, *hashes}) == 3, hashes)
    app.key("ctrl+z")
    app.send("ready")
    check.equal("one undo: exactly one correction less", app.state()["history_hash"], hashes[0])
    app.key("ctrl+z")
    app.send("ready")
    state = app.state()
    check.equal("one more: exactly the photo of the start", state["history_hash"], start)
    check("and no dot", not state["tools"]["retouche"]["used"])
    app.key("ctrl+shift+z")
    app.send("ready")
    check.equal("one redo: the first correction", app.state()["history_hash"], hashes[0])
    app.key("ctrl+shift+z")
    app.send("ready")
    check.equal("one more: both", app.state()["history_hash"], hashes[1])
    app.key("ctrl+z", "ctrl+z")
    app.send("ready")
    check.equal("undone in a hurry", app.state()["history_hash"], start)

    app.click(x + width // 4, y + height // 2)
    app.send("ready")
    app.send("sleep 0.7")
    one = app.state()["history_hash"]
    app.key("BackSpace")
    app.send("ready")
    app.send("sleep 0.7")
    check("deleted by a key", not app.state()["tools"]["retouche"]["used"])
    app.key("ctrl+z")
    app.send("ready")
    check.equal("one undo: it is back, as it was", app.state()["history_hash"], one)
    app.key("ctrl+z")
    app.send("ready")
    check.equal("one more: the photo of the start", app.state()["history_hash"], start)


def test_infos(app, check):
    _photo(app)
    app.key("Right")
    app.send("ready")
    app.send("tool infos")
    app.send("sleep 0.3")
    infos = app.state()["tools"]["infos"]
    check.equal("no camera, said in French", infos["camera"], "Inconnu")
    app.capture("infos")


def test_window_title(app, check):
    _photo(app)
    app.key("Left")
    app.send("ready")
    check.equal("the photo", app.state()["title"], "a_raw.cr2")
    colors = int(app.send("capture " + os.path.join(app.out, "titre.png")).split()[-2])
    check("a photo is in the capture", colors > 50, colors)
    _grid(app)
    check.equal("nothing in the grid", app.state()["title"], "")
    app.send("advanced on")
    app.send("sleep 0.3")
    check.equal("darktable's own", app.state()["title"], "darktable")
    app.send("advanced off")
    app.send("sleep 0.3")
    check.equal("and nothing again", app.state()["title"], "")


def test_long_name(app, check):
    _grid(app)
    app.capture("nom-long")
    names = app.state()["names"]
    check("a name too long ends with an ellipsis, inside its photo",
          [n for n in names if n["cut"]] and all(n["fits"] for n in names), names)


def test_no_export_of_nothing(app, check):
    _grid(app)
    x, y, width, height = app.state()["zones"]["photo"]
    app.click(*_cell(app, 0)[:2])
    check("one photo can be exported", app.state()["tools"]["selection"]["can_export"])
    app.click(x + width - 40, y + height - 20)
    state = app.wait(lambda s: not s["photos"])
    check("none cannot", not state["photos"] and not state["tools"]["selection"]["can_export"], state["photos"])


def test_shortcuts_all_work(app, check):
    app.click_on("app-tool-raccourcis")
    app.capture("raccourcis")
    keys = app.state()["keys"]
    labels = [k["label"] for k in keys]
    check("the list says G, Cmd Z, Espace",
          all(any(k in row["keys"] for row in keys) for k in ("G", "Cmd Z", "Espace + glisser")),
          keys)
    absent = [l for l in labels if l in ("Tache suivante",)]
    check.equal("nothing that does not work yet", absent, [])
    app.key("Escape")


def test_correction_in_an_export(app, check):
    _grid(app)
    app.click(*_cell(app, 0)[:2])
    _photo(app)
    app.send("tool retouche")
    app.wait(lambda s: s["tools"]["retouche"]["shown"])
    xmp = os.path.join(app.photos, "a_raw.cr2.xmp")
    app.key("g")
    app.send("ready")
    with open(xmp) as f:
        before = f.read()
    _photo(app)
    # on the threads, where a copy of the surroundings cannot go unseen
    x, y = app.on_photo(0.70, 0.20)
    app.click(x, y)
    app.send("ready")
    app.key("g")
    end = time.time() + 10
    while time.time() < end and 'operation="retouch"' not in open(xmp).read():
        time.sleep(0.2)
    pictures = []
    for name, text in (("avant", before), ("apres", open(xmp).read())):
        sidecar = os.path.join(app.home, name + ".xmp")
        with open(sidecar, "w") as f:
            f.write(text)
        pictures.append(app.export(os.path.join(app.photos, "a_raw.cr2"), sidecar, name))
    (width, height, a), (_, _, b) = pictures
    changed = [i // 3 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3]]
    check("the export has the correction", len(changed) > 20, len(changed))
    if changed:
        xs, ys = [i % width for i in changed], [i // width for i in changed]
        cx, cy = (min(xs) + max(xs)) / 2 / width, (min(ys) + max(ys)) / 2 / height
        check("where it was clicked, and nowhere else",
              abs(cx - 0.70) < 0.02 and abs(cy - 0.20) < 0.02
              and max(xs) - min(xs) < width / 4, (cx, cy, max(xs) - min(xs)))


def test_closed_panels_stay_closed(app, check):
    _photo(app)
    app.send("tool infos")
    app.click_on("app-tool-infos")
    app.click_on("app-tool-albums")
    app.send("sleep 0.2")
    zones = app.state()["zones"]
    check.equal("both closed", (zones["left"][2], zones["right"][2]), (0, 0))
    check.equal("quits", app.quit(), 0)
    app.start()
    _photo(app)
    zones = app.state()["zones"]
    check.equal("still closed after a restart", (zones["left"][2], zones["right"][2]), (0, 0))
    app.click_on("app-tool-infos")
    check.equal("quits again", app.quit(), 0)
    app.start()
    _photo(app)
    check("the open one is open again", app.state()["tools"]["infos"]["shown"])
