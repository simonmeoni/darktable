"""lot 8, the size of a photo whose frame, angle or perspective has just changed:
that of its settings, whatever tool is open."""

import glob
import os
import sys

import app as gui

sys.path.insert(0, gui.HERE)
import test_lot8_impression as printer  # noqa: E402
from test_lot5_recadrer import _at, _rail  # noqa: E402
from test_lot8_albums import pick, take_keyboard  # noqa: E402
from test_lot8_export import done, exports, preset, tiff  # noqa: E402

APP = {"pictures": 1, "raw": True}


def export_as(app, index):
    """width and height of what is written"""
    app.click_on("app-export")
    app.wait(lambda s: s["sheet"] == "exporter")
    app.send("sleep 0.3")
    preset(app, index)
    app.click_on("app-exporter-go")
    assert done(app)["failed"] == 0
    newest = max((f for f in glob.glob(exports(app) + "/*/*") if not f.endswith(".xmp")), key=os.path.getmtime)
    if newest.endswith(".tif"):
        tags = tiff(newest)
        return tags[256], tags[257]
    return tuple(int(v) for v in os.popen("identify -format '%w %h' " + newest).read().split())


def fitted(size, box):
    scale = min(box[0] / size[0], box[1] / size[1])
    return round(size[0] * scale), round(size[1] * scale)


def near(a, b, most=2):
    return all(abs(x - y) <= most for x, y in zip(a, b))


def check_sizes(app, check, when, portrait):
    # as large as it is: no size has to be known before
    whole = export_as(app, 2)
    check("%s: portrait or not" % when, (whole[1] > whole[0]) == portrait, whole)
    box = (2362, 3543) if portrait else (3543, 2362)
    found = export_as(app, 0)
    check("%s: Tirage" % when, near(found, fitted(whole, box)), (whole, found, fitted(whole, box)))
    found = export_as(app, 1)
    check("%s: Web" % when, near(found, whole if max(whole) < 2048 else fitted(whole, (2048, 2048))), (whole, found))
    if not app.cups:
        return
    printer.open_print(app)
    note = printer.text(app, "app-imprimer-note")
    if portrait:
        app.capture("imprimer")
    app.click_on("app-imprimer-go")
    printer.done(app)
    pdf = printer.read_pdf(app.cups.received("Labo"))
    width, height = pdf["photo"][2:]
    check("%s: the page is turned as the photo" % when, (pdf["page"][1] > pdf["page"][0]) == portrait, pdf["page"])
    check("%s: as large as the page lets it" % when,
          near((width, height), [v / 10 for v in fitted(whole, (1900, 2770) if portrait else (2770, 1900))], 1),
          (width, height))
    said = "Photo de %s × %s cm" % tuple(
        ("%.1f" % (round(v) / 10)).replace(".0", "").replace(".", ",") for v in (width, height))
    check("%s: the sheet said so" % when, said in note, (said, note))


def test_with_the_tool_open(app, check):
    app.cups = printer.Cups(app)
    app.quit()
    if app.cups.can_run():
        app.cups.start()
        app.cups.add("Labo")
        os.environ["CUPS_SERVER"] = app.cups.socket
    else:
        app.cups = None
    app.empty = True
    app.start()
    os.environ.pop("CUPS_SERVER", None)
    take_keyboard(app)
    pick(app, 0)
    app.send("show photo")
    app.send("ready")
    app.key("c")
    app.send("ready")
    app.send("sleep 0.5")
    app.drag(*_at(app, 0, 0), *_at(app, 0.55, 0.1), steps=12)
    app.send("sleep 0.5")
    check_sizes(app, check, "cropped", True)


def test_angle_and_perspective(app, check):
    for name, to in (("redresser", 0.7), ("verticale", 0.65)):
        app.drag(*_rail(app, name, 0.5), *_rail(app, name, to), steps=12)
        app.send("sleep 0.5")
        check_sizes(app, check, name, True)


def test_later(app, check):
    app.key("c")
    app.send("ready")
    app.send("sleep 1")
    app.key("Escape")
    app.send("ready")
    app.send("show grid")
    app.send("ready")
    check_sizes(app, check, "from the grid", True)
    if app.cups:
        os.environ["CUPS_SERVER"] = app.cups.socket
    app.quit()
    app.start()
    os.environ.pop("CUPS_SERVER", None)
    take_keyboard(app)
    pick(app, 0)
    check_sizes(app, check, "after a restart", True)
    if app.cups:
        app.cups.stop()
