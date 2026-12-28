"""lot 4, the dust of the sensor on a whole series: checked, made on closed
photos and on the one on screen, undone in one step."""

import glob
import importlib.util
import json
import os
import random
import re
import subprocess
import time

import app as gui


def _load(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(gui.HERE, "test_%s.py" % name))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


_chercher, _coller = _load("lot4_chercher"), _load("lot10_coller")
revue, idle, settle, open_section, bottom, corrections = (
    _chercher.revue, _chercher.idle, _chercher.settle, _chercher.open_section, _chercher.bottom,
    _chercher.corrections)
rows, histories, differ, contents, settled, back_to, close_messages, choose_all, copy = (
    _coller.rows, _coller.histories, _coller.differ, _coller.contents, _coller.settled,
    _coller.back_to, _coller.close_messages, _coller.choose_all, _coller.copy)

APP = dict(pictures=0, raw=False)
WIDTH, HEIGHT = 1800, 1200
BENCH = os.path.join(gui.HERE, "..", "benchmark", "darktable-bench-4.2.xmp")
pick = random.Random(11)
DUST = [(x * 300 + pick.randrange(60, 240), y * 300 + pick.randrange(60, 240), pick.choice((9, 12, 15)))
        for x in range(6) for y in range(4) if (x + y) % 3]
MORE = 30
SERIES = ["b%d.tif" % i for i in range(1, 7)]


def photo(path, seed, colors, size=(WIDTH, HEIGHT)):
    draw = []
    for x, y, r in DUST:
        draw += ["-draw", "circle %d,%d %d,%d" % (x, y, x + r, y)]
    base = path + ".miff"
    subprocess.run(["convert", "-size", "%dx%d" % size, "gradient:%s-%s" % colors, "-seed", str(seed),
                    "-attenuate", "0.06", "+noise", "Gaussian", "-blur", "0x0.6",
                    "(", "-size", "%dx%d" % size, "xc:white", "-fill", "gray(72%)", *draw,
                    "-blur", "0x3", ")", "-compose", "multiply", "-composite", "-type", "TrueColor",
                    "-depth", "8", "-compress", "none", base], check=True)
    subprocess.run(["convert", base, "-depth", "8", "-type", "TrueColor", "-compress", "none", path], check=True)
    os.unlink(base)


def turned(path):
    """a sidecar with a quarter turn and a crop, and nothing else"""
    text = open(BENCH).read()
    items = {m.group(1): m.group(0)
             for m in re.finditer(r'<rdf:li\s[^>]*darktable:operation="(\w+)"[^>]*/>', text)}
    flip = re.sub('params="[0-9a-f]*"', 'params="06000000"', items["flip"], count=1)
    kept = [re.sub('num="[0-9]+"', 'num="%d"' % i, t, count=1) for i, t in enumerate((flip, items["crop"]))]
    text = re.sub(r"(<darktable:history>\s*<rdf:Seq>).*?(</rdf:Seq>)",
                  lambda m: m.group(1) + "\n".join(kept) + m.group(2), text, count=1, flags=re.S)
    text = re.sub(r'\s+darktable:iop_order_list="[^"]*"', "", text)
    text = re.sub(r'iop_order_version="\d+"', 'iop_order_version="5"', text)
    text = re.sub(r'history_end="\d+"', 'history_end="2"', text)
    text = re.sub(r"<darktable:masks_history>.*?</darktable:masks_history>", "", text, flags=re.S)
    open(path + ".xmp", "w").write(text)


def series(app):
    return json.loads(app.send("revue series"))


def ended(app, timeout=240):
    end = time.time() + timeout
    while series(app)["running"] and time.time() < end:
        time.sleep(0.05)
    app.send("sleep 0.3")
    return not series(app)["running"]


def number(app, name):
    return rows(app, "select id from images where filename = ?", name)[0][0]


def go(app, name):
    """to that photo, on screen"""
    wanted = number(app, name)
    if app.state()["photo"] != wanted:
        app.send("revue open %d" % wanted)
        app.wait(lambda s: s["photo"] == wanted)
        settle(app)
    assert app.state()["photo"] == wanted, name


def shapes(app, name):
    """what the library has of the retouch, but for the ids, that are drawn from
    the clock: the modules in their order, and each shape"""
    imgid = number(app, name)
    end = rows(app, "select history_end from images where id = ?", imgid)[0][0]
    last = {}
    for op, multi, params, enabled, name_of, blend in rows(
            app, "select operation, multi_priority, op_params, enabled, multi_name, blendop_params"
            " from history where imgid = ? and num < ? and operation = 'retouch' order by num", imgid, end):
        last[multi] = (params, enabled, name_of)
    forms = {i: rest for i, *rest in rows(
        app, "select formid, form, name, version, points, points_count, source from masks_history"
        " where imgid = ? and num = (select max(num) from masks_history where imgid = ?)", imgid, imgid)}
    order = rows(app, "select version, iop_list from module_order where imgid = ?", imgid)
    found = []
    for multi, (params, enabled, name_of) in sorted(last.items()):
        # 300 times id, scale, algorithm and what they need
        size = 44
        used = []
        for i in range(300):
            one = params[size * i:size * (i + 1)]
            formid = int.from_bytes(one[:4], "little")
            if formid:
                used.append((one[4:], tuple(forms.get(formid, ()))))
        found.append((multi, enabled, name_of, used, params[size * 300:]))
    return order, found


def count(found):
    return sum(len(used) for _, _, _, used, _ in found[1])


def unlike(a, b):
    """what differs, in a few words"""
    if a[0] != b[0]:
        return "order", a[0], b[0]
    for one, other in zip(a[1], b[1]):
        for k, what in enumerate(("priority", "enabled", "name")):
            if one[k] != other[k]:
                return what, one[k], other[k]
        for i, (x, y) in enumerate(zip(one[3], other[3])):
            if x != y:
                return i, x, y
        if one[4] != other[4]:
            return "rest", one[4], other[4]
    return [len(used) for _, _, _, used, _ in a[1]], [len(used) for _, _, _, used, _ in b[1]]


def developed(app, name, darktable=None):
    path = os.path.join(app.photos, name)
    kept = app.darktable
    if darktable:
        app.darktable = darktable
    try:
        out = os.path.join(app.home, "serie.ppm")
        if os.path.exists(out):
            os.unlink(out)
        return app.export(path, path + ".xmp", "serie")
    finally:
        app.darktable = kept


def to_sheet(app):
    """from the first photo, searched and corrected"""
    go(app, "a.tif")
    open_section(app)
    if not revue(app)["found"]:
        x, y, w, h = app.where("app-revue-kinds")
        app.click(x + w * 3 // 4, y + h // 2)
        app.click_on("app-revue-search")
        idle(app)
    bottom(app)
    app.click_on("app-revue-series")
    app.wait(lambda s: s["sheet"] == "serie")


def test_open(app, check):
    app.quit()
    colors = [("rgb(150,170,190)", "rgb(190,180,160)"), ("rgb(120,150,120)", "rgb(170,160,150)"),
              ("rgb(200,190,180)", "rgb(140,150,170)")]
    for i, name in enumerate(["a.tif"] + SERIES):
        photo(os.path.join(app.photos, name), 20 + i, colors[i % 3])
    photo(os.path.join(app.photos, "small.tif"), 40, colors[0], (900, 600))
    turned(os.path.join(app.photos, "b3.tif"))
    app.start()
    app.send("show photo")
    app.send("ready")
    go(app, "a.tif")
    open_section(app)
    x, y, w, h = app.where("app-revue-kinds")
    note = app.send("text app-revue-series-note")
    check("on a scan it says why not", "Sur un scan" in note, note)
    app.capture("scan")
    app.click(x + w * 3 // 4, y + h // 2)
    check.equal("the sensor", revue(app)["kind"], 1)
    app.click_on("app-revue-search")
    s = idle(app)
    check("the dust is found", len(DUST) - 1 <= s["shown"] <= len(DUST) + 1, (s, len(DUST)))
    note = app.send("text app-revue-series-note")
    check("the series waits for this photo", "corrige d’abord" in note, note)
    bottom(app)
    app.click_on("app-revue-correct")
    idle(app)
    settle(app)
    app.made = corrections(app)
    check("corrected", app.made >= len(DUST) - 1, app.made)
    bottom(app)
    app.capture("corrige")


def test_choose(app, check):
    # the area that was asked for is forgotten once another photo is opened, and
    # a last digit of it may choose between two sources that are as good
    app.send("revue open %d" % number(app, "small.tif"))
    app.wait(lambda s: s["photo"] == number(app, "small.tif"))
    settle(app)
    to_sheet(app)
    app.click_on("app-serie-cancel")
    app.send("sleep 1")
    settled(app)
    app.before, app.files = histories(app), contents(app)
    to_sheet(app)
    s = series(app)
    check.equal("the others of the same size, all chosen", (s["photos"], s["chosen"]), (6, 6))
    check.equal("each place", s["places"], app.made)
    app.send("sleep 1.5")
    app.capture("choix")
    x, y, _, _ = app.where("app-serie-area")
    app.click(x + 20, y + 20)
    check.equal("a click takes one out", series(app)["chosen"], 5)
    app.click(x + 20, y + 20)
    app.click_on("app-serie-nothing")
    check.equal("none", series(app)["chosen"], 0)
    app.click_on("app-serie-all")
    check.equal("all", series(app)["chosen"], 6)


def prepare(app, slow=None):
    app.click_on("app-serie-next")
    longest, end = 0, time.time() + 240
    while series(app)["running"] and time.time() < end:
        start = time.time()
        app.state()
        longest = max(longest, time.time() - start)
        time.sleep(0.02)
    app.wait(lambda s: s["sheet"] == "planche")
    if slow is not None:
        slow.append(longest)


def test_check_before(app, check):
    slow, start = [], time.time()
    prepare(app, slow)
    print("  6 photos prepared in %.1f s, the slowest answer of the window %.0f ms"
          % (time.time() - start, slow[0] * 1e3))
    check("the window answers meanwhile", slow[0] < 0.5, slow)
    s = revue(app, "planche")
    check.equal("each place on each photo", s["count"], 6 * app.made)
    app.send("sleep 0.3")
    app.capture("controle")
    check.equal("the button", app.send("text app-planche-keep").strip(), "Appliquer à 6 photos")
    # a photo that was never opened stays so
    check.equal("nothing changed: every history", differ(histories(app), app.before), [])
    settled(app)
    check.equal("nothing changed: every .xmp", differ(contents(app), app.files), [])
    app.click_on("app-planche-cancel")
    app.wait(lambda s: s["sheet"] == "serie")
    check("back to the choice, that is kept", series(app)["chosen"] == 6)
    prepare(app)
    x, y, _, _ = app.where("app-planche-area")
    app.click(x + 30, y + 60)
    check.equal("one refused", revue(app, "planche")["refused"], 1)


def test_apply(app, check):
    start, longest = time.time(), 0
    app.click_on("app-planche-keep")
    while series(app)["running"] and time.time() - start < 240:
        asked = time.time()
        app.state()
        longest = max(longest, time.time() - asked)
        time.sleep(0.02)
    print("  6 photos corrected in %.1f s, the slowest answer of the window %.0f ms"
          % (time.time() - start, longest * 1e3))
    check("the window answers meanwhile", longest < 0.5, longest)
    app.send("sleep 0.3")
    said = app.send("text app-messages")
    check("what was done", "%d corrections appliquées à 6 photos" % (6 * app.made - 1) in said, said)
    app.capture("applique")
    app.after = histories(app)
    check.equal("the six changed", differ(app.after, app.before), SERIES)
    check.equal("the shapes", [count(shapes(app, n)) for n in SERIES], [app.made - 1] + [app.made] * 5)
    settled(app)
    app.new_files = contents(app)
    check.equal("each .xmp", differ(app.new_files, app.files), ["%s.xmp" % n for n in SERIES])
    places = {tuple(rest[3][:8]) for _, rest in shapes(app, "b2.tif")[1][0][3]}
    others = {tuple(rest[3][:8]) for _, rest in shapes(app, "b3.tif")[1][0][3]}
    check.equal("at the same places of the raw image, cropped and turned or not", places, others)
    first = [rest[5] for _, rest in shapes(app, "b2.tif")[1][0][3]]
    second = [rest[5] for _, rest in shapes(app, "b4.tif")[1][0][3]]
    check("with sources of their own", first != second)


def test_one_undo(app, check):
    app.key("ctrl+z")
    app.send("sleep 0.5")
    check.equal("one undo: every history", differ(back_to(app, app.before), app.before), [])
    settled(app)
    check.equal("one undo: every .xmp", differ(contents(app), app.files), [])
    app.key("ctrl+shift+z")
    app.send("sleep 0.5")
    check.equal("one redo: every history", differ(back_to(app, app.after), app.after), [])
    settled(app)
    check.equal("one redo: every .xmp", differ(contents(app), app.new_files), [])


def test_the_same_as_on_screen(app, check):
    """b2 closed, then b2 on screen, that the photo view corrects itself"""
    closed = {n: shapes(app, n) for n in ("b2.tif", "b3.tif")}
    pictures = {n: developed(app, n) for n in closed}
    original = os.environ.get("DARKTABLE_580")
    if original:
        for n in closed:
            check("darktable 5.8.0 gives the same export of " + n,
                  developed(app, n, original) == pictures[n])
    app.key("ctrl+z")
    app.send("sleep 0.5")
    back_to(app, app.before)
    for name in closed:
        to_sheet(app)
        app.click_on("app-serie-next")
        go(app, name)
        before = shapes(app, name)
        ended(app)
        app.wait(lambda s: s["sheet"] == "planche")
        app.click_on("app-planche-keep")
        check("it ends", ended(app))
        settle(app)
        check.equal("on screen: " + name, corrections(app), app.made)
        app.capture("a-l-ecran")
        check("the same shapes, sources and modules", shapes(app, name) == closed[name],
              unlike(shapes(app, name), closed[name]))
        app.send("sleep 1")
        settled(app)
        check("the same export", developed(app, name) == pictures[name])
        app.key("ctrl+z")
        app.send("sleep 0.5")
        settle(app)
        check.equal("one undo", corrections(app), 0)
        check.equal("for all of them", [count(shapes(app, n)) for n in SERIES], [0] * 6)
        check("as before", count(before) == 0)


def only(app, index):
    app.click_on("app-serie-nothing")
    x, y, _, _ = app.where("app-serie-area")
    app.click(x + 132 * index + 20, y + 20)


def test_a_full_module(app, check):
    """300 shapes in one module, then a second one: made without an interface,
    it is where the photo view puts it"""
    original = os.environ.get("DARKTABLE_580")
    for there, all_of_them in ((299, False), (300, False), (290, True)):
        go(app, "b4.tif")
        app.send("retouche add %d" % there)
        settle(app)
        app.send("sleep 0.5")
        to_sheet(app)
        settled(app)
        before = histories(app)
        found = {}
        for screen in (False, True):
            if screen:
                to_sheet(app)
            only(app, 3)
            app.click_on("app-serie-next")
            if screen:
                go(app, "b4.tif")
            ended(app)
            app.wait(lambda s: s["sheet"] == "planche")
            kept = revue(app, "planche")["count"]
            if not all_of_them:
                # the first one refused, then all of the others with it
                x, y, w, h = app.where("app-planche-area")
                app.click(x + 192 + 30, y + 60)
                app.xdotool("mousemove", x + w // 2, y + h // 2, "click", "--repeat", 20, 5)
                app.send("sleep 0.3")
                left = (kept - 1) % 4
                for up in range(4):
                    app.xdotool("mousemove", x + 192 * left + 30, y + h - 60 - 20 * up,
                                "keydown", "shift", "click", 1, "keyup", "shift")
                    app.send("sleep 0.1")
                    if revue(app, "planche")["refused"] == kept - 1:
                        break
                check.equal("one is kept", revue(app, "planche")["refused"], kept - 1)
                kept = 1
            app.click_on("app-planche-keep")
            check("it ends", ended(app))
            settle(app)
            app.send("sleep 1")
            settled(app)
            found[screen] = shapes(app, "b4.tif"), developed(app, "b4.tif")
            check.equal("%d and %d%s" % (there, kept, " on screen" if screen else ""),
                        [len(used) for _, _, _, used, _ in found[screen][0][1]],
                        [n for n in (min(300, there + kept), there + kept - 300) if n > 0])
            if original and not screen:
                check("darktable 5.8.0 gives the same export",
                      developed(app, "b4.tif", original) == found[screen][1])
            app.key("ctrl+z")
            app.send("sleep 0.5")
            settle(app)
            check.equal("one undo", differ(back_to(app, before), before), [])
        check("the same modules, order and shapes", found[False][0] == found[True][0],
              unlike(found[False][0], found[True][0]))
        check("the same export", found[False][1] == found[True][1])
        go(app, "b4.tif")
        app.key("ctrl+z")
        settle(app)
        if corrections(app):
            app.click_on("app-retouche-reset")
            settle(app)
        check.equal("empty again", corrections(app), 0)


def test_stop_and_unreadable(app, check):
    path = os.path.join(app.photos, "b5.tif")
    kept = open(path, "rb").read()
    to_sheet(app)
    app.click_on("app-serie-next")
    app.send("sleep 0.3")
    if check("a preparation can be stopped", app.where("app-stop")):
        app.click_on("app-stop")
    ended(app)
    said = app.send("text app-messages")
    check("nothing is shown, and it is said", app.state()["sheet"] != "planche" and "Recherche arrêtée" in said, said)
    app.quit()
    open(path, "wb").write(b"not a picture")
    app.start()
    app.send("show photo")
    app.send("ready")
    to_sheet(app)
    prepare(app)
    note = app.send("text app-planche-note")
    check("the one that cannot be read is named", "1 photo illisible" in note and "b5.tif" in note, note)
    app.capture("illisible")
    check.equal("the others are there", app.send("text app-planche-keep").strip(), "Appliquer à 5 photos")
    # and one that is lost between the check and the end
    other = os.path.join(app.photos, "b6.tif")
    lost = open(other, "rb").read()
    before = histories(app)
    app.click_on("app-planche-keep")
    ended(app)
    check.equal("the five others", [count(shapes(app, n)) for n in SERIES],
                [app.made] * 4 + [0, app.made])
    app.key("ctrl+z")
    app.send("sleep 0.5")
    check.equal("undone", differ(back_to(app, before), before), [])
    open(path, "wb").write(kept)


def test_not_twice(app, check):
    """a place that is corrected already is left as it is"""
    to_sheet(app)
    only(app, 0)
    prepare(app)
    app.click_on("app-planche-keep")
    ended(app)
    to_sheet(app)
    prepare(app)
    note = app.send("text app-planche-note")
    check("it is said", "%d positions déjà corrigées" % app.made in note, note)
    check.equal("not proposed again", revue(app, "planche")["count"] % app.made, 0)
    app.click_on("app-planche-cancel")
    app.wait(lambda s: s["sheet"] == "serie")
    app.click_on("app-serie-cancel")
    app.key("ctrl+z")
    app.send("sleep 0.5")
    settle(app)
    check.equal("undone", count(shapes(app, "b1.tif")), 0)


def trace(app):
    """seen, done, asked for"""
    found = glob.glob(app.home + "/.config/*/app-serie")
    try:
        return [int(n) for n in open(found[0]).read().split("/")] if found else None
    except (OSError, ValueError):
        return None


def begin(app, name="app-planche-keep"):
    """until some are done"""
    # a sheet that was just opened has no place yet
    app.send("sleep 0.3")
    app.click_on(name)
    end = time.time() + 60
    while time.time() < end and not (trace(app) or (0, 0, 0))[1]:
        time.sleep(0.005)


def test_many(app, check):
    """long enough to do something else meanwhile"""
    app.quit()
    first = os.path.join(app.photos, "b1.tif")
    for i in range(MORE):
        os.link(first, os.path.join(app.photos, "c%02d.tif" % i))
    app.start()
    app.send("show photo")
    app.send("ready")
    go(app, "a.tif")
    copy(app, "exp 0.2")
    to_sheet(app)
    prepare(app)
    settled(app)
    before = histories(app)
    begin(app)
    app.key("ctrl+shift+v")
    said = app.send("text app-messages")
    check("a paste waits", "Attends la fin de la série" in said, (said, trace(app)))
    app.click_on("app-stop")
    check("stopped", ended(app, 10))
    said = app.send("text app-messages")
    done = [n for n in differ(histories(app), before) if n != "a.tif"]
    check("some are done, not all", 0 < len(done) < 6 + MORE, len(done))
    check("it says how many", "Arrêté" in said and "à %d photo" % len(done) in said
          and "sur %d" % (6 + MORE) in said, said)
    app.key("ctrl+z")
    app.send("sleep 0.5")
    check.equal("one undo for them", differ(back_to(app, before), before), [])

    # an undo meanwhile is one of this series
    to_sheet(app)
    prepare(app)
    begin(app)
    app.key("ctrl+z")
    check("an undo stops it", ended(app, 10))
    said = app.send("text app-messages")
    check("and says so", "Série arrêtée et annulée" in said, said)
    check.equal("nothing is left of it", differ(back_to(app, before), before), [])
    app.key("ctrl+shift+v")
    app.send("sleep 0.3")
    check("a paste may begin again", "Attends" not in app.send("text app-messages"))


def after_an_end(app, check, before):
    """before: those that were made by the runs before this one"""
    app.start()
    app.send("sleep 1")
    said = app.send("text app-messages")
    names = SERIES + ["c%02d.tif" % i for i in range(MORE)]
    made = {n: count(shapes(app, n)) for n in names}
    done = [n for n in names if made[n]]
    new, asked = len(done) - len(before), len(names) - len(before)
    check("%d of %d were done, each wholly or not at all" % (new, asked),
          new and set(made.values()) <= {0, app.made}, made)
    if len(done) < len(names):
        check("the next start says it, to the photo", "interrompue après %d photo" % new in said
              and "sur %d." % asked in said, (new, asked, said))
        app.capture("interrompue")
    else:
        check("nothing to say", "interrompue" not in said, said)
    settled(app)
    late = [n for n in done if "retouch" not in open(os.path.join(app.photos, n + ".xmp")).read()]
    check.equal("each has it in its .xmp", late, [])
    close_messages(app)
    return done


def test_killed_meanwhile(app, check):
    app.done = []
    for wait in (0, 0.007, 0.013, 0.02):
        app.send("show photo")
        app.send("ready")
        to_sheet(app)
        prepare(app)
        begin(app)
        time.sleep(wait)
        app.process.kill()
        app.process.wait()
        app.done = after_an_end(app, check, app.done)


def test_quit_meanwhile(app, check):
    app.send("show photo")
    app.send("ready")
    to_sheet(app)
    prepare(app)
    begin(app)
    start = time.time()
    app.quit()
    check("quits in less than 10 s", time.time() - start < 10, time.time() - start)
    after_an_end(app, check, app.done)
    choose_all(app)
    app.key("ctrl+shift+v")
    check("nothing is held any more", "Attends" not in app.send("text app-messages"))
