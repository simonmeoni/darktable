"""lot 4, the app killed while the settings of a photo are written, at each row
written in the library: the photo is then as before or whole, never kept with a
part of its settings."""

import glob
import importlib.util
import os
import shutil
import signal
import sqlite3
import time

import app as gui
from test_lot7_reprise import SPOTS, packet, resume, rows

_spec = importlib.util.spec_from_file_location(
    "lot9_surete", os.path.join(os.path.dirname(os.path.abspath(__file__)), "test_lot9_surete.py"))
_lot9 = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_lot9)

APP = {"pictures": 0, "raw": False, "empty": True}
SETTINGS = {"Exposure2012": "+0.45", "Contrast2012": "+12", "Vibrance": "+18"}
# 1: at every row, more than an hour in all
STEP = int(os.environ.get("LOT4_CUT_STEP", "11"))
ONLY = os.environ.get("LOT4_CUT_ONLY", "")
MANY = 1000000


# ---- the state of a photo ----

def history(app, name):
    # the settings of the spots hold the number of a shape, new each time
    return [r[:2] + (r[1] != "retouch" and r[2],) + r[3:] for r in
            rows(app, "select num, operation, op_params, enabled, multi_name from history h"
                      " join images i on i.id = h.imgid where i.filename = '%s' order by num" % name)]


def state(app, name):
    tags = rows(app, "select t.name from tagged_images g join images i on i.id = g.imgid join data.tags t"
                     " on t.id = g.tagid where i.filename = '%s' and (t.name like 'darktable|style|%%'"
                     " or t.name = 'darktable|changed') order by 1" % name)
    end = rows(app, "select history_end, (select count(*) from module_order where imgid = i.id)"
                    " from images i where filename = '%s'" % name)
    # without its shape a spot does nothing
    shapes = rows(app, "select count(*) from masks_history m join images i on i.id = m.imgid"
                       " where i.filename = '%s'" % name)[0][0]
    return history(app, name), [t for t, in tags], end, shapes


def words(some):
    if not some:
        return "nothing"
    names = ["%s %s" % (r[1], r[4]) for r in some[0]]
    return "%d rows: %s; %s; %s" % (len(names), names[-7:], some[1:], [hash(r) % 1000 for r in some[0]])


# ---- the same start for each cut ----

def snapshot(app):
    app.quit()
    top = app.home + "-snap"
    shutil.rmtree(top, ignore_errors=True)
    shutil.copytree(app.home, top, symlinks=True, ignore=lambda d, names: ["run"] if d == app.home else [])


def restore(app):
    if app.process.poll() is None:
        app.process.kill()
        app.process.wait()
    for name in os.listdir(app.home):
        if name != "run":
            path = os.path.join(app.home, name)
            shutil.rmtree(path) if os.path.isdir(path) else os.unlink(path)
    shutil.copytree(app.home + "-snap", app.home, symlinks=True, dirs_exist_ok=True)


def begin(app):
    app.empty = True
    app.start({"app/import_disks": os.path.join(app.home, "disks")})
    app.send("sleep 0.5")


def killed(app, act):
    """False if it had less to write"""
    try:
        act()
    except Exception:
        # it may die in the middle of an answer
        pass
    end = time.time() + 6
    while app.process.poll() is None and time.time() < end:
        time.sleep(0.05)
    return app.process.poll() == -signal.SIGKILL


def last_table(app):
    with open(app.log.name, errors="replace") as f:
        said = [line.split()[-1] for line in f if line.startswith("[app] killed-at")]
    return said[-1] if said else ""


def sweep(app, check, what, ready, act, done, judge):
    """ready() before each, act() writes, done() waits for its end; judge()
    says what is wrong after a cut and a new start, or None"""
    snapshot(app)
    begin(app)
    ready()
    app.send("kill-at-row %d" % MANY)
    act()
    done()
    app.send("sleep 1.5")
    total = MANY - int(app.send("kill-at-row 0").split()[-1])
    app.send("sleep 1.5")
    whole = judge(None)
    print("      " + words(whole))
    print("      %s: %d rows written" % (what, total))
    cuts = 0
    for n in range(int(os.environ.get("LOT4_CUT_FROM", "1")), total + 1, STEP):
        restore(app)
        begin(app)
        ready()
        app.send("kill-at-row %d" % n)
        if not killed(app, act):
            # it was all written: other threads were counted too
            break
        cuts += 1
        begin(app)
        wrong = judge(whole)
        check("%s, cut at row %d, %s" % (what, n, last_table(app)), wrong is None, wrong)
    check("%s: %d cuts" % (what, cuts), cuts > 100 // STEP)
    restore(app)
    begin(app)


# ---- the folder of Lightroom ----

def folder(app, name, settings=SETTINGS, spots=False):
    top = os.path.join(app.home, name)
    os.makedirs(top)
    shutil.copy(gui.RAW, os.path.join(top, name + ".CR2"))
    with open(os.path.join(top, name + ".xmp"), "w") as f:
        f.write(packet(settings, "CR2", extra=SPOTS if spots else ""))
    return top


def taken_over(app, check, name, spots):
    top = folder(app, name, spots=spots)

    def judge(whole):
        if whole:
            resume(app, top)
        now = state(app, name + ".CR2")
        if not whole:
            return now
        beside = os.path.join(top, name + ".CR2.xmp")
        if now != whole:
            return "%s\n     instead of %s" % (words(now), words(whole))

        def good():
            text = open(beside).read() if os.path.exists(beside) else ""
            return "Lumière" in text and ('operation="retouch"' in text) == spots
        # darktable may just have written the one of the first opening: it looks
        # for the next one once a second
        start = time.time()
        while not good():
            if time.time() - start > 5:
                return "the .xmp stays without them"
            app.send("sleep 0.1")
        if time.time() - start > 0.3:
            print("      the .xmp came %.1f s later" % (time.time() - start))
    sweep(app, check, name, lambda: None, lambda: app.send("prereglages-reprendre " + top),
          lambda: resume(app, top), judge)


def test_spots(app, check):
    if ONLY in "spots":
        taken_over(app, check, "Taches", True)


def test_plain(app, check):
    if ONLY in "plain":
        taken_over(app, check, "Simple", False)


def test_preset(app, check):
    """a preset of the app on a photo that has settings"""
    if ONLY not in "preset":
        return
    top = folder(app, "Reglee")
    resume(app, top)
    app.send("sleep 1.5")
    before = state(app, "Reglee.CR2")

    def ready():
        app.send("sheet -")
        app.send("show grid")
        app.send("sleep 0.3")
        app.key("ctrl+a")
        app.send("sleep 0.3")
        app.click_on("app-selection-preset")
        app.send("sleep 0.5")

    def judge(whole):
        now = state(app, "Reglee.CR2")
        if whole and now not in (before, whole):
            return "%s\n     neither %s\n     nor %s" % (words(now), words(before), words(whole))
        return None if whole else now
    sweep(app, check, "preset", ready, lambda: app.click_on("app-preset-menu-0"),
          lambda: app.send("sleep 2"), judge)


def test_style(app, check):
    """a photo that comes with a style"""
    if ONLY not in "style":
        return
    card = os.path.join(app.home, "disks", "CARTE")
    os.makedirs(card + "/DCIM")
    shutil.copy(gui.RAW, card + "/DCIM/S1.CR2")
    app.quit()
    config = os.path.dirname(glob.glob(app.home + "/.config/*/library.db")[0])
    with open(os.path.join(config, "luarc"), "w") as f:
        f.write('dt = require "darktable"\ndt.styles.import("%s/doux.dtstyle")\n' % gui.HERE)
    begin(app)
    os.unlink(os.path.join(config, "luarc"))

    def ready():
        _lot9.open_source(app, card, 1)
        _lot9.to(app, "style")
        app.click_on("app-import-preset")
        app.key("Down", "Return")
        app.send("sleep 0.3")

    def judge(whole):
        now = state(app, "S1.CR2")
        if not whole:
            return now
        # the style holds the exposure only
        styled = [r[2:4] for r in now[0] if r[1] == "exposure"] == \
            [r[2:4] for r in whole[0] if r[1] == "exposure"]
        if now == whole or not (now[1] or styled):
            return None
        return "%s\n     instead of %s" % (words(now), words(whole))
    sweep(app, check, "style", ready, lambda: app.click_on("app-import-go"),
          lambda: _lot9.until(app, lambda s: s["phase"] not in ("none", "running")), judge)


def test_only_the_cut_one(app, check):
    """a .xmp older than the library is written again after a cut, no other"""
    if ONLY not in "files":
        return
    top = os.path.join(app.home, "Fichiers")
    os.makedirs(top)
    names = ["coupee", "retouchee", "jamais", "normale", "autre", "abimee"]
    for name in names:
        shutil.copy(gui.RAW, os.path.join(top, name + ".CR2"))
        with open(os.path.join(top, name + ".xmp"), "w") as f:
            f.write(packet(SETTINGS, "CR2"))
    resume(app, top)
    app.send("sleep 2")
    app.quit()

    def beside(name):
        return os.path.join(top, name + ".CR2.xmp")

    def content(name):
        with open(beside(name), "rb") as f:
            return f.read()
    with open(beside("normale")) as f:
        good = f.read()
    # ours, from before the settings
    old = good.replace("Lumière", "Ancienne")
    long_ago, later = time.time() - 3600, time.time() + 3600
    for name, text, date in (("coupee", old, long_ago), ("retouchee", old, later),
                             ("jamais", old, long_ago), ("normale", old, long_ago),
                             ("autre", packet({"Exposure2012": "+1"}), long_ago),
                             ("abimee", good[:len(good) // 2], long_ago)):
        with open(beside(name), "w") as f:
            f.write(text)
        os.utime(beside(name), (date, date))
    library = glob.glob(app.home + "/.config/*/library.db")[0]
    db = sqlite3.connect(library)
    db.execute("update images set write_timestamp = null where filename = 'jamais.CR2'")
    # what the app leaves with settings whose .xmp is still to come
    db.execute("update images set write_timestamp = 1099511627776 where filename in"
               " ('coupee.CR2', 'retouchee.CR2', 'autre.CR2', 'abimee.CR2')")
    db.commit()
    db.close()
    before = {name: content(name) for name in names}
    histories = {name: history(app, name + ".CR2") for name in names}
    begin(app)
    said = resume(app, top)
    app.send("sleep 3")
    changed = [name for name in names if content(name) != before[name]]
    check.equal("only the .xmp of the cut one is written again", changed, ["coupee"])
    check("with its settings", "Lumière".encode() in content("coupee"), said["said"])
    check("no history has changed", all(history(app, n + ".CR2") == histories[n] for n in names))
    print("      " + said["said"])
