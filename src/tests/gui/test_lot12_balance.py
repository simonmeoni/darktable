"""Lot 12: the white balance set on the scan before its conversion comes back
with the negative, on a TIFF and on a raw."""

import glob
import os
import sqlite3
import struct

import negatifs
from test_lot10_coller import choose_all, pasted, rows, versions
from test_lot12_ailleurs import _far, _photo
from test_lot12_negatif import _all, _neg, _settle
from test_lot12_suite import _fold

APP = {"pictures": 0, "raw": True}


def _go(app, name):
    app.send("ready")
    for _ in range(8):
        if app.state()["title"] == name:
            break
        app.key("Right")
        app.send("ready")
    else:
        for _ in range(8):
            app.key("Left")
            app.send("ready")
            if app.state()["title"] == name:
                break
    _neg(app)


def _eye(app, section):
    x, y, width, _ = app.where("app-reglages-" + section)
    app.click(x + width - 23, y + 20)
    app.move(x - 100, y)
    app.send("sleep 0.6")
    app.send("ready")


def _convert(app):
    app.send("negatif-convertir")
    return _settle(app, lambda n: n["converted"])


def _revert(app):
    app.click_on("app-negatif-revenir")
    app.send("sleep 0.6")
    app.send("ready")


def _balance(app):
    values = _all(app)["values"]
    return values["tmp"], values["tin"]


def _start(app):
    app.start()
    app.send("show photo")
    app.send("tool reglages")
    app.send("ready")


def test_open(app, check):
    app.quit()
    for name in ("a.tif", "b.tif"):
        negatifs.save(os.path.join(app.photos, name), negatifs.srgb(negatifs.negative(negatifs.scene())[0]))
    _start(app)
    app.raws = [name for name in os.listdir(app.photos) if name.endswith(".cr2")]
    check("a raw is there", len(app.raws) == 1, app.raws)


def test_back(app, check):
    for name in ("a.tif", app.raws[0]):
        _go(app, name)
        check.equal("the photo", app.state()["title"], name)
        app.send("reglages-set tmp 7500 tin 12")
        app.send("sleep 0.6")
        balance, negative = _balance(app), _photo(app, "avant")
        _convert(app)
        neutral = _balance(app)
        check("the positive has a balance of its own", neutral != balance, neutral)
        app.send("reglages-set tmp 6000")
        app.send("sleep 0.6")
        positive = _photo(app, "positif")
        _eye(app, "negatif")
        check.equal(name + ": the eye shows that negative", _balance(app), balance)
        check("its very pixels", _far(_photo(app, "oeil"), negative) == 0, _far(_photo(app, "oeil"), negative))
        _eye(app, "negatif")
        check("the same positive again", _far(_photo(app, "positif2"), positive) == 0,
              _far(_photo(app, "positif2"), positive))
        _revert(app)
        check.equal(name + ": the button gives it back", _balance(app), balance)
        check("with its pixels", _far(_photo(app, "revenu"), negative) == 0,
              _far(_photo(app, "revenu"), negative))
        app.key("ctrl+z")
        app.send("ready")
        check("one undo: the positive", _far(_photo(app, "annule"), positive) == 0)
        app.key("ctrl+shift+z")
        app.send("ready")
        check.equal("and redone", _balance(app), balance)


def test_closed_section(app, check):
    """the eye of the color section is closed when it is converted"""
    for name in ("a.tif", app.raws[0]):
        _go(app, name)
        app.send("reglages-set tmp 8000 vib 20")
        app.send("sleep 0.6")
        balance, seen = _balance(app), _photo(app, "ouvert")
        _eye(app, "couleur")
        closed = _photo(app, "ferme")
        _convert(app)
        app.send("reglages-set exp 0.2")
        app.send("reglages-set exp 0")
        app.send("sleep 0.6")
        _revert(app)
        check(name + ": still closed", _far(_photo(app, "ferme2"), closed) == 0,
              _far(_photo(app, "ferme2"), closed))
        _eye(app, "couleur")
        check.equal("what it kept", _balance(app), balance)
        check("to the pixel", _far(_photo(app, "ouvert2"), seen) == 0,
              _far(_photo(app, "ouvert2"), seen))
        # opened on the positive: it is open on the negative too
        _eye(app, "couleur")
        _convert(app)
        _fold(app)
        _eye(app, "couleur")
        check("open on the positive", "couleur" not in _all(app)["off"], _all(app)["off"])
        _fold(app)
        _revert(app)
        check.equal("opened meanwhile", _balance(app), balance)
        check("the same picture", _far(_photo(app, "ouvert3"), seen) == 0,
              _far(_photo(app, "ouvert3"), seen))


def test_restart(app, check):
    app.balances, app.pictures_before = {}, {}
    for name in ("a.tif", app.raws[0]):
        _go(app, name)
        app.send("reglages-set tmp 7300 vib 0")
        app.send("sleep 0.6")
        app.balances[name], app.pictures_before[name] = _balance(app), _photo(app, "avant")
        _convert(app)
    app.send("reglages-save")
    app.send("sleep 0.5")
    app.quit()
    _start(app)
    for name in ("a.tif", app.raws[0]):
        _go(app, name)
        check("converted", _neg(app)["converted"])
        _revert(app)
        check.equal(name + ": after a restart", _balance(app), app.balances[name])
        far = _far(_photo(app, "apres"), app.pictures_before[name])
        check("the same picture", far == 0, far)


def test_paste(app, check):
    """each photo keeps the balance it had as a negative"""
    _go(app, "b.tif")
    app.send("reglages-set tmp 5000 tin -8")
    app.send("sleep 0.6")
    own = _balance(app)
    _go(app, app.raws[0])
    raw = _balance(app)
    _go(app, "a.tif")
    _convert(app)
    app.key("ctrl+shift+c")
    app.wait(lambda s: s["sheet"] == "copier", 20)
    check.equal("the negative alone", versions(app)["copy_chosen"], ["Négatif"])
    app.key("Return")
    app.wait(lambda s: not s["sheet"])
    for name in ("b.tif", app.raws[0]):
        _go(app, name)
        app.key("ctrl+shift+v")
        _settle(app, lambda n: n["converted"])
        app.send("sleep 0.6")
        _revert(app)
        check.equal("pasted on %s, open" % name, _balance(app), own if name == "b.tif" else raw)
    choose_all(app)
    app.key("ctrl+shift+v")
    app.send("sleep 0.5")
    pasted(app)
    app.send("sleep 1")
    app.send("show photo")
    app.send("tool reglages")
    for name in ("b.tif", app.raws[0]):
        _go(app, name)
        check("pasted in the grid", _neg(app)["converted"])
        _revert(app)
        check.equal("pasted on %s, in the grid" % name, _balance(app),
                    own if name == "b.tif" else raw)


def test_version(app, check):
    """a version saved converted gives the balance back too"""
    for name in ("a.tif", app.raws[0]):
        _go(app, name)
        if _neg(app)["converted"]:
            _revert(app)
        app.send("reglages-set tmp 7100 tin 5")
        app.send("sleep 0.6")
        balance = _balance(app)
        _convert(app)
        app.send("tool versions")
        app.send("ready")
        app.click_on("app-version-enregistrer")
        app.send("sleep 0.6")
        app.send("tool reglages")
        app.send("ready")
        _revert(app)
        app.send("reglages-set tmp 4000 tin 0")
        app.send("sleep 0.6")
        app.send("tool versions")
        app.send("ready")
        app.click_on("app-version-revenir-0")
        app.send("sleep 0.6")
        app.send("tool reglages")
        app.send("ready")
        check("the version is converted", _neg(app)["converted"])
        _revert(app)
        check.equal(name + ": back from the version", _balance(app), balance)


CALIBRATION = ("select h.num, h.enabled, h.op_params, h.imgid from history h join images i on i.id = h.imgid"
               " where i.filename = 'b.tif' and h.operation = 'channelmixerrgb'"
               " and h.multi_name = 'Couleur' order by h.num desc")


def test_calibration_already_there(app, check):
    """what darktable set in it is not ours: it goes through a conversion"""
    _go(app, "b.tif")
    if _neg(app)["converted"]:
        _revert(app)
    app.send("reglages-set tmp 7500 tin 0")
    app.send("sleep 0.6")
    _convert(app)
    _revert(app)
    app.send("reglages-save")
    app.send("sleep 0.5")
    app.quit()
    base = sqlite3.connect(glob.glob(app.home + "/.config/*/library.db")[0])
    num, _, blob, imgid = base.execute(CALIBRATION).fetchone()
    values = list(struct.unpack("<24f10i4f3i8f", blob))
    # the gamut compression, and a cone that takes from another
    values[37], values[1] = 1.48, 0.05
    base.execute("update history set op_params = ?, enabled = 1 where imgid = ? and num = ?",
                 (struct.pack("<24f10i4f3i8f", *values), imgid, num))
    base.commit()
    base.close()
    for path in glob.glob(app.photos + "/b*.xmp"):
        os.unlink(path)
    _start(app)
    _go(app, "b.tif")
    before = _photo(app, "calibre")
    for eye in (False, True):
        _convert(app)
        if eye:
            _eye(app, "negatif")
            _eye(app, "negatif")
        _revert(app)
        app.send("reglages-save")
        app.send("sleep 0.5")
        _, enabled, blob, _ = rows(app, CALIBRATION)[0]
        now = struct.unpack("<24f10i4f3i8f", blob)
        changed = [(i, a, b) for i, (a, b) in enumerate(zip(values, now)) if abs(a - b) > 1e-6]
        check("the calibration is as it was", not changed and enabled, (changed, enabled))
        check.equal("the balance too", _balance(app)[0], 7500)
        check("the same picture", _far(_photo(app, "calibre2"), before) == 0, _far(_photo(app, "calibre2"), before))
