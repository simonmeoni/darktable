"""Chercher les défauts, below the brush: a dusty scan is cleaned without
placing a single circle by hand, in one undo step, and nothing changes before
the person asks for it."""

import json
import os
import random
import re
import subprocess
import time

APP = dict(pictures=3, raw=False)
WIDTH, HEIGHT = 2400, 1600


def _spots(count, seed=3):
    """x, y, radius, light: far enough from each other to be counted"""
    pick, spots = random.Random(seed), []
    while len(spots) < count:
        x, y = pick.randrange(40, WIDTH - 40), pick.randrange(40, HEIGHT - 40)
        if all((x - a) ** 2 + (y - b) ** 2 > 40 ** 2 for a, b, _, _ in spots):
            spots.append((x, y, pick.choice((3, 4, 5, 7)), pick.random() < 0.7))
    return spots


SPOTS = _spots(60)


def scan(path, spots):
    draw = ["-stroke", "none"]
    for x, y, r, light in spots:
        draw += ["-fill", "rgb(245,245,240)" if light else "rgb(5,6,5)",
                 "-draw", "circle %d,%d %d,%d" % (x, y, x + r, y)]
    subprocess.run(["convert", "-size", "%dx%d" % (WIDTH, HEIGHT), "-seed", "5",
                    "gradient:rgb(90,110,130)-rgb(150,130,100)", "-attenuate", "0.12",
                    "+noise", "Gaussian", *draw, "-blur", "0x0.7", "-type", "TrueColor", "-depth", "16",
                    "-compress", "none", path], check=True)


def revue(app, what="state"):
    return json.loads(app.send("revue " + what))


def idle(app, timeout=120):
    """until nothing is computed"""
    end = time.time() + timeout
    while time.time() < end:
        s = revue(app)
        if not s["busy"] and not s["waiting"]:
            return s
        time.sleep(0.1)
    return revue(app)


def settle(app):
    app.send("sleep 0.2")
    app.send("ready")
    app.send("sleep 0.1")


def corrections(app):
    return app.state()["tools"]["retouche"]["count"]


def text(app, name):
    return app.send("text " + name)


def open_section(app):
    app.key("t")
    app.send("sleep 0.4")
    if not app.where("app-revue-search"):
        x, y, w, h = app.where("app-revue")
        app.click(x + 60, y + 14)
        app.send("sleep 0.5")


def bottom(app):
    """the panel is higher than the window: down to its end"""
    x, y, w, h = app.where("app-revue")
    app.xdotool("mousemove", x + w // 2, app.size()[1] // 2, "click", "--repeat", 30, 5)
    app.send("sleep 0.4")


def xmp(app, name):
    path = os.path.join(app.photos, name + ".xmp")
    return open(path).read() if os.path.exists(path) else ""


def test_open(app, check):
    app.quit()
    scan(os.path.join(app.photos, "0_scan.tif"), SPOTS)
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    app.send("sleep 0.5")
    check("the section is there, folded", app.where("app-revue") and not app.where("app-revue-search"))
    last = app.where("app-retouche-tiles")
    check("below the brush", app.where("app-revue")[1] > last[1] + last[3])
    app.capture("plie")
    app.key("t")
    open_section(app)
    check("open", app.where("app-revue-search"))
    check("nothing is searched by itself", not revue(app)["busy"] and not revue(app)["found"])
    check.equal("a TIFF: a scan", revue(app)["kind"], 0)
    app.capture("ouvert")


def test_search(app, check):
    app.click_on("app-revue-search")
    check("at work", revue(app)["busy"])
    app.capture("recherche")
    s = idle(app)
    check("found", s["found"], s)
    check("as many as there are", len(SPOTS) - 2 <= s["shown"] <= len(SPOTS) + 3, s)
    listed = revue(app, "list 400")
    missed = [q for q in SPOTS if not any(abs(u * WIDTH - q[0]) < 3 and abs(v * HEIGHT - q[1]) < 3
                                          for _, u, v, _, _, _ in listed)]
    check("where they are", len(missed) <= 2, missed)
    wrong = [q for q in SPOTS for _, u, v, _, light, _ in listed
             if abs(u * WIDTH - q[0]) < 3 and abs(v * HEIGHT - q[1]) < 3 and bool(light) != q[3]]
    check("light and dark as seen", not wrong, wrong)
    check.equal("no correction yet", corrections(app), 0)
    check("nothing in the sidecar", "retouch" not in xmp(app, "0_scan.tif"))
    app.capture("trouve")


def test_filters(app, check):
    before = revue(app)["shown"]
    dark = sum(not q[3] for q in SPOTS)
    x, y, w, h = app.where("app-revue-lights")
    app.click(x + w // 2, y + h // 2)
    check("the dark ones only", abs(revue(app)["shown"] - dark) <= 2, (revue(app)["shown"], dark))
    app.click(x + w * 5 // 6, y + h // 2)
    check.equal("both again", revue(app)["shown"], before)
    app.click_on("app-revue-spots")
    check("without the spots", revue(app)["shown"] < 5)
    app.click_on("app-revue-spots")
    x, y, w, h = app.where("app-revue-sensitivity")
    start = time.time()
    app.click(x + w - 14, y + h - 10)
    many = revue(app)
    check("more with the slider, at once", many["shown"] >= before and time.time() - start < 1.0, many)
    app.click(x + 12, y + h - 10)
    check("less", revue(app)["shown"] <= before)
    app.xdotool("mousemove", x + w // 2, y + h - 10, "click", "--repeat", 2, "--delay", 60, 1)
    app.send("sleep 0.3")
    check.equal("as before", revue(app)["shown"], before)
    check.equal("the photo did not change", corrections(app), 0)


def test_refuse_one(app, check):
    s = revue(app)
    zx, zy, _, _ = app.state()["zones"]["photo"]
    index, u, v, _, _, _ = revue(app, "list 1")[0]
    vx, vy, _ = eval(app.send("retouche view %r %r" % (u, v)))
    app.click(round(zx + vx), round(zy + vy))
    check.equal("refused", revue(app)["refused"], 1)
    check.equal("no correction made by that click", corrections(app), 0)
    app.capture("refusee")
    app.click(round(zx + vx), round(zy + vy))
    check.equal("taken back", revue(app)["refused"], 0)
    app.click(round(zx + vx), round(zy + vy))
    app.refused = index
    check.equal("and refused", (revue(app)["shown"], revue(app)["refused"]), (s["shown"], 1))


def test_correct_all_in_one_step(app, check):
    shown = revue(app)["shown"]
    bottom(app)
    app.capture("bas")
    app.click_on("app-revue-correct")
    idle(app)
    settle(app)
    check.equal("all but the refused one", corrections(app), shown - 1)
    s = revue(app)
    check.equal("which is still proposed", (s["shown"], s["refused"], s["done"]), (1, 1, shown - 1))
    app.capture("corrige")
    made = app.state()["tools"]["retouche"]["corrections"]
    check("each with its source", all(c["auto"] for c in made))
    app.key("ctrl+z")
    settle(app)
    check.equal("one undo step", corrections(app), 0)
    check.equal("proposed again", revue(app)["shown"], shown)
    app.key("ctrl+shift+z")
    settle(app)
    check.equal("redone", corrections(app), shown - 1)
    check.equal("not proposed twice", revue(app)["shown"], 1)


def test_the_dust_is_gone(app, check):
    app.key("h")
    settle(app)
    app.key("z")
    settle(app)
    left = 0
    for c in app.state()["tools"]["retouche"]["corrections"][:12]:
        u, v = c["points"][:2]
        source = c["source"]
        for x, y, r, _ in SPOTS:
            if ((source[0] * WIDTH - x) ** 2 + (source[1] * HEIGHT - y) ** 2) ** 0.5 < r + 1:
                left += 1
    check.equal("no source on a dust", left, 0)
    app.key("z")
    app.key("h")
    settle(app)


def test_the_photo_moves_meanwhile(app, check):
    """a source found before a change would be for another photo"""
    app.key("ctrl+z")
    settle(app)
    bottom(app)
    app.click_on("app-revue-correct")
    # a correction by hand while the sources are looked for
    app.send("retouche add 1")
    idle(app)
    settle(app)
    made = app.state()["tools"]["retouche"]["corrections"]
    check("both are there", corrections(app) > 40, corrections(app))
    hand = [c for c in made if abs(c["points"][0] - 0.5) < 1e-3 and abs(c["points"][1] - 0.5) < 1e-3]
    if check.equal("the one by hand", len(hand), 1):
        u, v = hand[0]["points"]
        near = [c for c in made if c is not hand[0]
                and ((c["source"][0] - u) * WIDTH) ** 2 + ((c["source"][1] - v) * HEIGHT) ** 2
                < ((c["values"][0] + hand[0]["values"][0]) * HEIGHT) ** 2]
        check("no source on it", not near, near)
    app.key("ctrl+z")
    app.key("ctrl+z")
    settle(app)
    check.equal("nothing left", corrections(app), 0)


def test_stop(app, check):
    app.send("revue forget")
    # the panel is shorter, the button is elsewhere
    app.send("sleep 0.4")
    app.click_on("app-revue-search")
    app.send("sleep 0.2")
    if check("at work", revue(app)["busy"]):
        start = time.time()
        app.send("revue stop")
        while revue(app)["busy"] and time.time() - start < 20:
            time.sleep(0.02)
        check("stopped in less than a second", time.time() - start < 1.0, time.time() - start)
        check("nothing found", not revue(app)["found"])


def test_another_photo_meanwhile(app, check):
    app.click_on("app-revue-search")
    app.send("sleep 0.1")
    check("at work", revue(app)["busy"])
    app.key("Right")
    settle(app)
    s = revue(app)
    check("the other photo: nothing at work, nothing found", not s["busy"] and not s["found"], s)
    app.send("sleep 1")
    check("and nothing comes later", not revue(app)["found"])
    app.key("Left")
    settle(app)


def test_quit_meanwhile(app, check):
    app.click_on("app-revue-search")
    app.send("sleep 0.1")
    start = time.time()
    app.quit()
    check("quits in less than 5 s", time.time() - start < 5.0, time.time() - start)
    app.start()
    app.send("show photo")
    app.send("ready")
