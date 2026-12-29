"""the frames of the proposals: what is drawn is what a click takes, and never a
correction is laid in one of them."""

import os
import subprocess

from test_lot4_chercher import HEIGHT, WIDTH, corrections, idle, open_section, revue

APP = dict(pictures=1, raw=False)

# two hairs that lean the same way: their frames lie over each other
HAIRS = [(600, 400, 1300, 1000), (1000, 400, 1700, 1000)]


def test_open(app, check):
    app.quit()
    draw = []
    for x0, y0, x1, y1 in HAIRS:
        draw += ["-draw", "line %d,%d %d,%d" % (x0, y0, x1, y1)]
    subprocess.run(["convert", "-size", "%dx%d" % (WIDTH, HEIGHT), "-seed", "5",
                    "gradient:rgb(90,110,130)-rgb(150,130,100)", "-attenuate", "0.12", "+noise", "Gaussian",
                    "-stroke", "rgb(245,245,240)", "-strokewidth", "6", "-fill", "none", *draw, "-blur", "0x0.7",
                    "-type", "TrueColor", "-depth", "16", "-compress", "none",
                    os.path.join(app.photos, "0_scan.tif")], check=True)
    app.start()
    app.send("show photo")
    app.send("ready")
    open_section(app)
    app.click_on("app-revue-search")
    s = idle(app)
    app.capture("trouves")
    check("found", s["shown"] >= 2, (s, revue(app, "list 40")))


def _click(app, u, v):
    x, y, w, h = app.state()["shown"]
    app.click(round(x + u / WIDTH * w), round(y + v / HEIGHT * h))
    app.send("sleep 0.3")
    app.send("ready")


def _refused(app):
    """which hair is refused, from its middle"""
    return sorted(round((u * WIDTH - 950) / 400) for one in revue(app, "list 40")
                  for u, v in [one[1:3]] if one[-1])


def test_click(app, check):
    before = corrections(app)
    # in a corner of the frame of each, far from its hair
    for point, hair in (((650, 940), 0), ((1650, 460), 1), ((1000, 700), 0), ((1300, 720), 1)):
        _click(app, *point)
        app.capture("clic-%d-%d" % point)
        check.equal("the nearest to %d, %d is refused" % point, _refused(app), [hair])
        check.equal("no correction is laid", corrections(app), before)
        _click(app, *point)
        check.equal("taken back", _refused(app), [])
    # out of both
    _click(app, 650, 1200)
    check.equal("beside them, a click corrects as ever", corrections(app), before + 1)
