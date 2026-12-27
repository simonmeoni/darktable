"""lot 10, what is never copied: the frame, the retouch and the masks, on both sides.

The reference is the same photo with its sliders set by hand: a paste must give
the very same pixels.
"""

import base64
import importlib.util
import os
import re
import shutil
import struct
import zlib

import app as gui

_spec = importlib.util.spec_from_file_location("lot10_coller",
                                               os.path.join(gui.HERE, "test_lot10_coller.py"))
_coller = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_coller)
versions, rows, copy, grid = _coller.versions, _coller.rows, _coller.copy, _coller.grid

BENCH = os.path.join(gui.HERE, "..", "benchmark", "darktable-bench-4.2.xmp")
APP = {"pictures": 0, "sidecar": BENCH,
       "keep": ("temperature", "demosaic", "colorin", "colorout", "crop", "retouch", "ashift",
                "flip", "censorize", "rawprepare", "highlights", "gamma")}
SET = "exp 0.7 hl -40 vib 30 tex 25 blu 40"


def show(app, name):
    """opens a photo by its name"""
    imgid = rows(app, "select id from images where filename = '%s' and flags & 256 = 0" % name)[0][0]
    count = app.state()["count"]
    if app.state()["view"] != "photo":
        app.key("Home")
        app.send("show photo")
        app.send("ready")
    for key in ["Left"] * count + ["Right"] * count:
        if app.state()["photo"] == imgid:
            break
        app.key(key)
        app.send("ready")
    assert app.state()["photo"] == imgid, name
    app.send("tool reglages")
    app.send("ready")


def frame(app, name):
    """what the library has of its frame, retouch and masks, without the numbers of the steps"""
    imgid = rows(app, "select id from images where filename = '%s'" % name)[0][0]
    end = rows(app, "select history_end from images where id = %d" % imgid)[0][0]
    last = {}
    for op, multi, *values in rows(
            app, "select operation, multi_priority, module, op_params, enabled, blendop_params,"
            " multi_name from history where imgid = %d and num < %d and operation in"
            " ('crop', 'retouch', 'ashift', 'flip', 'censorize', 'rawprepare', 'spots', 'clipping')"
            " order by num" % (imgid, end)):
        last[op, multi] = values
    masks = rows(app, "select formid, form, name, version, points, points_count, source"
                 " from masks_history where imgid = %d and num ="
                 " (select max(num) from masks_history where imgid = %d) order by formid"
                 % (imgid, imgid))
    return last, masks


def picture(app, name):
    app.send("ready")
    app.send("reglages-save")
    return _coller.export(app, name)


def paste(app):
    before = app.state()["history_hash"]
    app.key("ctrl+shift+v")
    app.wait(lambda s: s["history_hash"] != before)
    app.send("ready")


def undo_all(app, count):
    for _ in range(count):
        app.key("ctrl+z")
        app.send("ready")


def test_les_deux_cotes(app, check):
    # b has nothing of its own
    shutil.copy(os.path.join(app.photos, "a_raw.cr2"), os.path.join(app.photos, "b_nue.cr2"))
    app.quit()
    app.start()
    show(app, "a_raw.cr2")
    kept, masks = frame(app, "a_raw.cr2")
    check("the photo has a frame, a retouch and masks",
          kept["crop", 0][2] and any(k[0] == "retouch" and v[2] for k, v in kept.items())
          and len(masks) > 3, (list(kept), len(masks)))

    # the reference of b, by hand
    show(app, "b_nue.cr2")
    nothing = frame(app, "b_nue.cr2")
    plain = picture(app, "b_nue.cr2")
    app.send("reglages-set " + SET)
    by_hand = picture(app, "b_nue.cr2")
    # the temperature is in the same section: that of b is pasted too
    b = app.state()["tools"]["reglages"]["reglages"]["values"]
    app.key("ctrl+z")
    check.equal("undone", picture(app, "b_nue.cr2"), plain)

    # from the one that has them all to the bare one
    show(app, "a_raw.cr2")
    start = picture(app, "a_raw.cr2")
    app.capture("pleine")
    app.send("reglages-set %s tmp %g tin %g" % (SET, b["tmp"], b["tin"]))
    by_hand_a = picture(app, "a_raw.cr2")
    copy(app, SET)
    app.key("ctrl+z")
    app.send("ready")
    show(app, "b_nue.cr2")
    paste(app)
    pasted = picture(app, "b_nue.cr2")
    check("the setting is there", pasted != plain)
    check("onto a bare photo: the very pixels of the sliders", pasted == by_hand)
    found = frame(app, "b_nue.cr2")
    check("no frame, no retouch, no mask came", found == nothing, (found[0].keys(), len(found[1])))
    app.capture("nue-collee")
    check.equal("the step has its name", versions(app)["steps"][0], "Réglages collés")

    # and back, from the bare one
    copy(app, SET)
    app.key("ctrl+z")
    app.send("ready")
    check.equal("one undo", picture(app, "b_nue.cr2"), plain)
    show(app, "a_raw.cr2")
    check("as at the start", picture(app, "a_raw.cr2") == start)
    paste(app)
    pasted = picture(app, "a_raw.cr2")
    check("onto the full one: the very pixels of the sliders", pasted == by_hand_a)
    check.equal("the same size", pasted[:2], start[:2])
    check("its frame, retouch and masks are its own", frame(app, "a_raw.cr2") == (kept, masks))
    app.key("ctrl+z")
    check("undone to the pixel", picture(app, "a_raw.cr2") == start)

    # the same from the grid, where another code writes
    grid(app)
    app.send("sleep 0.3")
    check.equal("the photo is chosen", app.state()["photo"], 1)
    app.key("ctrl+shift+v")
    _coller.pasted(app)
    app.send("sleep 0.5")
    check("from the grid: the same pixels", _coller.export(app, "a_raw.cr2") == by_hand_a)
    check("  its frame, retouch and masks are its own", frame(app, "a_raw.cr2") == (kept, masks))
    app.key("ctrl+z")
    app.send("sleep 0.5")
    check("  undone to the pixel", _coller.export(app, "a_raw.cr2") == start,
          app.send("text app-messages"))
    app.key("ctrl+shift+v")
    _coller.pasted(app)
    app.send("sleep 0.5")
    show(app, "a_raw.cr2")
    check("opened after the paste", app.state()["tools"]["reglages"]["reglages"]["values"]["vib"] == 30)
    app.key("ctrl+z")
    app.send("sleep 0.5")
    check("  undone there: the sliders follow",
          app.state()["tools"]["reglages"]["reglages"]["values"]["vib"] == 0)
    check("  and the pixels", picture(app, "a_raw.cr2") == start)


def masked(text, mode):
    """our exposure with the drawn mask of the module "censorize" """
    item = re.search(r'<rdf:li\b[^>]*operation="censorize"[^>]*>', text).group(0)
    data = re.search(r'blendop_params="([^"]*)"', item).group(1)
    raw = zlib.decompress(base64.b64decode(data[4:])) if data.startswith("gz") else bytes.fromhex(data)
    raw = struct.pack("<I", mode) + raw[4:]

    def change(found):
        if 'operation="exposure"' not in found.group(0) or "Lumière" not in found.group(0):
            return found.group(0)
        return re.sub(r'blendop_params="[^"]*"', 'blendop_params="%s"' % raw.hex(), found.group(0))
    return re.sub(r"<rdf:li\b[^>]*>", change, text)


def test_sous_un_masque(app, check):
    """a module of the settings that was given a mask in darktable"""
    show(app, "a_raw.cr2")
    app.send("reglages-set exp 1 vib 30")
    app.send("ready")
    app.send("reglages-save")
    with open(os.path.join(app.photos, "a_raw.cr2.xmp")) as f:
        text = f.read()
    app.key("ctrl+z")
    app.send("ready")
    for name, mode in (("c_dessin.cr2", 3), ("d_raster.cr2", 9)):
        shutil.copy(os.path.join(app.photos, "a_raw.cr2"), os.path.join(app.photos, name))
        with open(os.path.join(app.photos, name + ".xmp"), "w") as f:
            f.write(masked(text, mode))
    app.quit()
    app.start()
    for name in ("c_dessin.cr2", "d_raster.cr2"):
        show(app, name)
        app.key("ctrl+shift+c")
        app.wait(lambda s: s["sheet"] == "copier")
        app.send("sleep 0.3")
        said = app.send("text app-sheet-copier")
        check("%s: the sheet says it" % name, "Sous un masque, non copié : Lumière" in said, said)
        check.equal("  its section cannot be chosen", versions(app)["copy_chosen"], ["Couleur"])
        app.click_on("app-copier-1")
        check.equal("  not even with a click", versions(app)["copy_chosen"], ["Couleur"])
        app.capture("masque")
        app.key("Return")
        app.wait(lambda s: not s["sheet"])
        show(app, "b_nue.cr2")
        before = frame(app, "b_nue.cr2")
        paste(app)
        values = app.state()["tools"]["reglages"]["reglages"]["values"]
        check("  the exposure stays out, the vibrance comes",
              values["exp"] == 0 and values["vib"] == 30, (values["exp"], values["vib"]))
        check("  no mask came", frame(app, "b_nue.cr2") == before)
        app.key("ctrl+z")
        app.send("ready")
