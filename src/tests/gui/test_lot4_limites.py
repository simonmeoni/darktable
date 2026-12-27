"""lot 4, the ends of the search: nothing to find, thousands of dusts, a photo that
is turned and cropped, a raw. The window must answer all the while."""

import importlib.util
import os
import random
import re
import struct
import threading
import time

import app as gui


def _load(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(gui.HERE, "test_%s.py" % name))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


_serie = _load("lot4_serie")
_chercher = _serie._chercher
revue, settle, open_section, bottom, corrections = (
    _chercher.revue, _chercher.settle, _chercher.open_section, _chercher.bottom, _chercher.corrections)

APP = dict(pictures=0, raw=True)
WIDTH, HEIGHT = 3000, 2000
SMALL = (1800, 1200)
MANY = 1400
OTHER = [(150 + 170 * (i % 9), 140 + 230 * (i // 9), 5, i % 4 > 0) for i in range(36)]


def dusty(path, size, spots):
    kept = _chercher.WIDTH, _chercher.HEIGHT
    _chercher.WIDTH, _chercher.HEIGHT = size
    try:
        _chercher.scan(path, spots)
    finally:
        _chercher.WIDTH, _chercher.HEIGHT = kept


def negative(path):
    """a sidecar that develops it as a color negative, after the retouch"""
    _serie.turned(path)
    text = open(path + ".xmp").read()
    params = struct.pack("<i18f", 1, *[1.0] * 12, 2.046, -0.05, 0.0755, 4.0, 0.75, 0.9245).hex()
    items = [t for t in re.findall(r"<rdf:li\s[^>]*/>", text) if 'darktable:operation="' in t]
    crop = next(t for t in items if 'darktable:operation="crop"' in t)
    flip = next(t for t in items if 'darktable:operation="flip"' in t)
    item = crop.replace('operation="crop"', 'operation="negadoctor"')
    item = re.sub(r'modversion="\d+"', 'modversion="2"', item)
    item = re.sub(r'(darktable:params)="[^"]*"', r'\1="%s"' % params, item)
    item = re.sub(r'num="\d+"', 'num="0"', item, count=1)
    text = text.replace(crop, item).replace(flip, "")
    text = re.sub(r'history_end="\d+"', 'history_end="1"', text)
    open(path + ".xmp", "w").write(text)


def many():
    pick = random.Random(8)
    cells = [(x, y) for x in range(60) for y in range(40)]
    pick.shuffle(cells)
    return [(50 * x + pick.randrange(14, 36), 50 * y + pick.randrange(14, 36), pick.choice((3, 4)),
             pick.random() < 0.8) for x, y in cells[:MANY]]


def watched(app, timeout=300):
    """until nothing is computed, and the longest time the window took to answer"""
    longest, start = 0, time.time()
    while time.time() - start < timeout:
        asked = time.time()
        s = revue(app)
        longest = max(longest, time.time() - asked)
        if not s["busy"] and not s["waiting"]:
            break
        time.sleep(0.02)
    return s, longest * 1e3, time.time() - start


def to(app, name):
    app.send("revue open %d" % _serie.number(app, name))
    app.wait(lambda s: s["photo"] == _serie.number(app, name))
    settle(app)
    open_section(app)


def test_nothing(app, check):
    app.quit()
    import subprocess
    subprocess.run(["convert", "-size", "1200x800", "gradient:rgb(90,110,130)-rgb(150,130,100)", "-type",
                    "TrueColor", "-depth", "8", os.path.join(app.photos, "b_clean.tif")], check=True)
    app.dust = many()
    dusty(os.path.join(app.photos, "c_dusty.tif"), (WIDTH, HEIGHT), app.dust)
    turned = os.path.join(app.photos, "d_turned.tif")
    dusty(turned, SMALL, OTHER)
    _serie.turned(turned)
    film = os.path.join(app.photos, "e_film.tif")
    dusty(film, SMALL, OTHER)
    negative(film)
    app.start()
    app.send("show photo")
    app.send("ready")
    to(app, "a_raw.cr2")
    check.equal("a raw: the sensor", revue(app)["kind"], 1)
    app.click_on("app-revue-search")
    s, longest, took = watched(app)
    print("  a raw searched in %.1f s, the slowest answer of the window %.0f ms" % (took, longest))
    check("the window answers", longest < 200, longest)
    check("the raw is searched", s["found"], s)
    to(app, "b_clean.tif")
    check.equal("a TIFF: a scan", revue(app)["kind"], 0)
    app.click_on("app-revue-search")
    s, longest, took = watched(app)
    check("nothing is found", s["found"] and not s["shown"], s)
    said = app.send("text app-revue-summary")
    check("it says so, and what to do", "Rien trouvé" in said, said)
    app.capture("rien")
    check("nothing can be corrected", corrections(app) == 0)


def test_turned(app, check):
    to(app, "d_turned.tif")
    app.click_on("app-revue-search")
    s, _, _ = watched(app)
    listed = revue(app, "list 100")
    found = [q for q in OTHER if any(abs(u * SMALL[0] - q[0]) < 3 and abs(v * SMALL[1] - q[1]) < 3
                                     for _, u, v, _, _, _ in listed)]
    check("found at their places of the original, out of the frame too", len(found) >= len(OTHER) - 1,
          (len(found), s))
    app.capture("tournee")
    bottom(app)
    app.click_on("app-revue-correct")
    watched(app)
    settle(app)
    made = app.state()["tools"]["retouche"]["corrections"]
    check.equal("corrected", len(made), s["shown"])
    near = [q for q in OTHER if any(abs(c["points"][0] * SMALL[0] - q[0]) < 3
                                    and abs(c["points"][1] * SMALL[1] - q[1]) < 3 for c in made)]
    check.equal("at the same places", len(near), len(found))
    app.capture("tournee-corrigee")
    app.send("sleep 1")
    original = os.environ.get("DARKTABLE_580")
    if original:
        ours = _serie.developed(app, "d_turned.tif")
        check("darktable 5.8.0 gives the same export",
              _serie.developed(app, "d_turned.tif", original) == ours)


def test_negative(app, check):
    """light and dark as they are seen, not as they are in the file"""
    to(app, "e_film.tif")
    app.click_on("app-revue-search")
    watched(app)
    listed = revue(app, "list 100")
    seen = {}
    for x, y, _, light in OTHER:
        for one in listed:
            if abs(one[1] * SMALL[0] - x) < 3 and abs(one[2] * SMALL[1] - y) < 3:
                seen[(x, y)] = (bool(one[4]), bool(light))
    check("found", len(seen) >= len(OTHER) - 1, len(seen))
    check("what is light in the file is said dark, and the reverse",
          all(shown != light for shown, light in seen.values()), seen)
    app.capture("negatif")


def test_thousands(app, check):
    to(app, "c_dusty.tif")
    app.click_on("app-revue-search")
    s, longest, took = watched(app)
    print("  %d found in %.1f s, the slowest answer of the window %.0f ms" % (s["shown"], took, longest))
    check("the window answers during the search", longest < 200, longest)
    check("most of them", s["shown"] > 0.85 * MANY, s)
    bottom(app)
    said = app.send("text app-revue-passes")
    check("the passes are told before", "%d taches, %d passes" % (s["shown"], (s["shown"] + 299) // 300) in said, said)
    app.capture("milliers")
    x, y, w, h = app.where("app-revue-sensitivity")
    slowest, moves = 0, 0
    for i in range(12):
        was = revue(app)["shown"]
        app.xdotool("mousemove", x + w // 2 - 80 + 40 * (i % 5), y + h - 10)
        app.send("sleep 0.1")
        asked = time.time()
        # xdotool itself waits after its click
        click = threading.Thread(target=app.xdotool, args=("click", 1))
        click.start()
        while revue(app)["shown"] == was and time.time() - asked < 1:
            pass
        took = time.time() - asked
        click.join()
        # the noise has none between some steps
        if took < 1:
            slowest, moves = max(slowest, took), moves + 1
    check("the slider changes what is proposed", moves > 5, moves)
    print("  a move of the slider, with the click: %.0f ms" % (slowest * 1e3))
    check("the slider answers in less than 100 ms", slowest < 0.1, slowest)
    app.click(x + w // 2, y + h - 10)
    app.send("sleep 0.3")
    shown = revue(app)["shown"]
    bottom(app)
    app.click_on("app-revue-planche")
    watched(app)
    app.wait(lambda s: s["sheet"] == "planche")
    app.send("sleep 0.5")
    print("  the contact sheet: %d ms to draw" % revue(app, "planche")["ms"])
    check.equal("all on the contact sheet", revue(app, "planche")["count"], shown)
    app.click_on("app-planche-cancel")
    app.wait(lambda s: not s["sheet"])
    bottom(app)
    app.click_on("app-revue-correct")
    s, longest, took = watched(app)
    print("  %d corrected in %.1f s, the slowest answer of the window %.0f ms" % (shown, took, longest))
    said = app.send("text app-messages")
    settle(app)
    check("none is left out in silence", corrections(app) + revue(app)["shown"] == shown
          and corrections(app) > 0.97 * shown, (corrections(app), revue(app)["shown"], shown))
    check("the passes are told", "passes" in said, said)
    app.capture("milliers-corrigees")
    app.key("ctrl+z")
    settle(app)
    check.equal("one undo", corrections(app), 0)


def test_skin(app, check):
    """ready for the section "Peau", that asks for it"""
    to(app, "d_turned.tif")
    check.equal("it begins", app.send("revue skin"), "1")
    check.equal("one at a time", app.send("revue skin"), "0")
    end = time.time() + 60
    while app.send("revue skin?") == "-2" and time.time() < end:
        time.sleep(0.05)
    check("it answers", int(app.send("revue skin?")) >= 0, app.send("revue skin?"))
