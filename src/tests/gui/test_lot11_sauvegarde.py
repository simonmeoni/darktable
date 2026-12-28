"""lot 11, the library is copied once before a new version of the app uses it."""

import glob
import os
import re
import sqlite3
import time

APP = {"pictures": 2}


def copies(app):
    return sorted(glob.glob(app.home + "/.config/*/library.db-snp-*"))


def older(app):
    """as if another version had run last"""
    rc = glob.glob(app.home + "/.config/*/darktablerc")[0]
    with open(rc, encoding="utf-8") as f:
        text = f.read()
    with open(rc, "w", encoding="utf-8") as f:
        f.write(re.sub(r"^app/library_version=.*$", "app/library_version=older", text, flags=re.M))


def test_backup(app, check):
    check.equal("none for a library that was empty", copies(app), [])
    app.send("show grid")
    app.quit()
    rc = glob.glob(app.home + "/.config/*/darktablerc")[0]
    first = copies(app)
    app.start()
    app.quit()
    check.equal("nor for the same version", copies(app), first)
    with open(rc, encoding="utf-8") as f:
        text = f.read()
    check("the version is noted", re.search(r"^app/library_version=.+$", text, re.M))
    older(app)
    app.start()
    check.equal("one for another version", len(copies(app)), len(first) + 1)
    found = sqlite3.connect(copies(app)[-1]).execute("select count(*) from images").fetchall()
    check("with the photos", found[0][0] >= 2, found)
    app.quit()
    app.start()
    check.equal("once", len(copies(app)), len(first) + 1)


def test_half_a_copy(app, check):
    """the data cannot be written: a folder has the name of each copy to come"""
    app.quit()
    before = copies(app)
    data = glob.glob(app.home + "/.config/*/data.db")[0]
    for run in range(2):
        older(app)
        folders = [data + time.strftime("-tmp-%Y%m%d%H%M%S", time.localtime(time.time() + s))
                   for s in range(40)]
        for folder in folders:
            os.makedirs(folder, exist_ok=True)
        with open(data + "-tmp-20200101000000-journal", "w", encoding="utf-8") as f:
            f.write("left")
        app.start()
        app.quit()
        for folder in folders:
            os.rmdir(folder)
        check.equal("no half copy is left", copies(app), before)
        check.equal("nor what was begun", glob.glob(os.path.dirname(data) + "/*-tmp-*"), [])
    app.start()
    app.quit()
    check.equal("tried again at the next start", len(copies(app)), len(before) + 1)


def test_number(app, check):
    data = glob.glob(app.home + "/.config/*/data.db")[0]
    for name in (data, data.replace("data.db", "library.db")):
        for day in range(1, 15):
            with open(name + "-snp-202001%02d000000" % day, "w", encoding="utf-8") as f:
                f.write("old")
    older(app)
    app.start()
    found = copies(app)
    # ten, a setting of darktable, and the new one
    check("the oldest are removed", len(found) == 11 and "202001" not in found[-1], found)
    check.equal("the data too", len(glob.glob(data + "-snp-*")), 11)
