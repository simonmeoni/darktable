"""Lot 12: dust on a negative. On the film it stops the light, on the positive it
is white: what is said and what is corrected follows the screen."""

import os

import numpy as np

import negatifs
from test_lot12_negatif import _neg, _settle
from test_lot4_chercher import idle, open_section, revue, settle

APP = {"pictures": 0, "raw": False}
SIZE = (2 * (negatifs.WIDTH + 128), 2 * (negatifs.HEIGHT + 128))
# in the file: x, y, radius, on the film or a hole in its emulsion
SPOTS = [(300 + 130 * (i % 11), 250 + 75 * (i // 11) + 9 * (i % 5), 3 + i % 4, i % 4 != 3)
         for i in range(44)] + [(420 + 150 * i, 1220, 5, i % 2 == 0) for i in range(8)]


def _scan(path):
    scan = negatifs.negative(negatifs.scene())[0].repeat(2, 0).repeat(2, 1)
    scan = (scan + np.roll(scan, 1, 0) + np.roll(scan, 1, 1) + np.roll(scan, (1, 1), (0, 1))) / 4
    y, x = np.mgrid[0:scan.shape[0], 0:scan.shape[1]]
    for cx, cy, r, dust in SPOTS:
        soft = np.clip(r + 0.5 - np.hypot(x - cx, y - cy), 0, 1)[..., None]
        value = 0.004 if dust else np.array([0.70, 0.36, 0.19]) * 0.98
        scan = scan * (1 - soft) + value * soft
    negatifs.save(path, negatifs.srgb(scan))


def _count(app):
    return app.state()["tools"]["retouche"]["count"]


def _at(app, x, y):
    zx, zy, _, _ = app.state()["zones"]["photo"]
    vx, vy, _ = eval(app.send("retouche view %r %r" % (x / SIZE[0], y / SIZE[1])))
    return round(zx + vx), round(zy + vy)


def _gap(app, spot, picture):
    """how much the middle of a spot differs from what is around, and which way"""
    pixels, x0, y0, width = picture
    x, y = _at(app, spot[0], spot[1])
    near = lambda a, b: sum(pixels[(y + b - y0) * width + x + a - x0]) / 3
    around = sorted(near(a, b) for a, b in ((-7, 0), (7, 0), (0, -7), (0, 7), (5, 5), (-5, -5)))
    return near(0, 0) - (around[2] + around[3]) / 2


def _picture(app, name):
    app.send("ready")
    app.move(app.size()[0] // 2, 3)
    app.send("sleep 0.3")
    x, y, width, height = [int(v) for v in app.state()["shown"]]
    return app.pixels(name, x, y, width, height), x, y, width


def _wrong_side(app, on):
    """the spots found whose side is not that of the screen, and how many"""
    listed = revue(app, "list 400")
    wrong, found = [], 0
    for x, y, r, dust in SPOTS:
        for _, u, v, _, light, _ in listed:
            if abs(u * SIZE[0] - x) < 4 and abs(v * SIZE[1] - y) < 4:
                found += 1
                # dust is white on a positive, a hole is black there
                if bool(light) != (dust == on):
                    wrong.append((x, y))
    return wrong, found


def _tool(app, name):
    app.send("tool " + name)
    app.send("sleep 0.3")
    app.send("ready")


def _search(app):
    open_section(app)
    app.click_on("app-revue-search")
    idle(app)
    # these are rounder than any dust: the search is less sure of them
    x, y, w, h = app.where("app-revue-sensitivity")
    app.click(x + w - 14, y + h - 10)
    return idle(app)


def _all_gone(app, name):
    picture = _picture(app, name)
    return [(s, round(_gap(app, s, picture))) for s in SPOTS if abs(_gap(app, s, picture)) > 22]


def test_by_hand(app, check):
    app.quit()
    _scan(os.path.join(app.photos, "0_film.tif"))
    app.start()
    app.send("show photo")
    _tool(app, "reglages")
    _neg(app)
    app.send("negatif-convertir")
    check("converted", _settle(app, lambda n: n["converted"])["converted"])
    _tool(app, "retouche")
    some = SPOTS[2:8] + SPOTS[44:46]
    before = _picture(app, "main-avant")
    gaps = [_gap(app, s, before) for s in some]
    check("dust is white, a hole is black", all((g > 0) == s[3] for g, s in zip(gaps, some)), gaps)
    for s in some:
        app.click(*_at(app, *s[:2]))
        settle(app)
        app.key("Escape")
    check.equal("as many corrections as clicks", _count(app), len(some))
    left = [round(_gap(app, s, picture)) for picture in [_picture(app, "main")] for s in some]
    check("all gone", all(abs(g) < 15 for g in left), left)
    _tool(app, "reglages")
    app.click_on("app-negatif-revenir")
    left = [round(_gap(app, s, picture)) for picture in [_picture(app, "main-negatif")] for s in some]
    check("on the negative too", all(abs(g) < 15 for g in left), left)
    _tool(app, "retouche")
    ids = [str(c["id"]) for c in app.state()["tools"]["retouche"]["corrections"]]
    app.send("retouche remove " + " ".join(ids))
    settle(app)
    check.equal("none", _count(app), 0)


def test_search_before(app, check):
    s = _search(app)
    wrong, found = _wrong_side(app, False)
    check("found on the negative", s["found"] and found > 0.8 * len(SPOTS), (found, s))
    check("dark dust, light holes", not wrong, wrong)
    _tool(app, "reglages")
    app.send("negatif-convertir")
    check("converted", _settle(app, lambda n: n["converted"])["converted"])
    _tool(app, "retouche")
    idle(app)
    s = revue(app)
    wrong, found = _wrong_side(app, True)
    check("what was found follows the conversion", found and not wrong, (len(wrong), found))
    app.capture("apres-conversion")


def test_search_after(app, check):
    app.click_on("app-revue-search")
    s = idle(app)
    wrong, found = _wrong_side(app, True)
    check("found on the positive", found > 0.8 * len(SPOTS), (found, s))
    check("light dust, dark holes", not wrong, wrong)
    x, y, w, h = app.where("app-revue")
    app.xdotool("mousemove", x + w // 2, app.size()[1] // 2, "click", "--repeat", 30, 5)
    app.send("sleep 0.4")
    app.click_on("app-revue-correct")
    idle(app)
    settle(app)
    check("corrected", _count(app) > 0.8 * len(SPOTS), _count(app))
    left = _all_gone(app, "corrige")
    check("nothing is left on the positive", len(left) <= 0.2 * len(SPOTS), left)


def test_back_to_the_negative(app, check):
    count = _count(app)
    _tool(app, "reglages")
    app.click_on("app-negatif-revenir")
    app.send("ready")
    check("the corrections stay", _count(app) == count and not _neg(app)["converted"])
    left = _all_gone(app, "revenu")
    check("and are right there", len(left) <= 0.2 * len(SPOTS), left)
    app.key("ctrl+z")
    app.send("ready")
    check("converted again", _neg(app)["converted"])
