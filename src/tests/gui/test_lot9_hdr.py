"""lot 9, an HDR merge that fails: said, and nothing is left behind."""

import glob
import importlib.util
import os
import shutil
import subprocess
import time

import app as gui

_spec = importlib.util.spec_from_file_location("lot9_surete", os.path.join(gui.HERE, "test_lot9_surete.py"))
_surete = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_surete)
files, rows, open_source, go, media, files_choice = (_surete.files, _surete.rows, _surete.open_source,
                                                     _surete.go, _surete.media, _surete.files_choice)

APP = {"pictures": 0, "raw": False, "empty": True}


def album(app, name):
    app.click_on("app-import-album")
    app.key("ctrl+a")
    app.xdotool("type", name)
    app.send("sleep 0.2")


def raws(app, name, n=2):
    """raw photos in the grid, left where they are"""
    folder = os.path.join(app.home, name)
    os.makedirs(folder)
    for i in range(n):
        shutil.copy(gui.RAW, os.path.join(folder, "%s%d.CR2" % (name, i + 1)))
    open_source(app, folder, n)
    if files_choice(app) == "copies":
        files_choice(app, "Down", "Return")
    album(app, name)
    go(app)
    app.click_on("app-import-go")
    app.wait(lambda s: s["count"] == n)
    app.send("ready")
    app.send("sleep 1")
    return folder


def merge(app):
    """the message at the end"""
    app.key("ctrl+a")
    app.wait(lambda s: s["photos"] > 1)
    app.send("sleep 0.4")
    app.click_on("app-selection-hdr")
    app.send("sleep 0.3")
    end = time.time() + 60
    text = ""
    while time.time() < end:
        text = app.send("text app-messages")
        if "Fusion HDR…" not in text and "HDR" in text:
            break
        time.sleep(0.2)
    app.send("sleep 1")
    return text


def fails(app, check, what, folder, reason, before=None):
    before = before or files(folder)
    count = rows(app, "select count(*) from images")
    log = app.send("log")
    text = merge(app)
    check("%s: said" % what, "Fusion HDR impossible : " + reason in text, text)
    check("%s: not that it is done" % what, "terminée" not in text, text)
    # but for the sidecars, that darktable writes when it likes
    left = {k: v for k, v in files(folder).items() if not k.endswith(".xmp")}
    check.equal("%s: no file is left" % what, left,
                {k: v for k, v in before.items() if not k.endswith(".xmp")})
    check.equal("%s: nor elsewhere" % what, glob.glob(app.home + "/*.dng") + glob.glob(app.home + "/run/*.dng"), [])
    check.equal("%s: no photo more" % what, rows(app, "select count(*) from images"), count)
    check.equal("%s: darktable says nothing" % what, app.send("log"), log)


def test_failures(app, check):
    folder = raws(app, "UN", 3)
    os.unlink(folder + "/UN2.CR2")
    fails(app, check, "one is missing", folder, "le fichier UN2.CR2 est introuvable")
    app.capture("un-introuvable")
    folder = raws(app, "TOUS")
    for path in glob.glob(folder + "/*.CR2"):
        os.unlink(path)
    fails(app, check, "all are missing", folder, "le fichier TOUS1.CR2 est introuvable")
    folder = raws(app, "COUPE")
    with open(folder + "/COUPE2.CR2", "r+b") as f:
        f.truncate(300000)
    fails(app, check, "one is cut", folder, "le fichier COUPE2.CR2 ne peut pas être lu")
    folder = raws(app, "FERME")
    if not subprocess.run(["chattr", "+i", folder], capture_output=True).returncode:
        try:
            fails(app, check, "the folder refuses", folder, "impossible d’écrire")
        finally:
            subprocess.run(["chattr", "-i", folder])


def test_full_disk(app, check):
    small = os.path.join(app.home, "PLEIN")
    os.makedirs(small)
    if subprocess.run(["mount", "-t", "tmpfs", "-o", "size=60m", "tmpfs", small],
                      capture_output=True).returncode:
        return
    try:
        for i in (1, 2):
            shutil.copy(gui.RAW, "%s/P%d.CR2" % (small, i))
        media(app)
        open_source(app, small, 2)
        if files_choice(app) == "copies":
            files_choice(app, "Down", "Return")
        album(app, "plein")
        go(app)
        app.click_on("app-import-go")
        app.wait(lambda s: s["count"] == 2)
        app.send("ready")
        app.send("sleep 1")
        room = shutil.disk_usage(small).free
        with open(small + "/bourre", "wb") as f:
            f.write(b"\0" * max(0, room - (5 << 20)))
        fails(app, check, "the disk is full", small, "le fichier n’a pas pu être écrit en entier")
    finally:
        app.quit()
        subprocess.run(["umount", "-l", small])
        app.start()
