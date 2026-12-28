"""The review by keyboard and the contact sheet: each proposal is accepted or
refused one by one, or all are seen side by side before any is made."""

import json
import os

from test_lot4_chercher import (HEIGHT, SPOTS, WIDTH, bottom, corrections, idle, open_section, revue,
                                scan, settle)

APP = dict(pictures=2, raw=False)


def _chosen(app):
    return app.state()["tools"]["retouche"]["chosen"]


def _middle(app):
    """what of the photo is in the middle of the view, in pixels of the file"""
    x, y, w, h = app.state()["zones"]["photo"]
    u, v, _ = eval(app.send("retouche photo %d %d" % (w // 2, h // 2)))
    return u * WIDTH, v * HEIGHT


def test_open(app, check):
    app.quit()
    scan(os.path.join(app.photos, "0_scan.tif"), SPOTS)
    app.start()
    app.send("show photo")
    app.send("ready")
    app.scan = app.state()["photo"]
    open_section(app)
    app.key("n")
    check("nothing to review yet", not revue(app)["reviewing"])
    app.click_on("app-revue-search")
    check("found", idle(app)["shown"] > 55, revue(app))


def test_review(app, check):
    total = revue(app)["shown"]
    before = _middle(app)
    app.key("n")
    settle(app)
    s = revue(app)
    check.equal("the first one", (s["reviewing"], s["at"], s["count"]), (1, 0, total))
    check("close", app.state()["detail"])
    x, y = _middle(app)
    near = [q for q in SPOTS if abs(q[0] - x) < 6 and abs(q[1] - y) < 6]
    edge = min(x, WIDTH - x, y, HEIGHT - y) < 450
    check("in the middle, or as near as the edge allows", near or edge, (x, y))
    app.capture("revue")
    app.key("Return")
    idle(app)
    settle(app)
    check.equal("Enter: corrected, and the next one", (corrections(app), revue(app)["at"]), (1, 1))
    app.key("BackSpace")
    check.equal("Backspace: refused, and the next one",
                (corrections(app), revue(app)["refused"], revue(app)["at"]), (1, 1, 2))
    app.key("n")
    check.equal("N: only the next one", (corrections(app), revue(app)["at"]), (1, 3))
    app.key("Return", "Return", "Return")
    idle(app)
    settle(app)
    check.equal("three quick ones, none is lost", (corrections(app), revue(app)["at"]), (4, 6))


def test_back_to_a_corrected_one(app, check):
    app.key("shift+n")
    settle(app)
    check.equal("the one before", revue(app)["at"], 5)
    chosen = _chosen(app)
    check("its correction is chosen", chosen > 0, chosen)
    made = [c for c in app.state()["tools"]["retouche"]["corrections"] if c["id"] == chosen][0]
    app.move(*[v + 60 for v in (app.size()[0] // 2, app.size()[1] // 2)])
    app.xdotool("keydown", "v")
    settle(app)
    app.capture("sans")
    app.xdotool("keyup", "v")
    settle(app)
    app.key("slash")
    settle(app)
    other = [c for c in app.state()["tools"]["retouche"]["corrections"] if c["id"] == chosen][0]
    check("/: another source", other["source"] != made["source"], other)
    app.key("BackSpace")
    settle(app)
    check.equal("Backspace: taken away and refused", (corrections(app), revue(app)["refused"]), (3, 2))
    app.key("ctrl+z")
    settle(app)
    check.equal("and that is undone", corrections(app), 4)


def test_end(app, check):
    app.key("Escape")
    settle(app)
    check("Escape: over", not revue(app)["reviewing"])
    check("the whole photo again", not app.state()["detail"])
    left = revue(app)["shown"]
    app.key("n")
    for _ in range(left):
        app.key("n")
    settle(app)
    check("the end by itself", not revue(app)["reviewing"], revue(app))
    check("the whole photo again", not app.state()["detail"])
    app.capture("fin")


def _sheet(app):
    return json.loads(app.send("revue planche"))


def test_planche(app, check):
    shown, refused, made = revue(app)["shown"], revue(app)["refused"], corrections(app)
    bottom(app)
    app.click_on("app-revue-planche")
    idle(app)
    settle(app)
    check.equal("the sheet", app.state()["sheet"], "planche")
    s = _sheet(app)
    check.equal("all of them, the refused ones too", (s["count"], s["refused"]), (shown, refused))
    check.equal("nothing made yet", corrections(app), made)
    app.capture("planche")
    x, y, w, h = app.where("app-planche-area")
    app.click(x + 40, y + 40)
    app.xdotool("keydown", "shift")
    app.click(x + 190 * (s["columns"] - 1) + 40, y + 40)
    app.xdotool("keyup", "shift")
    after = _sheet(app)["refused"]
    check("a range", refused + s["columns"] - 2 <= after <= refused + s["columns"], (refused, after, s))
    app.capture("planche-plage")
    app.click_on("app-planche-cancel")
    check.equal("canceled: as before", (corrections(app), revue(app)["refused"]), (made, refused))
    app.click_on("app-revue-planche")
    idle(app)
    settle(app)
    app.click_on("app-planche-keep")
    settle(app)
    check.equal("those kept are made", corrections(app), made + shown - refused)
    app.capture("gardees")
    app.key("ctrl+z")
    settle(app)
    check.equal("in one step", corrections(app), made)


def _open(app, number):
    app.send("revue open %d" % number)
    app.wait(lambda s: s["photo"] == number)
    settle(app)


def _search(app):
    """the scan again, with nothing refused"""
    _open(app, app.scan)
    if not app.where("app-revue"):
        open_section(app)
    x, y, w, h = app.where("app-revue")
    app.xdotool("mousemove", x + w // 2, app.size()[1] // 2, "click", "--repeat", 30, 4)
    app.send("sleep 0.4")
    app.click_on("app-revue-search")
    idle(app)
    settle(app)


def _said(app):
    app.send("sleep 0.2")
    return app.send("text app-message").strip()


def _over(app):
    """to the end of the review, and what it says"""
    s = revue(app)
    app.key(*["n"] * (s["count"] - s["at"] - 1))
    app.send("ready")
    app.key("n")
    return _said(app)


def test_what_the_end_says(app, check):
    _open(app, 2)
    _search(app)
    app.key("n")
    check.equal("nothing", _over(app), "Revue terminée : 0 corrigée, 0 refusée")
    app.key("n", "BackSpace")
    check.equal("one", _over(app), "Revue terminée : 0 corrigée, 1 refusée")
    app.key("n", "n", "Return")
    idle(app)
    check.equal("the other one", _over(app), "Revue terminée : 1 corrigée, 0 refusée")
    app.key("n", "n", "n", "Return", "Return", "BackSpace", "BackSpace")
    idle(app)
    check.equal("two of each", _over(app), "Revue terminée : 2 corrigées, 2 refusées")


def test_a_change_of_mind(app, check):
    _open(app, 2)
    _search(app)
    app.key("n", "BackSpace", "shift+n", "Return")
    idle(app)
    check.equal("refused, then corrected", _over(app), "Revue terminée : 1 corrigée, 0 refusée")
    app.key("n", "n", "Return")
    idle(app)
    app.key("shift+n", "BackSpace")
    check.equal("corrected, then refused", _over(app), "Revue terminée : 0 corrigée, 1 refusée")


def test_an_arrow_ends_it(app, check):
    app.key("n", "n", "n", "n", "Return")
    idle(app)
    settle(app)
    check("close", app.state()["detail"])
    made = corrections(app)
    app.key("Right")
    check.equal("it says so", _said(app), "Revue terminée : 1 corrigée, 0 refusée")
    state = app.wait(lambda s: s["photo"] != app.scan)
    settle(app)
    check.equal("the next photo is whole", (state["photo"] != app.scan, app.state()["detail"], revue(app)["reviewing"]),
                (True, False, 0))
    app.key("Left")
    app.wait(lambda s: s["photo"] == app.scan)
    settle(app)
    check("and this one too", not app.state()["detail"])
    check.equal("with its correction", corrections(app), made)


def test_another_photo_under_the_sheet(app, check):
    _search(app)
    bottom(app)
    app.click_on("app-revue-planche")
    idle(app)
    settle(app)
    check.equal("the sheet", app.state()["sheet"], "planche")
    app.send("revue open 2")
    state = app.wait(lambda s: s["photo"] == 2)
    settle(app)
    app.capture("planche-quittee")
    check.equal("it is closed with its photo", (state["photo"], app.state()["sheet"]), (2, ""))
    check.equal("nothing is left of it", _sheet(app)["count"], 0)


def test_each_photo_keeps_its_own(app, check):
    _search(app)
    app.key("n", "BackSpace", "BackSpace", "Return")
    idle(app)
    _over(app)
    numbers = ("found", "all", "shown", "refused", "done", "kind")
    before = {k: revue(app)[k] for k in numbers}
    check.equal("two refused", before["refused"], 2)
    _open(app, 2)
    check.equal("the other photo has none", revue(app)["found"], 0)
    _open(app, app.scan)
    check.equal("the first has its own", {k: revue(app)[k] for k in numbers}, before)
    app.key("n", "Return")
    idle(app)
    check.equal("they can be corrected", revue(app)["done"], before["done"] + 1)
    app.send("ready")
    app.key("Escape")
    left = {k: revue(app)[k] for k in numbers}
    app.send("show grid")
    app.send("sleep 0.5")
    app.send("show photo")
    settle(app)
    check.equal("the grid does not forget them", {k: revue(app)[k] for k in numbers}, left)
    check("one is still refused", left["refused"] >= 1, left)
