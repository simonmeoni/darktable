"""lot 11, the app is closed right after a change: the .xmp beside the photo
has it. The next start reads the .xmp again: an old one brings the photo back."""

import glob
import os
import re
import sqlite3

APP = {"pictures": 1, "raw": False}

PHOTO = "photo_01.png"
RUNS = 16


def kept(app):
    """the last exposure of the photo in the library, and in its .xmp"""
    path = glob.glob(os.path.join(app.home, ".config", "**", "library.db"), recursive=True)[0]
    base = sqlite3.connect("file:%s?mode=ro" % path, uri=True, timeout=20)
    row = base.execute("SELECT num, HEX(op_params) FROM history WHERE operation = 'exposure'"
                       " AND imgid = (SELECT id FROM images WHERE filename = ?)"
                       " ORDER BY num DESC LIMIT 1", (PHOTO,)).fetchone()
    base.close()
    steps = {}
    path = os.path.join(app.photos, PHOTO + ".xmp")
    if os.path.exists(path):
        with open(path, encoding="utf-8") as f:
            for step in re.findall(r"<rdf:li\s[^>]*darktable:operation=\"exposure\"[^>]*>", f.read()):
                num = int(re.search(r"darktable:num=\"(\d+)\"", step).group(1))
                steps[num] = re.search(r"darktable:params=\"([0-9a-f]+)\"", step).group(1).upper()
    return row and row[1], steps[max(steps)] if steps else None


def test_closed_at_once(app, check):
    lost = []
    for i in range(RUNS):
        app.send("show photo")
        app.send("tool reglages")
        app.send("ready")
        # darktable saves the first change at once
        for value in (-1, 0.1 * (i + 1)):
            app.send("reglages-set exp %.2f" % value)
            app.send("ready")
        # the writer of the .xmp looks for work once a second
        app.send("sleep %.2f" % (0.07 * i))
        check.equal("a clean end, %d" % i, app.quit(), 0)
        library, sidecar = kept(app)
        if not library or library != sidecar:
            lost.append(i)
        app.start()
    check.equal("the .xmp has the last change", lost, [])
