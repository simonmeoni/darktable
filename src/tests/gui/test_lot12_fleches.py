"""Lot 12: the photo is changed while a conversion runs. It ends on the photo
that was clicked, and on no other."""

import os
import time

import negatifs
from test_lot10_coller import choose_all, pasted, versions
from test_lot12_balance import _balance, _convert, _go, _revert, _start
from test_lot12_negatif import _all, _neg, _settle

APP = {"pictures": 0, "raw": False}
SCANS = ["s%d.tif" % i for i in range(4)]


def _idle(app):
    """no scan is looked at, and nothing is written behind"""
    app.wait(lambda s: not s["tools"]["reglages"]["reglages"]["negatif"]["busy"], 30)
    app.send("sleep 0.3")
    pasted(app)
    app.send("sleep 0.3")
    app.send("ready")


def _said(app):
    return app.send("text app-messages")


def _converted(app):
    found = []
    for name in SCANS:
        _go(app, name)
        if _neg(app)["converted"]:
            found.append(name)
    return found


def test_open(app, check):
    app.quit()
    for i, name in enumerate(SCANS):
        # the last one is cropped to the picture
        kinds = {"holder": None, "rebate": 0} if i == 3 else {}
        negatifs.save(os.path.join(app.photos, name),
                      negatifs.srgb(negatifs.negative(negatifs.scene(i + 1), seed=i, **kinds)[0]))
    negatifs.save(os.path.join(app.photos, "z_positive.tif"), negatifs.srgb(negatifs.scene(2)))
    _start(app)


def test_arrows(app, check):
    app.films = {}
    for name in SCANS:
        _go(app, name)
        n = _convert(app)
        app.films[name] = (n["base"], n["slope"])
        _revert(app)
    app.send("reglages-save")
    app.send("sleep 0.5")
    rounds = [(name, wait) for wait in (0, 0.05, 0.2) for name in SCANS]
    ways = (["Right"], ["Left"], ["Right", "Left"], ["Right", "Right", "Left"], ["Left", "Right", "Left"])
    for i, (name, wait) in enumerate(rounds):
        _go(app, name)
        app.send("reglages-set tmp 7500")
        app.send("sleep 0.4")
        app.send("negatif-convertir")
        time.sleep(wait)
        for key in ways[i % len(ways)]:
            app.xdotool("key", key)
        app.send("ready")
        _idle(app)
        found = _converted(app)
        check("%s, %s s, %s: that one alone" % (name, wait, ways[i % len(ways)]), found == [name], found)
        if name not in found:
            continue
        _go(app, name)
        n = _neg(app)
        far = max(abs(a / b - 1) for p, q in zip((n["base"], n["slope"]), app.films[name]) for a, b in zip(p, q))
        check("the same film as when one waits", far < 1e-3, (n, app.films[name]))
        if name == SCANS[3]:
            check("its doubt is still there", "estimée" in n["doubt"], n["doubt"])
        _revert(app)
        check.equal("its balance too", _balance(app)[0], 7500)


def test_said_and_undone(app, check):
    _go(app, SCANS[0])
    app.send("negatif-convertir")
    app.xdotool("key", "Right")
    app.send("ready")
    _idle(app)
    said = _said(app)
    check("the end is said, with the name", "converti" in said and SCANS[0] in said, said)
    check("in French, once", said.count("converti") == 1 and "collé" not in said, said)
    app.key("ctrl+z")
    app.send("sleep 0.8")
    check.equal("one undo", _converted(app), [])


def test_two_at_once(app, check):
    _go(app, SCANS[0])
    app.send("negatif-convertir")
    app.xdotool("key", "Right")
    app.send("ready")
    app.send("negatif-convertir")
    app.xdotool("key", "Right")
    app.send("ready")
    app.send("negatif-convertir")
    _idle(app)
    app.send("sleep 1")
    check.equal("three photos asked, three converted", _converted(app), SCANS[:3])
    for name in SCANS[:3]:
        _go(app, name)
        _revert(app)
    _go(app, SCANS[0])
    app.send("negatif-convertir")
    app.send("negatif-convertir")
    said = _said(app)
    check("twice the same: said", "Attends la fin de la lecture du négatif" in said, said)
    _idle(app)
    check("and converted once", _neg(app)["converted"])


def test_paste_and_pickers(app, check):
    app.key("ctrl+shift+c")
    app.wait(lambda s: s["sheet"] == "copier", 20)
    app.key("Return")
    app.wait(lambda s: not s["sheet"])
    _go(app, SCANS[1])
    app.key("ctrl+shift+v")
    app.xdotool("key", "Right")
    app.send("ready")
    _idle(app)
    check.equal("pasted where it was asked", _converted(app), SCANS[:2])
    _go(app, SCANS[1])
    before = _neg(app)["values"]
    app.click_on("app-negatif-gris")
    x, y, side = negatifs.CARD
    app.click(*app.on_photo((x + 64 + side / 2) / 1028, (y + 64 + side / 2) / 728))
    app.xdotool("key", "Right")
    app.send("ready")
    _idle(app)
    said = _said(app)
    _go(app, SCANS[1])
    check("a gray is set, or it is said that it is not",
          _neg(app)["values"] != before or "Gris" in said, (said, before))


def test_grid(app, check):
    """to the grid while it runs"""
    _go(app, SCANS[2])
    app.send("negatif-convertir")
    app.send("show grid")
    time.sleep(2)
    app.send("sleep 0.5")
    pasted(app)
    app.send("show photo")
    app.send("tool reglages")
    check.equal("converted", _converted(app), SCANS[:3])


def test_not_negatives(app, check):
    """pasted on a photo that is not a negative: it is said"""
    app.send("show grid")
    app.send("sleep 0.5")
    choose_all(app)
    app.key("ctrl+shift+v")
    app.send("sleep 0.5")
    pasted(app)
    app.send("sleep 0.3")
    said = _said(app)
    check("one of the five", "5 photos" in said and "1 ne ressemble pas à un négatif" in said, said)
    app.send("show photo")
    app.send("tool reglages")
    _go(app, "z_positive.tif")
    app.key("ctrl+shift+v")
    _idle(app)
    said = _said(app)
    check("the open one", "ne ressemble pas à un négatif" in said, said)
    _go(app, SCANS[0])
    app.send("sleep 6")
    app.key("ctrl+shift+v")
    _idle(app)
    said = _said(app)
    check("nothing for a negative", "Réglages collés sur 1 photo" in said and "ressemble" not in said, said)
