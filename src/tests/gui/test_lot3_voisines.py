"""lot 3, corrections side by side: whatever is removed, turned off, made again,
moved or resized, in any order, the photo is the scan with the dusts that are not
under a correction, and nothing else: no gray disc, no smear"""

import math
import os
import subprocess

APP = {"pictures": 1}
# at the brush the app starts with, its edge falls on the other dust of a pair
WIDTH, HEIGHT = 1800, 1260
SIDE = min(WIDTH, HEIGHT)
RADIUS = 4
# the radius of the brush of the start, of 30
ASKED = 0.00936 * SIDE
SEEN = 9
WHITE, BLACK = "white", "rgb(4,4,4)"


def _groups():
    shapes = [[(0, 0), (17, 0)], [(0, 0), (22, 0)], [(0, 0), (28, 0)], [(0, 0), (22, 0), (11, 19)]]
    for y in (200, 850):
        for i, shape in enumerate(shapes):
            yield [(200 + 400 * i + dx, y + dy, WHITE) for dx, dy in shape]
    yield [(200, 450, WHITE), (218, 450, BLACK)]


GROUPS = list(_groups())
ALONE = [(600, 450), (600, 1100), (1000, 450), (1000, 1100), (1400, 450), (1400, 1100)]


def _scan(path, dusts):
    draw = ["-stroke", "none"]
    for x, y, color in dusts:
        draw += ["-fill", color, "-draw", "circle %d,%d %d,%d" % (x, y, x + RADIUS, y)]
    subprocess.run(["convert", "-size", "%dx%d" % (WIDTH, HEIGHT), "-seed", "5",
                    "xc:rgb(20,26,18)", "-fill", "rgb(60,150,185)", "-draw",
                    "rectangle 0,0 %d,%d" % (WIDTH, HEIGHT // 2), "-attenuate", "0.08", "+noise", "Gaussian",
                    *draw, "-blur", "0x0.8", "-type", "TrueColor", "-depth", "16",
                    "-compress", "none", path], check=True)


def _r(app):
    return app.state()["tools"]["retouche"]


def _settle(app):
    app.send("sleep 0.15")
    app.send("ready")
    app.send("sleep 0.1")


def _at(app, x, y):
    zx, zy, _, _ = app.state()["zones"]["photo"]
    vx, vy, _ = eval(app.send("retouche view %r %r" % (x / WIDTH, y / HEIGHT)))
    return round(zx + vx), round(zy + vy)


def _cli(app, photo, xmp, name):
    path = os.path.join(app.home, name + ".ppm")
    # it writes beside a file that is there
    if os.path.exists(path):
        os.unlink(path)
    subprocess.run([app.darktable + "-cli", photo, *([xmp] if xmp else []), path,
                    "--core", "--disable-opencl", "--library", ":memory:",
                    "--configdir", os.path.join(app.home, "cli"),
                    "--cachedir", os.path.join(app.home, "cli")],
                   env=app.env, check=True, capture_output=True)
    with open(path, "rb") as f:
        data = f.read()
    _, width, height, most = data.split(None, 4)[:4]
    assert (int(width), int(height)) == (WIDTH, HEIGHT)
    deep = 2 if int(most) > 255 else 1
    return data[-WIDTH * HEIGHT * 3 * deep::deep]


_ref = {}


def _photo(app):
    return os.path.join(app.photos, "0_scan.tif")


def _export(app):
    """by darktable-cli, of the sidecar the app writes when the photo is left"""
    app.key("g")
    app.send("ready")
    app.send("sleep 0.8")
    data = _cli(app, _photo(app), _photo(app) + ".xmp", "vu")
    app.key("d")
    app.send("ready")
    if not app.where("app-retouche-size"):
        app.key("t")
    _settle(app)
    return data


def _centers(app):
    return [(c["points"][0] * WIDTH, c["points"][1] * HEIGHT, c["values"][0] * SIDE,
             c["values"][0] * (1 + c["values"][1]) * SIDE, c["id"])
            for c in _r(app)["corrections"] if not c["disabled"]]


def _covered(corrections, dust):
    return any(math.hypot(dust[0] - x, dust[1] - y) <= r for x, y, r, _, _ in corrections)


def _worst(seen, corrections, dusts):
    """how far from what it should be, on the mean of 5 x 5 pixels, around the dusts"""
    left = [d for d in dusts if not _covered(corrections, d)]
    x0, x1 = min(d[0] for d in dusts) - 60, max(d[0] for d in dusts) + 60
    y0, y1 = min(d[1] for d in dusts) - 60, max(d[1] for d in dusts) + 60
    worst = 0
    for y in range(y0, y1, 5):
        for x in range(x0, x1, 5):
            if any(math.hypot(x + 2 - d[0], y + 2 - d[1]) < RADIUS + 6 for d in left):
                source = _ref["all"]
            else:
                source = _ref["clean"]
            total = 0
            for j in range(y, y + 5):
                i = 3 * (j * WIDTH + x)
                total += sum(seen[i:i + 15]) - sum(source[i:i + 15])
            worst = max(worst, abs(total) / 75)
    return worst


def _look(app, check, what, groups=None):
    corrections = _centers(app)
    seen = _export(app)
    for g in GROUPS if groups is None else groups:
        worst = _worst(seen, corrections, g)
        check("%s, %s: the scan, and the dusts that are left" % (what, g), worst < SEEN,
              "%.1f %s" % (worst, [tuple(round(v, 1) for v in c[:4]) for c in corrections
                                   if abs(c[0] - g[0][0]) < 100 and abs(c[1] - g[0][1]) < 100]))


def _zoom(app, detail):
    app.key("z")
    app.wait(lambda s: s["detail"] == detail)
    _settle(app)


def _near(app, x, y):
    app.move(*_at(app, x, y))
    app.send("sleep 0.1")
    _zoom(app, True)


def _until(app, done):
    """a loaded machine takes its time: what is waited for is the result"""
    for _ in range(50):
        if done():
            break
        app.send("sleep 0.1")
    _settle(app)


def _click(app, dust):
    """makes a correction or chooses one"""
    before = _r(app)["count"], _r(app)["chosen"]
    app.click(*_at(app, *dust[:2]))
    _until(app, lambda: (_r(app)["count"], _r(app)["chosen"]) != before)


def _each(app, detail, what):
    for g in GROUPS:
        if detail:
            _near(app, *g[0][:2])
        what(g)
        if detail:
            _zoom(app, False)


def _clear(app):
    ids = [c["id"] for c in _r(app)["corrections"]]
    if ids:
        app.send("retouche remove " + " ".join(map(str, ids)))
    _settle(app)


def test_open(app, check):
    app.quit()
    dusts = [d for g in GROUPS for d in g] + [(x, y, WHITE) for x, y in ALONE]
    clean = os.path.join(app.home, "clean.tif")
    _scan(clean, [])
    _scan(_photo(app), dusts)
    _ref["clean"] = _cli(app, clean, None, "clean")
    _ref["all"] = _cli(app, _photo(app), None, "all")
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    _settle(app)
    check.equal("open", _r(app)["count"], 0)
    seen = _export(app)
    check("the measure itself: nothing is corrected",
          max(_worst(seen, [], g) for g in GROUPS) < 1)
    check("and it sees a dust", min(_worst(_ref["clean"], [], g) for g in GROUPS) > 20)


def _orders(app, check, detail):
    name = "100 %" if detail else "fit"

    def clicks(dusts):
        for d in dusts:
            if not _covered(_centers(app), d):
                _click(app, d)

    def remove(d):
        """as by hand: chosen, then Backspace"""
        def one(g):
            if len(g) <= d:
                return
            count = _r(app)["count"]
            if _r(app)["chosen"] not in [c[4] for c in _centers(app) if _covered([c], g[d])]:
                _click(app, g[d])
            app.key("BackSpace")
            _until(app, lambda: _r(app)["count"] < count)
            check.equal("%s, %s: one less" % (name, g[d]), _r(app)["count"], count - 1)
        return one

    _clear(app)
    _each(app, detail, clicks)
    _look(app, check, name + ", all corrected")
    for d in range(3):
        groups = [g for g in GROUPS if len(g) > d]
        _each(app, detail, remove(d))
        _look(app, check, "%s, %d removed" % (name, d), groups)
        _each(app, detail, lambda g: clicks(g[d:] + g[:d]))
        _look(app, check, "%s, %d made again" % (name, d), groups)
    ids = [c["id"] for c in _r(app)["corrections"]]
    for part in (0, 1):
        off = " ".join(str(i) for i in ids[part::2])
        app.send("retouche disable " + off)
        _settle(app)
        _look(app, check, "%s, one in two off (%d)" % (name, part))
        app.key("ctrl+z")
        _settle(app)
        app.key("ctrl+shift+z")
        _settle(app)
        app.key("ctrl+z")
        _settle(app)
    _look(app, check, name + ", undo, redo, undo")


def test_a_click_takes_one_dust(app, check):
    """the others are out of the ring it shows: they stay as they are"""
    for detail in (True, False):
        for d in range(3):
            _clear(app)
            groups = [g for g in GROUPS if len(g) > d]

            def one(g):
                count = _r(app)["count"]
                if len(g) > d:
                    _click(app, g[d])
                    check.equal("%s: one more" % (g[d],), _r(app)["count"], count + 1)

            _each(app, detail, one)
            corrections = _centers(app)
            for g in groups:
                taken = [o for o in g if o != g[d] and _covered(corrections, o)]
                check("%s, %s alone" % ("100 %" if detail else "fit", g[d]),
                      _covered(corrections, g[d]) and not taken, taken)
                size = [c[2] for c in corrections if _covered([c], g[d])]
                check("%s, %s: not larger than asked" % ("100 %" if detail else "fit", g[d]),
                      size and size[0] <= 1.31 * ASKED, size)
            _look(app, check, "%s, only the dust %d" % ("100 %" if detail else "fit", d), groups)


def _made(app):
    return [(c["id"], c["values"], c["points"], c["source"], c["disabled"])
            for c in _r(app)["corrections"]]


def test_two_that_hold_together(app, check):
    """the second one may go around the first; whatever happens to one, the other
    is as if it had been alone, and each click or key is one step"""
    for detail in (True, False):
        name = "100 %" if detail else "fit"
        for g in (GROUPS[0], GROUPS[1], GROUPS[4], GROUPS[5]):
            _clear(app)
            if detail:
                _near(app, *g[0][:2])
            _click(app, g[0])
            first = _made(app)
            _click(app, g[1])
            both = _made(app)
            check("%s, %s: the first did not change" % (name, g), both[:1] == first and len(both) == 2,
                  (first, both))
            app.key("ctrl+z")
            _settle(app)
            check.equal("%s, %s: undone" % (name, g), _made(app), first)
            app.key("ctrl+shift+z")
            _settle(app)
            check.equal("%s, %s: made again" % (name, g), _made(app), both)
            for what in ("remove", "disable"):
                for i in (0, 1):
                    app.send("retouche %s %d" % (what, both[i][0]))
                    _settle(app)
                    left = _centers(app)
                    check("%s, %s, %s %d: the other has its own area" % (name, g, what, i),
                          len(left) == 1 and _covered(left, g[1 - i]) and not _covered(left, g[i])
                          and left[0][2] <= 1.31 * ASKED, left)
                    if what == "disable":
                        app.send("retouche enable %d" % both[i][0])
                        _settle(app)
                        now = _made(app)
                        check("%s, %s: on again" % (name, g), [m[1] for m in now] == [m[1] for m in both],
                              (now, both))
                        app.key("ctrl+z")
                        _settle(app)
                    app.key("ctrl+z")
                    _settle(app)
                    check.equal("%s, %s, %s %d: one step" % (name, g, what, i), _made(app), both)
            if detail:
                _zoom(app, False)
            # last: leaving the photo for the export forgets the steps
            _look(app, check, "%s, both" % name, [g])
            app.send("retouche remove %d" % both[0][0])
            _settle(app)
            _look(app, check, "%s, the first removed" % name, [g])


def test_any_order_at_100(app, check):
    _orders(app, check, True)


def test_any_order_at_fit(app, check):
    _orders(app, check, False)


def _drag(app, a, b):
    (x0, y0), (x1, y1) = _at(app, *a), _at(app, *b)
    app.xdotool("mousemove", x0, y0, "mousedown", 1)
    for i in range(1, 9):
        app.xdotool("mousemove", round(x0 + (x1 - x0) * i / 8), round(y0 + (y1 - y0) * i / 8))
    app.send("sleep 0.1")
    app.xdotool("mouseup", 1)
    _settle(app)


def test_moved_off_its_dust(app, check):
    """the edge never stays on a dust"""
    for steps in ((6, 9, 12, 15, 18, 21), (8, 11, 14, 17, 20, 40)):
        _clear(app)
        for (x, y), by in zip(ALONE, steps):
            _near(app, x, y)
            _click(app, (x, y))
            asked = _r(app)["corrections"][-1]["values"]
            before = app.state()["history_hash"]
            _drag(app, (x, y), (x + by, y))
            c = _r(app)["corrections"][-1]
            at = c["points"][0] * WIDTH, c["points"][1] * HEIGHT
            check("moved by %d: it is there" % by, math.hypot(at[0] - x - by, at[1] - y) < 4, at)
            edge = [v[0] * (1 + v[1]) for v in (c["values"], asked)]
            check("moved by %d: about as large" % by, 0.3 < edge[0] / edge[1] < 1.31,
                  (c["values"], asked))
            app.key("ctrl+z")
            _settle(app)
            check.equal("moved by %d: one step" % by, app.state()["history_hash"], before)
            app.key("ctrl+shift+z")
            _zoom(app, False)
        _look(app, check, "moved by %s" % (steps,), [[(x, y, WHITE)] for x, y in ALONE])


def test_size_keys_beside_others(app, check):
    """the brush goes on from the size asked for, not from the one that was fitted"""
    _clear(app)
    app.move(*_at(app, 1200, 700))
    app.send("sleep 0.1")
    before = _r(app)["size"]
    app.key("bracketright")
    app.send("sleep 0.9")
    step = _r(app)["size"] - before
    app.key("bracketleft")
    app.send("sleep 0.9")
    size = _r(app)["size"]
    for detail in (False, True):
        for g in GROUPS:
            if detail:
                _near(app, *g[0][:2])
            for key, sign in (("bracketright", 1), ("bracketleft", -1)):
                for d in g:
                    if not _covered(_centers(app), d):
                        _click(app, d)
                _click(app, g[0]) if not _r(app)["chosen"] else None
                was = _r(app)["size"]
                app.key(key, key)
                app.send("sleep 0.9")
                _settle(app)
                check("%s %s twice: the next brush" % (g[0], key),
                      abs(_r(app)["size"] - was - 2 * sign * step) < 0.3, (was, _r(app)["size"]))
            if detail:
                _zoom(app, False)
        check("back to the same size", abs(_r(app)["size"] - size) < 0.5, (_r(app)["size"], size))
        _look(app, check, "after [ and ]")
        _clear(app)


def test_grown_over_a_dust(app, check):
    """a dust that nobody corrected yet is not smeared by the edge"""
    g = GROUPS[2]
    _clear(app)
    _near(app, *g[0][:2])
    _click(app, g[0])
    for i in range(4):
        app.key("bracketright", "bracketright")
        app.send("sleep 0.9")
        _settle(app)
    _zoom(app, False)
    _look(app, check, "] 8 times", [g])


def _again(app):
    app.quit()
    app.start()
    app.send("show photo")
    app.send("ready")
    app.key("t")
    _settle(app)


def test_two_after_a_restart(app, check):
    """what goes around two is known as such in another session"""
    for what in ("move", "remove", "larger"):
        for g in (GROUPS[0], GROUPS[4]):
            _clear(app)
            check.equal("all removed", _made(app), [])
            # the brush of the start
            _again(app)
            check.equal("restart: what was removed does not come back", _made(app), [])
            _click(app, g[0])
            _click(app, g[1])
            both = _made(app)
            _again(app)
            name = "restart, %s, %s" % (what, g)
            check.equal("%s: the same two" % name, _made(app), both)
            if what == "move":
                _drag(app, g[1][:2], (g[1][0] + 90, g[1][1] + 60))
                _settle(app)
                left = _centers(app)
                check("%s: it has its own size" % name, len(left) == 2 and left[1][2] <= 1.31 * ASKED
                      and not _covered(left[1:], g[0]) and _covered(left[:1], g[0]), left)
                check("%s: one circle" % name, len(_r(app)["corrections"][1]["points"]) == 2, left)
            elif what == "larger":
                _click(app, g[0])
                for _ in range(6):
                    app.xdotool("key", "--clearmodifiers", "bracketright")
                app.send("sleep 0.9")
                _settle(app)
                check("%s: it is" % name, _centers(app)[0][2] > 1.2 * both[0][1][0] * SIDE, _centers(app))
                _look(app, check, name, [g])
            else:
                app.send("retouche remove %d" % both[0][0])
                _settle(app)
                left = _centers(app)
                check("%s: the other has its own area" % name, len(left) == 1 and _covered(left, g[1])
                      and not _covered(left, g[0]) and left[0][2] <= 1.31 * ASKED, left)
