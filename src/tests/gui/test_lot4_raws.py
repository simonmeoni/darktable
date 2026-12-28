"""lot 4, the dust of the sensor on raws, that are developed one after the other.
DARKTABLE_DUSTY_RAW: a raw with dust, as there is none among the test images."""

import importlib.util
import os
import shutil
import time

import app as gui

_spec = importlib.util.spec_from_file_location("lot4_serie", os.path.join(gui.HERE, "test_lot4_serie.py"))
_serie = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_serie)

APP = dict(pictures=0, raw=False)
MORE = 8


def test_series(app, check):
    dusty = os.environ.get("DARKTABLE_DUSTY_RAW")
    if not dusty:
        print("  not run: DARKTABLE_DUSTY_RAW is not set")
        return
    app.quit()
    kind = os.path.splitext(dusty)[1].lower()
    first, names = "a_raw" + kind, ["b_raw_%d%s" % (i, kind) for i in range(MORE)]
    shutil.copy(dusty, os.path.join(app.photos, first))
    for name in names:
        os.link(os.path.join(app.photos, first), os.path.join(app.photos, name))
    app.start()
    app.send("show photo")
    app.send("ready")
    _serie.go(app, first)
    _serie.open_section(app)
    app.click_on("app-revue-search")
    _serie.idle(app)
    shown = _serie.revue(app)["shown"]
    check("something is found", shown, shown)
    _serie.bottom(app)
    app.click_on("app-revue-correct")
    _serie.idle(app)
    _serie.settle(app)
    made = _serie.corrections(app)
    _serie.bottom(app)
    app.click_on("app-revue-series")
    app.wait(lambda s: s["sheet"] == "serie")
    check.equal("the others", _serie.series(app)["chosen"], MORE)
    start, slow = time.time(), []
    _serie.prepare(app, slow)
    print("  %d places on %d raws prepared in %.1f s, the slowest answer of the window %.0f ms"
          % (made, MORE, time.time() - start, slow[0] * 1e3))
    check("the window answers meanwhile", slow[0] < 0.5, slow)
    app.send("sleep 0.5")
    app.capture("controle")
    kept = _serie.revue(app, "planche")["count"]
    start = time.time()
    app.click_on("app-planche-keep")
    check("it ends", _serie.ended(app))
    print("  corrected in %.1f s" % (time.time() - start))
    check.equal("the shapes", sum(_serie.count(_serie.shapes(app, n)) for n in names), kept)
    app.send("sleep 1")
    _serie.settled(app)
    original = os.environ.get("DARKTABLE_580")
    if original:
        ours = _serie.developed(app, names[0])
        check("darktable 5.8.0 gives the same export", _serie.developed(app, names[0], original) == ours)
