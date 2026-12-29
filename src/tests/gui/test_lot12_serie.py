"""Lot 12: photos of a series are opened while the correction of the dust writes
them, or just before. The corrections and what the hand does are both kept."""

import os
import time

import test_lot4_serie as serie
from test_lot12_retour import _save

APP = dict(pictures=0, raw=False)
# more of them to measure how often it fails
ROUNDS = int(os.environ.get("ROUNDS", 3))
# never the same twice, or the last one would hide what was lost
EDITS = dict(exp=0.5, con=11.0, vib=12.0, sat=13.0, tex=14.0, cla=15.0, vig=16.0, net=17.0, gra=18.0, bru=19.0)
NAMES = ["c%02d.tif" % i for i in range(2 * ROUNDS)]


def test_open(app, check):
    colors = [("rgb(150,170,190)", "rgb(190,180,160)"), ("rgb(120,150,120)", "rgb(170,160,150)")]
    app.quit()
    for i, name in enumerate(["a.tif", "b.tif"]):
        serie.photo(os.path.join(app.photos, name), 20 + i, colors[i])
    for name in NAMES:
        os.link(os.path.join(app.photos, "b.tif"), os.path.join(app.photos, name))
    os.unlink(os.path.join(app.photos, "b.tif"))
    app.start()
    app.send("show photo")
    app.send("ready")
    serie.go(app, "a.tif")
    serie.open_section(app)
    x, y, w, h = app.where("app-revue-kinds")
    app.click(x + w * 3 // 4, y + h // 2)
    app.click_on("app-revue-search")
    serie.idle(app)
    serie.bottom(app)
    app.click_on("app-revue-correct")
    serie.idle(app)
    serie.settle(app)
    app.made = serie.corrections(app)
    check("corrected", app.made >= len(serie.DUST) - 1, app.made)


def _wait_for(app, done):
    end = time.time() + 60
    while time.time() < end and (serie.trace(app) or (0, 0, 0))[0] < done:
        time.sleep(0.02)


def test_opened_meanwhile(app, check):
    serie.to_sheet(app)
    serie.prepare(app)
    app.send("sleep 0.3")
    numbers = {name: serie.number(app, name) for name in NAMES}
    app.send("paste-slowly 3000")
    app.click_on("app-planche-keep")
    for i in range(ROUNDS):
        # it is the turn of the first of the two
        _wait_for(app, 2 * i)
        turn = time.time()
        name = NAMES[2 * i + (i % 4 == 3)]
        app.send("sleep 0.3")
        app.send("revue open %d" % numbers[name])
        app.wait(lambda s: s["photo"] == numbers[name] and s["title"] == name, 20)
        app.send("ready")
        # the sliders of a panel that is closed do nothing
        app.send("tool reglages")
        # around the moment it is written: once the photo view has written them
        # itself, the series sees that the photo changed
        time.sleep(max(0, turn + 2.8 + 0.04 * (i % 8) - time.time()))
        for key, value in EDITS.items():
            app.send("reglages-set %s %g" % (key, value))
    check("it ends", serie.ended(app))
    app.send("paste-slowly 0")
    _save(app)
    app.send("sleep 0.5")
    print("  ", app.send("text app-messages"))
    for again in (False, True):
        if again:
            app.quit()
            app.start()
            app.send("show photo")
            app.send("ready")
        for i, name in enumerate(NAMES):
            serie.go(app, name)
            app.send("tool reglages")
            app.send("ready")
            values = app.state()["tools"]["reglages"]["reglages"]["values"]
            opened = i % 2 == (i // 2 % 4 == 3)
            lost = [k for k, v in EDITS.items() if opened and abs(values[k] - v) > 1e-3]
            if serie.count(serie.shapes(app, name)) != app.made:
                lost.append("corrections")
            check("%s%s: nothing is lost" % (name, " after a restart" if again else ""), not lost, lost)
