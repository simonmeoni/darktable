"""lot 7, a preset on the open photo: under the pointer, applied, stronger,
weaker, taken away."""

import glob
import hashlib
import os
import sqlite3
import time

from test_lot7_fichiers import make, presets, read

APP = {"pictures": 2}


def shown(app, name):
    app.send("ready")
    x, y, width, height = app.state()["shown"]
    return app.pixels(name, int(x) + 20, int(y) + 20, int(width) - 40, int(height) - 40)


def mean(pixels):
    return [sum(p[c] for p in pixels) / len(pixels) for c in range(3)]


def written(app):
    """all that is written of the photos: the tables of the library that a
    setting could touch, and every file beside the photos"""
    path = [p for p in glob.glob(os.path.join(app.home, ".config", "**", "library.db"),
                                 recursive=True)][0]
    base = sqlite3.connect("file:%s?mode=ro" % path, uri=True, timeout=20)
    found = {}
    for table in ("history", "masks_history", "module_order", "history_hash", "tagged_images"):
        found[table] = base.execute("SELECT * FROM %s ORDER BY 1, 2" % table).fetchall()
    found["images"] = base.execute(
        "SELECT id, history_end, flags, change_timestamp FROM images ORDER BY id").fetchall()
    base.close()
    for path in sorted(glob.glob(os.path.join(app.photos, "*"))):
        with open(path, "rb") as f:
            found[path] = (hashlib.sha256(f.read()).hexdigest(), os.stat(path).st_mtime_ns)
    return found


def row(app, name):
    return "app-preset-%d" % presets(app)["names"].index(name)


def bring(app, name):
    """the wheel over the list until that row can be clicked"""
    for _ in range(30):
        x, y, width, height = app.where(name)
        if 180 < y < app.size()[1] - height - 10:
            break
        app.move(1300, 700)
        app.xdotool("click", 4 if y <= 180 else 5)
        app.send("sleep 0.1")


def choose(app, name):
    bring(app, name)
    app.click_on(name)
    app.move(app.size()[0] // 2, 3)
    app.wait(lambda s: s["tools"]["prereglages"]["preview"] is None, 20)


def test_open(app, check):
    folder = os.path.join(app.home, "pack")
    os.mkdir(folder)
    make(folder, bad=False)
    read(app, folder)
    app.send("sheet -")
    app.send("show photo")
    app.send("tool prereglages")
    app.send("ready")
    app.send("sleep 0.5")
    app.capture("panneau")
    check("none is applied", presets(app)["applied"] is None)


def test_hover(app, check):
    app.send("sleep 1")
    before = shown(app, "avant")
    history = app.state()["history"] if "history" in app.state() else None
    disk = written(app)
    x, y, width, height = app.where("app-preset-0")
    app.move(x + 30, y + height // 2)
    start = time.time()
    state = app.wait(lambda s: s["tools"]["prereglages"]["preview"], 20)
    took = time.time() - start
    app.send("sleep 0.3")
    app.capture("survol")
    x, y, width, height = app.state()["shown"]
    over = app.pixels("survol-photo", int(x) + 20, int(y) + 20, int(width) - 40, int(height) - 40)
    check("the photo looks different", mean(over) != mean(before), (mean(before), mean(over)))
    print("      preview: %.2f s, %s ms" % (took, presets(app)["preview_ms"]))
    app.move(app.size()[0] // 2, 3)
    app.wait(lambda s: s["tools"]["prereglages"]["preview"] is None)
    check("the photo is back", shown(app, "apres") == before)
    app.send("sleep 1")
    check("nothing was written", written(app) == disk)
    check("the history is the same", (app.state().get("history")) == history)
    choose(app, "app-preset-0")
    check("what was shown is what comes", shown(app, "applique") == over,
          (mean(shown(app, "applique")), mean(over)))
    app.key("ctrl+z")
    check("one undo", shown(app, "annule") == before)
    check("and the panel knows", presets(app)["applied"] is None)
    app.key("ctrl+shift+z")
    check("redo", shown(app, "refait") == over and presets(app)["applied"])
    app.key("ctrl+z")


def test_amount(app, check):
    before = shown(app, "a0")
    choose(app, "app-preset-1")
    full = shown(app, "a100")
    x, y, width, height = app.where("app-preset-amount")
    rail = y + height - 10

    def at(share):
        return round(x + 7 + share * (width - 14))
    app.drag(at(0.5), rail, at(1.0), rail, steps=15)
    check("up to 200", presets(app)["amount"] == 200, presets(app)["amount"])
    twice = shown(app, "a200")
    far = sum(abs(a - b) for a, b in zip(mean(twice), mean(before)))
    near = sum(abs(a - b) for a, b in zip(mean(full), mean(before)))
    check("it goes further", far > near, (far, near))
    app.capture("intensite")
    app.drag(at(1.0), rail, at(0.0), rail, steps=15)
    check("down to 0", presets(app)["amount"] == 0, presets(app)["amount"])
    check("0 is the photo before", shown(app, "a0-apres") == before)
    app.key("ctrl+z")
    check("one undo for the gesture", presets(app)["amount"] == 200, presets(app)["amount"])
    check("the photo too", shown(app, "a200-apres") == twice)
    app.key("ctrl+z")
    check("and the first one", presets(app)["amount"] == 100 and shown(app, "a100b") == full)
    app.click_on("app-preset-remove")
    check("taken away", presets(app)["applied"] is None and shown(app, "retire") == before)
    app.key("ctrl+z")
    check("and undone", presets(app)["applied"] and shown(app, "rapplique") == full)
    app.key("ctrl+z")
    check("back to the start", presets(app)["applied"] is None and shown(app, "fin") == before)


def test_twenty(app, check):
    before = shown(app, "t0")
    names = presets(app)["names"][5:]
    same = []
    for name in names:
        choose(app, row(app, name))
        if shown(app, "t1") == before:
            same.append(name)
        check(name + " is applied", presets(app)["applied"] == name, presets(app)["applied"])
        bring(app, "app-preset-remove")
        app.click_on("app-preset-remove")
        check(name + " leaves nothing", shown(app, "t2") == before)
    check("twenty of them", len(names) == 20)
    check("each one changes the photo", not same, same)


def test_replace(app, check):
    bring(app, "app-preset-2")
    before = shown(app, "r0")
    choose(app, "app-preset-2")
    first = shown(app, "r1")
    choose(app, "app-preset-3")
    app.key("ctrl+z")
    # the modules are the same to the last bit, but the pipe may round a few
    # pixels in another way after many changes
    off = max(abs(a - b) for p, q in zip(shown(app, "r2"), first) for a, b in zip(p, q))
    check("the other one comes back in one undo", off <= 1, off)
    app.key("ctrl+z")
    check("then the photo", shown(app, "r3") == before)


def test_over_settings(app, check):
    """on a photo that is not neutral, one of its sections being hidden"""
    def values():
        return app.state()["tools"]["reglages"]["reglages"]["values"]

    def settled():
        app.send("ready")
        app.send("sleep 0.3")
        return values()
    app.send("tool reglages")
    app.send("ready")
    for change in ("exp 0.5", "sat 20", "vib -10", "gra 25"):
        app.send("reglages-set " + change)
    app.send("reglages-save")
    app.send("ready")
    x, y, width, height = app.where("app-reglages-couleur")
    app.click(x + width - 23, y + 20)
    app.send("sleep 0.5")
    base = settled()
    before = shown(app, "s0")
    history = app.state()["history_hash"]
    check("they are set", (base["exp"], base["sat"], base["gra"]) == (0.5, 20, 25), base)
    app.send("tool prereglages")
    app.send("sleep 0.5")
    # contrast, highlights, shadows, vibrance, saturation...: not the grain
    choose(app, row(app, "Lumière douce"))
    after = settled()
    check("only what the preset holds has changed", after["gra"] == 25 and after["con"] == -12
          and after["exp"] != 0.5, after)
    bring(app, "app-preset-amount")
    x, y, width, height = app.where("app-preset-amount")
    app.drag(x + width // 2, y + height - 10, x + 3, y + height - 10, steps=12)
    check("0 is the photo before", presets(app)["amount"] == 0 and shown(app, "s1") == before,
          presets(app)["amount"])
    app.key("ctrl+z")
    app.key("ctrl+z")
    check("undone: the settings and the history", settled() == base
          and app.state()["history_hash"] == history, (history, app.state()["history_hash"]))
    # see test_replace: the pipe may round in another way, never by more than 1
    off = max(abs(a - b) for p, q in zip(shown(app, "s2"), before) for a, b in zip(p, q))
    check("and the photo, to 1/255", off <= 1, off)

    choose(app, row(app, "Lumière douce"))
    app.send("tool reglages")
    app.send("ready")
    app.send("reglages-set gra 40")
    app.send("reglages-save")
    app.send("tool prereglages")
    app.send("ready")
    bring(app, "app-preset-remove")
    app.click_on("app-preset-remove")
    now = settled()
    check("a slider moved since is kept when it is taken away",
          now["gra"] == 40 and now["exp"] == 0.5 and now["con"] == 0, now)

    choose(app, row(app, "Ciel dramatique"))
    app.send("show grid")
    app.send("sleep 1")
    path = glob.glob(os.path.join(app.home, ".config", "**", "library.db"), recursive=True)[0]
    base = sqlite3.connect("file:%s?mode=ro" % path, uri=True, timeout=20)
    frame = base.execute("select operation from history where operation in"
                         " ('crop', 'ashift', 'retouch', 'spots') and enabled = 1").fetchall()
    base.close()
    check("neither the frame nor the retouch", not frame, frame)
    app.send("show photo")


def test_grid_and_back(app, check):
    # the test before has left one on the photo
    bring(app, "app-preset-remove")
    app.click_on("app-preset-remove")
    before = shown(app, "g0")
    app.send("show grid")
    app.send("prereglages-lire")
    app.send("sheet lr")
    app.send("sleep 0.5")
    app.click_on("app-lr-0")
    app.wait(lambda s: s["sheet"] == "lr-bilan")
    app.click_on("app-report-try")
    app.wait(lambda s: s["tools"]["prereglages"]["applied"], 20)
    app.move(app.size()[0] // 2, 3)
    state = app.state()
    check("tried on the photo", state["view"] == "photo" and presets(app)["applied"] == "Ancien 2003",
          presets(app)["applied"])
    tried = shown(app, "g1")
    check("it shows", tried != before)
    app.send("show grid")
    app.send("sleep 0.5")
    app.send("show photo")
    app.send("ready")
    app.send("sleep 0.5")
    check("the photo still has it", presets(app)["applied"] == "Ancien 2003")
    bring(app, "app-preset-remove")
    app.click_on("app-preset-remove")
    # the haze is measured on the small picture, again each time the photo is
    # opened: with the same settings its light may differ in the sixth digit
    off = max(abs(a - b) for p, q in zip(shown(app, "g2"), before) for a, b in zip(p, q))
    check("and it can still be taken away, to 1/255", off <= 1, off)


def test_fast_pointer(app, check):
    """previews asked for faster than they come, and left behind"""
    bring(app, "app-preset-0")
    history = app.state()["history_hash"]
    for turn in range(12):
        for i in range(5):
            x, y, width, height = app.where("app-preset-%d" % i)
            app.move(x + 40, y + height // 2)
            app.send("sleep %.2f" % (0.02 + 0.05 * (turn % 5)))
        if turn % 3 == 0:
            app.key("Right")
            app.send("sleep 0.1")
            app.key("Left")
    app.move(app.size()[0] // 2, 3)
    app.send("ready")
    app.send("sleep 1.5")
    check("nothing is left over the photo", presets(app)["preview"] is None)
    check("nor in its history", app.state()["history_hash"] == history)
    log = app.send("log")
    check("darktable had nothing to say", not log.strip("[]\" "), log)
