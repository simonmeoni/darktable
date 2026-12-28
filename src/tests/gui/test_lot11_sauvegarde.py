"""lot 11, the library is copied once before a new version of the app uses it."""

import glob
import re
import sqlite3

APP = {"pictures": 2}


def copies(app):
    return sorted(glob.glob(app.home + "/.config/*/library.db-snp-*"))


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
    with open(rc, "w", encoding="utf-8") as f:
        f.write(re.sub(r"^app/library_version=.*$", "app/library_version=older", text, flags=re.M))
    app.start()
    check.equal("one for another version", len(copies(app)), len(first) + 1)
    found = sqlite3.connect(copies(app)[-1]).execute("select count(*) from images").fetchall()
    check("with the photos", found[0][0] >= 2, found)
    app.quit()
    app.start()
    check.equal("once", len(copies(app)), len(first) + 1)
