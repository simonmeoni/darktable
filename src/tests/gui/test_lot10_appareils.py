"""lot 10, settings from a camera to another, from a raw to a TIFF and back."""

import importlib.util
import os
import shutil
import subprocess

import app as gui

_spec = importlib.util.spec_from_file_location("lot10_exclus",
                                               os.path.join(gui.HERE, "test_lot10_exclus.py"))
_exclus = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_exclus)
show, picture, paste, copy, rows, grid = (_exclus.show, _exclus.picture, _exclus.paste, _exclus.copy,
                                          _exclus.rows, _exclus.grid)
_coller = _exclus._coller

APP = {"pictures": 0}
RAWS = {"b_sony.arw": "hlrecovery.arw", "c_fuji.raf": "xtransIV.raf"}
OWN = ("rawprepare", "demosaic", "highlights", "colorin", "flip")


def values(app):
    app.send("ready")
    found = app.state()["tools"]["reglages"]["reglages"]
    return found["values"], found["camera"]


def own(app, name):
    """what darktable gave the photo for its camera"""
    return dict((r[0], r[1:]) for r in rows(
        app, "select operation, module, op_params, enabled from history as h, images as i"
        " where imgid = i.id and filename = '%s' and num < history_end and operation in %s"
        " order by num" % (name, OWN)))


def mean(photo):
    """red and blue over green"""
    r, g, b = [sum(photo[2][c::3]) for c in range(3)]
    return r / g, b / g


def test_d_un_appareil_a_l_autre(app, check):
    folder = os.path.dirname(gui.RAW)
    for name, source in RAWS.items():
        shutil.copy(os.path.join(folder, source), os.path.join(app.photos, name))
    png = os.path.join(app.home, "scan.png")
    gui._png(png, 900, 600, 3)
    subprocess.run(["convert", png, "-depth", "16", os.path.join(app.photos, "d_scan.tif")], check=True)
    app.quit()
    app.start()
    names = ["a_raw.cr2", *RAWS, "d_scan.tif"]
    start, camera, given, plain = {}, {}, {}, {}
    for name in names:
        show(app, name)
        start[name], camera[name] = values(app)
        given[name] = own(app, name)
        plain[name] = mean(picture(app, name))

    for source, target in (("a_raw.cr2", "b_sony.arw"), ("b_sony.arw", "c_fuji.raf"),
                           ("c_fuji.raf", "a_raw.cr2"), ("a_raw.cr2", "d_scan.tif"),
                           ("d_scan.tif", "a_raw.cr2")):
        raw = "raw" if not target.endswith("tif") else "TIFF"
        print("  -- %s to %s" % (source, target))
        show(app, source)
        # the start value of the source is the start value of the target
        copy(app, "exp 0.5 vib 20")
        app.key("ctrl+z")
        show(app, target)
        app.send("reglages-set tmp 7000 tin 10")
        app.send("ready")
        paste(app)
        found, _ = values(app)
        check("the light of the camera stays the light of the camera",
              (found["tmp"], found["tin"]) == (start[target]["tmp"], start[target]["tin"])
              and found["exp"] == 0.5 and found["vib"] == 20, found)
        paired = mean(picture(app, target))
        check("  no color cast: red and blue as before the paste",
              all(abs(a / b - 1) < 0.12 for a, b in zip(paired, plain[target])),
              (paired, plain[target]))
        check("  darktable's own modules for the %s are untouched" % raw,
              own(app, target) == given[target])
        app.key("ctrl+z")
        app.send("ready")
        app.key("ctrl+z")
        app.send("ready")

        # a warmer one
        show(app, source)
        base = start[source]["tmp"]
        warm = round(1e6 / (1e6 / base - 30) / 50) * 50
        copy(app, "tmp %d" % warm)
        app.key("ctrl+z")
        show(app, target)
        paste(app)
        found, _ = values(app)
        if source.endswith("tif") == target.endswith("tif"):
            check("  the same temperature in kelvin", found["tmp"] == warm, (found["tmp"], warm))
        else:
            shift = 1e6 / start[target]["tmp"] - 1e6 / found["tmp"]
            check("  as much warmer as the source", abs(shift - (1e6 / base - 1e6 / warm)) < 3,
                  (shift, base, warm, start[target]["tmp"], found["tmp"]))
            warmer = mean(picture(app, target))
            check("  and it looks warmer", warmer[0] > plain[target][0] and warmer[1] < plain[target][1]
                  and warmer[0] < 1.6 * plain[target][0], (warmer, plain[target]))
        app.key("ctrl+z")
        app.send("ready")


def test_en_grille(app, check):
    """the four at once, by the code of the grid: the same as one by one"""
    show(app, "a_raw.cr2")
    copy(app, "exp 0.5 tmp 6500 vib 20")
    app.key("ctrl+z")
    app.send("ready")
    alone = {}
    for name in ("b_sony.arw", "c_fuji.raf", "d_scan.tif"):
        show(app, name)
        paste(app)
        alone[name] = picture(app, name)
        app.key("ctrl+z")
        app.send("ready")
    _coller.choose_all(app)
    app.key("ctrl+shift+v")
    check("the end", _coller.pasted(app))
    app.send("sleep 0.5")
    for name, expected in alone.items():
        check("%s: the pixels of the photo view" % name, _coller.export(app, name) == expected)
    app.key("ctrl+z")
    app.send("sleep 0.3")
