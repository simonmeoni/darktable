"""lot 4, what changes several photos beside an export, and what the end of the
app cuts: a paste, a preset, an import."""

import importlib.util
import os
import time

import app as gui

_spec = importlib.util.spec_from_file_location("lot4_export", os.path.join(gui.HERE, "test_lot4_export.py"))
_e = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_e)
_serie, _import, _coller = _e._serie, _e._import, _e._serie._coller
said, messages, export, exported, questions = (
    _e.said, _e.messages, _e.export, _e.exported, _e.questions)
differ, settled = _serie.differ, _serie.settled

APP = dict(pictures=0, raw=False)
WAIT = "Attends la fin de l’export ou de l’impression"
CARD, LOTS = 60, 340


def calm(app):
    """a toast goes away by itself: it has no button, and two clicks there open
    the photo that is under it"""
    end = time.time() + 6
    while messages(app) and time.time() < end:
        time.sleep(0.2)
    _e.close_all(app)


def test_open(app, check):
    _e.test_open(app, check)
    # an export gives a photo that was never opened its first settings
    app.send("export album %d 1" % app.album)
    exported(app)
    _coller.grid(app)
    settled(app)


def paste(app):
    _serie.choose_all(app)
    app.key("ctrl+shift+v")


def preset(app):
    _serie.choose_all(app)
    app.click_on("app-selection-preset")
    app.send("sleep 0.5")
    app.click_on("app-preset-menu-0")


def over(app):
    """a paste, a preset or a series that runs"""
    end = time.time() + 120
    while time.time() < end:
        app.send("sleep 0.3")
        if "Arrêter" not in messages(app):
            break
    settled(app)


def series(app):
    _e.to_first(app)
    _e.to_sheet(app)
    _e.prepare(app)
    _e.begin(app)
    _e.ended(app)


def during_an_export(app):
    """several, that wait for each other: one is over in a few seconds"""
    calm(app)
    for _ in range(4):
        app.send("export album %d 2" % app.album)


def refused(app, check, what, do, before, *also):
    """do, then what else is to be tried before the exports are over"""
    during_an_export(app)
    do(app)
    # the message first: it goes away
    text = said(app, WAIT, 3)
    check("%s waits for the export, and says it" % what, text and export(app)["running"], messages(app))
    for step in also:
        step()
    check("the export still runs", export(app)["running"])
    # those that wait are of no use any more
    while "Arrêter" in messages(app):
        if app.where("app-stop"):
            app.click_on("app-stop")
        app.send("sleep 0.2")
    check.equal("%s: no photo has changed" % what, differ(before, settings_of(app)), [])
    calm(app)


def test_begun_during_an_export(app, check):
    _serie.go(app, "a.tif")
    _serie.copy(app, "exp 0.2")
    _coller.grid(app)
    settled(app)
    before = settings_of(app)
    refused(app, check, "a paste", paste, before)
    refused(app, check, "a preset", preset, before)


def stars(app, expected):
    """those of the photo, the exports may keep the window waiting"""
    end = time.time() + 5
    while app.state()["stars"] != expected and time.time() < end:
        time.sleep(0.05)
    return app.state()["stars"]


def test_undone_during_an_export(app, check):
    for what, do in (("a paste", paste), ("a preset", preset), ("a series", series)):
        _coller.grid(app)
        settled(app)
        before = settings_of(app)
        do(app)
        over(app)
        _coller.grid(app)
        after = settings_of(app)
        changed = differ(before, after)
        check("%s changes them" % what, len(changed) >= _e.MORE, len(changed))
        def by_button(name):
            # the message of the key goes away by itself; the others would stop the exports
            end = time.time() + 10
            while WAIT in messages(app) and time.time() < end:
                time.sleep(0.1)
            app.click_on(name)
            check("the button too", said(app, WAIT, 3), messages(app))

        def note():
            # it is no setting
            app.key("Home")
            app.key("4")
            noted = stars(app, 4)
            app.key("ctrl+z")
            check.equal("a note can be undone meanwhile", (noted, stars(app, 0)), (4, 0))
        refused(app, check, "the undo of %s" % what, lambda a: a.key("ctrl+z"), after,
                lambda: by_button("app-undo"), note)
        app.key("ctrl+z")
        app.send("sleep 0.5")
        settled(app)
        check.equal("then one undo puts them all back", differ(before, settings_of(app)), [])
        refused(app, check, "the redo of %s" % what, lambda a: a.key("ctrl+shift+z"), before,
                lambda: by_button("app-redo"))
        app.key("ctrl+shift+z")
        app.send("sleep 0.5")
        settled(app)
        check.equal("then one redo changes them all again", differ(after, settings_of(app)), [])
        app.key("ctrl+z")
        app.send("sleep 0.5")
        settled(app)
        calm(app)


def quit_now(app):
    """the question, then its button, before the work is over"""
    app.key("ctrl+q")
    end = time.time() + 5
    while not app.where("app-message-button") and time.time() < end:
        time.sleep(0.01)
    app.click_on("app-message-button")
    code = app.process.wait(timeout=120)
    app.empty = True
    app.start()
    app.send("sleep 1.5")
    return code


def cut(app, check, what, do, words):
    calm(app)
    do(app)
    check.equal("%s: Quitter quand même quits" % what, quit_now(app), 0)
    text = messages(app)
    settings = settings_of(app)
    done = [n for n in settings if settings[n] == app.settings_after[what][n]]
    left = [n for n in settings if settings[n] == app.settings_before[what].get(n)]
    check.equal("each photo is whole or untouched", sorted(done + left), sorted(settings))
    check("some of both", done and left, (len(done), len(left)))
    check("the next start tells it", "%s a été interrompu après %d photo%s sur %d." % (
        words, len(done), "s" if len(done) > 1 else "", len(settings)) in text, (len(done), text))
    app.capture("coupe-" + what.split()[-1])
    settled(app)
    print("  %d of %d done" % (len(done), len(settings)))
    check.equal("the .xmp says the same as the library", xmp_wrong(app), [])
    app.quit()
    app.empty = True
    app.start()
    app.send("sleep 1")
    check("it is told once", "interrompu" not in messages(app), messages(app))


def settings_of(app):
    """only what a photo looks like: not the dates"""
    return {name: _serie.rows(app, "select num, operation, op_params, enabled, blendop_params, multi_name"
                              " from history where imgid = ? order by num", imgid)
            for imgid, name in _serie.rows(app, "select id, filename from images")}


def xmp_wrong(app):
    wrong = []
    for name, steps in settings_of(app).items():
        path = os.path.join(app.photos, name + ".xmp")
        text = open(path, encoding="utf-8").read() if os.path.exists(path) else ""
        if text.count("darktable:operation=") != len(steps):
            wrong.append((name, text.count("darktable:operation="), len(steps)))
    return wrong


def test_quit_cuts(app, check):
    app.settings_before, app.settings_after = {}, {}
    # sixty are changed before the button can be clicked
    app.quit()
    for i in range(LOTS):
        os.link(os.path.join(app.photos, "b00.tif"), os.path.join(app.photos, "d%03d.tif" % i))
    app.empty = False
    app.start()
    app.send("export album %d 1" % app.album)
    exported(app)
    _coller.grid(app)
    _serie.choose_all(app)
    app.click_on("app-selection-preset")
    app.send("sleep 0.5")
    app.click_on("app-preset-menu-1")
    over(app)
    _serie.go(app, "a.tif")
    _serie.copy(app, "exp 0.4")
    app.send("reglages-set exp 0.9")
    app.send("ready")
    for what, do, words in (("a paste", paste, "Le collage des réglages"),
                            ("a preset", preset, "Le préréglage")):
        _coller.grid(app)
        settled(app)
        app.settings_before[what] = settings_of(app)
        do(app)
        over(app)
        app.settings_after[what] = settings_of(app)
        same = [n for n, steps in app.settings_after[what].items() if steps == app.settings_before[what][n]]
        check.equal("%s changes each of them" % what, same, [])
        app.key("ctrl+z")
        app.send("sleep 0.5")
        settled(app)
        check.equal("%s is undone" % what, settings_of(app), app.settings_before[what])
        cut(app, check, what, do, words)


def test_quit_during_an_import(app, check):
    card = os.path.join(app.home, "disks", "SEULE")
    os.makedirs(card + "/DCIM")
    with open(gui.RAW, "rb") as f:
        raw = f.read()
    for i in range(CARD):
        with open(card + "/DCIM/IMG_%04d.CR2" % i, "wb") as f:
            f.write(raw + b"%08d" % i)
    app.click_on("app-tool-importer")
    app.wait(lambda s: s["sheet"] == "importer")
    app.send("importer source " + card)
    _import.until(app, lambda s: not s["scanning"] and len(s["cells"]) == CARD, 60)
    # nothing says here that it is a card: copies have to be asked for
    app.send("sleep 0.5")
    app.click_on("app-import-files")
    app.key("Up", "Return")
    app.send("sleep 0.3")
    app.click_on("app-import-go")
    _import.until(app, lambda s: s["phase"] == "running" and s["done"] > 3)
    app.key("ctrl+q")
    check("an import alone asks too", said(app, "L’import des photos n’est pas fini", 3)
          and " sur %d" % CARD in messages(app) and questions(app) == 1, messages(app))
    app.capture("quitter-import")
    front = app.where("app-messages-front")
    check("the question is over the sheet", front and front[3] > 1 and app.state()["sheet"] == "importer",
          (front, app.state()["sheet"]))
    app.click_on("app-message-button")
    check.equal("Quitter quand même quits", app.process.wait(timeout=60), 0)
    known = [n for n, in _serie.rows(app, "select filename from images where filename like 'IMG_%'")]
    copies = {}
    for top, _, names in os.walk(app.home):
        if "disks" not in top:
            copies.update({n: os.path.join(top, n) for n in names if "IMG_" in n and not n.endswith(".xmp")})
    whole = [n for n, path in copies.items() if n in known
             and open(path, "rb").read() == open(card + "/DCIM/" + n, "rb").read()]
    check.equal("what is in the library is whole", sorted(whole), sorted(known))
    print("  %d in the library, %d files, others: %s" % (len(known), len(copies), sorted(set(copies) - set(known))))
    app.start({"app/import_disks": os.path.join(app.home, "disks")})
    app.send("sleep 1.5")
    print("  the next start says: %r, phase %s" % (messages(app), _import.importer(app)["phase"]))
    app.click_on("app-tool-importer")
    app.wait(lambda s: s["sheet"] == "importer")
    app.send("importer source " + card)
    _import.until(app, lambda s: not s["scanning"] and len(s["cells"]) == CARD, 60)
    app.send("sleep 0.5")
    app.capture("carte-rouverte")
    app.click_on("app-import-go")
    state = _import.until(app, lambda s: s["phase"] not in ("none", "running"), 180)
    names = [n for n, in _serie.rows(app, "select filename from images where filename like 'IMG_%'")]
    check.equal("the card opened again: only the others come", (state["total"], len(names), len(set(names))),
                (CARD - len(known), CARD, CARD))
    left = [n for top, _, found in os.walk(app.home) if "disks" not in top
            for n in found if n.endswith(".import")]
    check.equal("no half file stays", left, [])


def test_the_question_goes_with_the_import(app, check):
    _import.close(app)
    calm(app)
    card = os.path.join(app.home, "disks", "COURTE")
    os.makedirs(card + "/DCIM")
    with open(gui.RAW, "rb") as f:
        raw = f.read()
    for i in range(4):
        with open(card + "/DCIM/NEW_%04d.CR2" % i, "wb") as f:
            f.write(raw + b"n%07d" % i)
    app.click_on("app-tool-importer")
    app.wait(lambda s: s["sheet"] == "importer")
    app.send("importer source " + card)
    _import.until(app, lambda s: not s["scanning"] and len(s["cells"]) == 12, 60)
    app.click_on("app-import-go")
    _import.until(app, lambda s: s["phase"] == "running")
    app.key("ctrl+q")
    check("it asks", said(app, "L’import des photos n’est pas fini", 3), messages(app))
    _import.until(app, lambda s: s["phase"] not in ("none", "running"), 120)
    app.send("sleep 1")
    check.equal("the question goes at the end of the import", questions(app), 0)
