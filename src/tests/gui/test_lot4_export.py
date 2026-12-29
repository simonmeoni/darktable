"""lot 4, a series beside an export, a print, an import and the end of the app:
one writer of photos at a time, one question, nothing half made.
CUPS_ROOT: see test_lot8_impression.py; without it the prints are not run."""

import glob
import importlib.util
import os
import sqlite3
import subprocess
import time

import app as gui


def _load(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(gui.HERE, "test_%s.py" % name))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


_serie, _print = _load("lot4_serie"), _load("lot8_impression")
_export, _import = _load("lot8_export"), _load("lot9_surete")
export, exports, listing = _export.export, _export.exports, _export.listing
series, ended, begin, prepare, to_sheet, count, shapes, settled = (
    _serie.series, _serie.ended, _serie.begin, _serie.prepare, _serie.to_sheet, _serie.count,
    _serie.shapes, _serie.settled)

APP = dict(pictures=0, raw=False)
MORE, NEW = 60, 100
NAMES = ["b%02d.tif" % i for i in range(MORE)]
CUT = ("a_colle.tif", "a_preset.tif")


def messages(app):
    """on one line: send() only answers with the first one. A question may be in
    front of a sheet"""
    front = app.where("app-messages-front")
    # empty, it is one pixel high
    app.send("text " + ("app-messages-front" if front and front[3] > 1 else "app-messages"))
    app.send("state")
    with open(app.log.name, "rb") as f:
        f.seek(max(0, os.path.getsize(app.log.name) - 100000))
        text = f.read().decode(errors="replace")
    return " ".join(text[text.rindex("[app] text") + 10:].split("[app] state")[0].split())


def close_all(app):
    for _ in range(20):
        place = app.where("app-message")
        if not place:
            return
        app.click(place[0] + place[2] - 30, place[1] + place[3] // 2)
        app.send("sleep 0.2")


def answer_to(app, wanted):
    """the button of that message, once those before it are closed"""
    for _ in range(6):
        app.send("sleep 0.3")
        if wanted in app.send("text app-message"):
            app.click_on("app-message-button")
            return
        place = app.where("app-message")
        app.click(place[0] + place[2] - 30, place[1] + place[3] // 2)
    raise AssertionError(messages(app))


def said(app, wanted, timeout=5):
    end = time.time() + timeout
    while wanted not in messages(app) and time.time() < end:
        time.sleep(0.05)
    return wanted in messages(app)


def exported(app):
    answer = _export.done(app)
    app.send("sleep 0.3")
    return answer


def undo(app):
    app.key("ctrl+z")
    app.send("sleep 0.6")
    return {count(shapes(app, n)) for n in NAMES}


def test_open(app, check):
    app.quit()
    app.cups = _print.Cups(app)
    if app.cups.can_run():
        app.cups.start()
        app.cups.add("Bureau", "Canon du salon")
        os.environ["CUPS_SERVER"] = app.cups.socket
    _serie.photo(os.path.join(app.photos, "a.tif"), 20, ("rgb(150,170,190)", "rgb(190,180,160)"))
    _serie.photo(os.path.join(app.photos, NAMES[0]), 21, ("rgb(120,150,120)", "rgb(170,160,150)"))
    for name in NAMES[1:]:
        os.link(os.path.join(app.photos, NAMES[0]), os.path.join(app.photos, name))
    app.start()
    app.quit()
    app.base = glob.glob(os.path.join(app.home, ".config", "**", "library.db"), recursive=True)[0]
    db = sqlite3.connect(app.base)
    db.execute("attach database ? as data", (os.path.join(os.path.dirname(app.base), "data.db"),))
    app.album = db.execute("insert into data.tags (name) values ('albums|Tout')").lastrowid
    for k, (imgid,) in enumerate(db.execute("select id from images order by filename").fetchall()):
        db.execute("insert into tagged_images (imgid, tagid, position) values (?, ?, ?)",
                   (imgid, app.album, (k + 1) << 32))
    db.commit()
    db.close()
    app.empty = True
    app.start()
    app.send("show photo")
    app.send("ready")
    to_first(app)
    app.click_on("app-revue-search")
    _serie.idle(app)
    _serie.bottom(app)
    app.click_on("app-revue-correct")
    _serie.idle(app)
    _serie.settle(app)
    app.made = _serie.corrections(app)
    check("the first one is corrected", app.made > 5, app.made)


def to_first(app):
    _serie.go(app, "a.tif")
    _serie.open_section(app)
    x, y, w, h = app.where("app-revue-kinds")
    app.click(x + w * 3 // 4, y + h // 2)


def ready_to_apply(app):
    to_sheet(app)
    prepare(app)


def test_export_during_a_series(app, check):
    ready_to_apply(app)
    begin(app)
    app.send("export album %d 1" % app.album)
    answer = export(app)
    check("the export of an album waits", not answer["running"] and series(app)["running"], answer)
    check("and says why", said(app, "Attends la fin de la série", 1), messages(app))
    check("it ends", ended(app))
    check.equal("no file", listing(exports(app)) if os.path.exists(exports(app)) else [], [])
    check.equal("undone", undo(app), {0})
    close_all(app)
    ready_to_apply(app)
    begin(app)
    app.click_on("app-export")
    app.wait(lambda s: s["sheet"] == "exporter")
    app.click_on("app-exporter-go")
    running = series(app)["running"]
    check("from its sheet too, that stays open", running and app.state()["sheet"] == "exporter"
          and not export(app)["running"], (running, app.state()["sheet"]))
    check("with the reason", said(app, "Attends la fin de la série", 1), messages(app))
    app.capture("export-refuse")
    check("the series ends", ended(app))
    check.equal("each photo is whole", {count(shapes(app, n)) for n in NAMES}, {app.made})
    app.click_on("app-exporter-go")
    answer = exported(app)
    check.equal("the same click exports, once it is over", (answer["exported"], answer["failed"]), (1, 0))
    check.equal("undone too", undo(app), {0})
    close_all(app)


def test_series_during_an_export(app, check):
    to_sheet(app)
    app.send("export album %d 2" % app.album)
    app.click_on("app-serie-next")
    check("the series waits", not series(app)["running"] and export(app)["running"], series(app))
    check("and says why", said(app, "Attends la fin de l’export", 1), messages(app))
    check.equal("its sheet stays", app.state()["sheet"], "serie")
    app.capture("serie-refusee")
    answer = exported(app)
    check.equal("the export is whole", (answer["exported"], answer["failed"]), (MORE + 1, 0))
    close_all(app)
    # begun while the series was being checked
    prepare(app)
    app.send("export album %d 1" % app.album)
    x, y, _, _ = app.where("app-planche-area")
    app.click(x + 30, y + 60)
    app.click_on("app-planche-keep")
    check("nothing is written beside the export", not series(app)["running"] and export(app)["running"])
    check("and it says why", said(app, "Attends la fin de l’export", 1), messages(app))
    check.equal("nothing changed", {count(shapes(app, n)) for n in NAMES}, {0})
    exported(app)
    check("what was checked is kept", said(app, "prêtes à contrôler"), messages(app))
    answer_to(app, "prêtes à contrôler")
    app.wait(lambda s: s["sheet"] == "planche")
    check.equal("with what was refused", _serie.revue(app, "planche")["refused"], 1)
    app.click_on("app-planche-keep")
    check("it can be applied now", ended(app))
    check.equal("the shapes", sum(count(shapes(app, n)) for n in NAMES), MORE * app.made - 1)
    undo(app)
    close_all(app)


def test_retry_during_a_series(app, check):
    path = os.path.join(app.photos, NAMES[5])
    _serie.go(app, "a.tif")
    os.rename(path, path + ".away")
    app.send("export album %d 1" % app.album)
    exported(app)
    os.rename(path + ".away", path)
    check("one failed", said(app, "1 photo non exportée"), messages(app))
    # the good news is the first message
    place = app.where("app-message")
    app.click(place[0] + place[2] - 30, place[1] + place[3] // 2)
    app.send("sleep 0.3")
    check("alone", "Ouvrir le dossier" not in messages(app), messages(app))
    ready_to_apply(app)
    begin(app)
    app.click_on("app-message-button")
    text = messages(app)
    check("Réessayer waits", series(app)["running"] and not export(app)["running"])
    check("and stays, with the reason", "1 photo non exportée" in text and "Attends la fin de la série" in text, text)
    ended(app)
    answer_to(app, "non exportée")
    check.equal("then it exports", exported(app)["exported"], 1)
    undo(app)
    close_all(app)


def test_print(app, check):
    if not app.cups.process:
        print("  not run: no cupsd")
        return
    ready_to_apply(app)
    begin(app)
    _print.open_print(app)
    app.click_on("app-imprimer-go")
    running = series(app)["running"]
    check("a print waits for a series", running and app.state()["sheet"] == "imprimer"
          and not _print.printing(app)["printing"], (running, app.state()["sheet"]))
    check("and says it", said(app, "Attends la fin de la série", 1), messages(app))
    ended(app)
    app.click_on("app-imprimer-go")
    check.equal("then it prints", _print.done(app)["sent"], 1)
    undo(app)
    close_all(app)


def questions(app):
    """each has this button"""
    return messages(app).count("Quitter quand même")


def test_question_of_two(app, check):
    """an export and a print: one question, that says what is left"""
    if not app.cups.process:
        return
    app.send("export album %d 2" % app.album)
    _print.open_print(app)
    app.click_on("app-imprimer-go")
    app.key("ctrl+q")
    app.key("ctrl+q")
    check("both are named", said(app, "L’export n’est pas fini") and said(app, "L’impression non plus"), messages(app))
    check.equal("one question", questions(app), 1)
    app.capture("question")
    app.send("sleep 0.5")
    alone = False
    end = time.time() + 120
    while time.time() < end and (export(app)["running"] or _print.printing(app)["printing"]):
        # one probe later the print may be over
        text = messages(app)
        alone = alone or ("L’impression n’est pas finie" in text and "L’export n’est pas" not in text)
        time.sleep(0.02)
    check("the export over, it speaks of the print alone", alone)
    app.send("sleep 0.4")
    check.equal("all over, no question", questions(app), 0)
    close_all(app)


def test_import_during_a_series(app, check):
    """it only writes new photos"""
    card = os.path.join(app.home, "disks", "CARTE")
    os.makedirs(card + "/DCIM")
    with open(gui.RAW, "rb") as f:
        raw = f.read()
    for i in range(NEW):
        # each is another photo
        with open(card + "/DCIM/IMG_%04d.CR2" % i, "wb") as f:
            f.write(raw + b"%08d" % i)
    to_sheet(app)
    app.click_on("app-serie-next")
    app.click_on("app-tool-importer")
    app.wait(lambda s: s["sheet"] == "importer")
    app.send("importer source " + card)
    _import.until(app, lambda s: not s["scanning"] and len(s["cells"]) == NEW, 60)
    ended(app)
    # nothing says here that it is a card: copies have to be asked for
    app.send("sleep 0.5")
    app.click_on("app-import-files")
    app.key("Up", "Return")
    app.send("sleep 0.3")
    app.click_on("app-import-go")
    _import.until(app, lambda s: s["phase"] == "running")
    _import.close(app)
    answer_to(app, "prêtes à contrôler")
    app.wait(lambda s: s["sheet"] == "planche")
    app.send("sleep 0.4")
    begin(app)
    meanwhile = series(app)["running"] and _import.importer(app)["phase"] == "running"
    app.key("ctrl+q")
    asked = messages(app)
    state = _import.until(app, lambda s: s["phase"] not in ("none", "running"), 180)
    check("both at once", meanwhile, meanwhile)
    check("one question, that names both", asked.count("Quitter quand même") == 1 and "de la série n’est" in asked
          and "L’import des photos n’est pas fini" in asked, asked)
    check.equal("the import is whole", (state["phase"], state["done"]), ("finished", NEW))
    check("the series ends", ended(app))
    made = {count(shapes(app, n)) for n in NAMES}
    check.equal("the series too", made, {app.made})
    names = [n for n, in _serie.rows(app, "select filename from images where filename like 'IMG_%'")]
    check.equal("the new photos, once each", (len(names), len(set(names))), (NEW, NEW))
    check.equal("without any correction", {count(shapes(app, n)) for n in names[::10]}, {0})
    undo(app)
    close_all(app)


def test_quit_during_a_series(app, check):
    ready_to_apply(app)
    begin(app)
    app.key("ctrl+q")
    check("quitting asks", said(app, "La correction de la série n’est pas finie", 2), messages(app))
    check("and the series goes on", series(app)["running"])
    place = app.where("app-message-button")
    app.capture("quitter-serie")
    check("the question goes with it", ended(app) and not questions(app), messages(app))
    undo(app)
    close_all(app)
    ready_to_apply(app)
    begin(app)
    # at once: a hundred photos are written in a second
    app.xdotool("key", "ctrl+q", "mousemove", place[0] + place[2] // 2, place[1] + place[3] // 2,
                "sleep", "0.1", "click", 1)
    check.equal("Quitter quand même quits", app.process.wait(timeout=60), 0)
    app.start()
    app.send("sleep 1")
    made = {n: count(shapes(app, n)) for n in NAMES}
    done = [n for n in NAMES if made[n]]
    check("each photo is whole or as before", set(made.values()) <= {0, app.made}, made)
    check("not all of them", len(done) < MORE, len(done))
    check("the next start says it", said(app, "interrompue après %d photo" % len(done)), messages(app))
    app.capture("interrompue")
    same_files(app, check, done)
    close_all(app)


def same_files(app, check, done):
    """the .xmp has what the library has"""
    settled(app)
    wrong = []
    for n in NAMES:
        path = os.path.join(app.photos, n + ".xmp")
        shown = open(path, encoding="utf-8").read().count('darktable:mask_type=') if os.path.exists(path) else 0
        if bool(shown) != (n in done):
            wrong.append(n)
    check.equal("the .xmp too", wrong, [])


def test_quit_during_a_paste_and_a_preset(app, check):
    app.send("show photo")
    app.send("ready")
    _serie.go(app, "a.tif")
    _serie.copy(app, "exp 0.2")
    app.click_on("app-all-photos")
    _serie.choose_all(app)
    app.key("ctrl+shift+v")
    app.key("ctrl+q")
    check("a paste: quitting asks", said(app, "Le collage des réglages n’est pas fini", 2), messages(app))
    _serie._coller.pasted(app)
    app.send("sleep 0.4")
    check.equal("and stops asking at its end", questions(app), 0)
    app.click_on("app-selection-preset")
    app.send("sleep 0.5")
    app.click_on("app-preset-menu-0")
    app.key("ctrl+q")
    check("a preset: quitting asks", said(app, "Le préréglage n’est pas fini", 2), messages(app))
    app.send("sleep 0.1")
    end = time.time() + 120
    while questions(app) and time.time() < end:
        time.sleep(0.1)
    check.equal("and stops asking at its end", questions(app), 0)
    close_all(app)
