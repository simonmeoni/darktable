"""Lot 12: Lightroom presets on converted photos, and a conversion that was
changed in darktable."""

import glob
import os
import sqlite3
import struct

import negatifs
from test_lot10_coller import rows
from test_lot12_negatif import _all, _card, _neg, _settle
from test_lot12_suite import _go
from test_lot7_fichiers import PRESETS, presets, read
from test_lot7_grille import done, put
from test_lot7_photo import choose, row

APP = {"pictures": 0, "raw": False}
# Exposure -0.40, a temperature and a tint: all that has to come after
PRESET = "soir.xmp"


def test_open(app, check):
    app.quit()
    for i in range(3):
        negatifs.save(os.path.join(app.photos, "vue_%d.tif" % i),
                      negatifs.srgb(negatifs.negative(negatifs.scene())[0]))
    app.start()
    folder = os.path.join(app.home, "pack")
    os.mkdir(folder)
    with open(os.path.join(folder, PRESET), "w", encoding="utf-8") as f:
        f.write(PRESETS[PRESET])
    read(app, folder)
    app.send("sheet -")
    app.send("show photo")
    app.send("tool reglages")
    for i in range(3):
        _go(app, i)
        _neg(app)
        app.send("negatif-convertir")
        check("photo %d is converted" % i, _settle(app, lambda n: n["converted"])["converted"])


def test_preset_on_the_photo(app, check):
    _go(app, 0)
    app.start_card = _card(app)
    app.send("tool prereglages")
    app.send("ready")
    app.send("sleep 0.5")
    choose(app, row(app, "Soir"))
    app.send("tool reglages")
    app.card = _card(app, "soir")
    app.values = _all(app)["values"]
    check("still converted", _neg(app)["converted"])
    check("darker", app.card[1] < app.start_card[1] - 8, (app.start_card, app.card))
    check("warmer", app.card[0] - app.card[2] > app.start_card[0] - app.start_card[2] + 5,
          (app.start_card, app.card))
    app.capture("soir")
    app.key("ctrl+z")
    back = _card(app)
    check("one undo", max(abs(a - b) for a, b in zip(back, app.start_card)) < 1, back)
    app.key("ctrl+shift+z")


def test_preset_in_the_grid(app, check):
    # on the photo of the grid, that is not open
    _go(app, 1)
    app.send("show grid")
    app.send("sleep 0.6")
    index = presets(app)["names"].index("Soir")
    put(app, index)
    longest, said = done(app)
    check("applied", "1 photo" in said, said)
    app.send("sleep 1")
    app.send("show photo")
    app.send("tool reglages")
    app.send("ready")
    card = _card(app, "soir-grille")
    values = _all(app)["values"]
    check("the same settings", {k: v for k, v in values.items() if v != app.values[k]} == {},
          {k: (v, app.values[k]) for k, v in values.items() if v != app.values[k]})
    check("and the same picture", max(abs(a - b) for a, b in zip(card, app.card)) < 2, (card, app.card))


def test_set_in_darktable(app, check):
    _go(app, 2)
    app.send("reglages-save")
    app.send("sleep 0.5")
    app.quit()
    base = sqlite3.connect(glob.glob(app.home + "/.config/*/library.db")[0])
    imgid, num, blob = base.execute(
        "select h.imgid, h.num, h.op_params from history h join images i on i.id = h.imgid where"
        " i.filename = 'vue_2.tif' and h.operation = 'negadoctor' order by h.num desc").fetchone()
    values = list(struct.unpack("<i18f", blob))
    # paper gloss, further than our slider goes
    values[17] = 0.1
    base.execute("update history set op_params = ? where imgid = ? and num = ?",
                 (struct.pack("<i18f", *values), imgid, num))
    base.commit()
    base.close()
    for path in glob.glob(app.photos + "/*.xmp"):
        os.unlink(path)
    app.start()
    app.send("show photo")
    app.send("tool reglages")
    _go(app, 2)
    n = _neg(app)
    check("it is said", n["elsewhere"] and n["converted"], n)
    app.capture("ailleurs")
    # another tool leaves it alone
    app.send("reglages-set exp 0.5")
    app.send("reglages-save")
    app.send("sleep 0.5")
    kept = rows(app, "select h.op_params from history h join images i on i.id = h.imgid where"
                " i.filename = 'vue_2.tif' and h.operation = 'negadoctor' order by h.num desc")[0][0]
    check("and kept", abs(struct.unpack("<i18f", kept)[17] - 0.1) < 1e-6)
    x, y, width, _ = app.where("app-reglages-negatif")
    for _ in range(2):
        app.click(x + width - 23, y + 20)
        app.move(x - 100, y)
        app.send("ready")
    n = _neg(app)
    check("the eye keeps it too", n["elsewhere"] and not n["off"], n)
    app.send("negatif-set ev 0.5")
    check("a slider takes over", not _neg(app)["elsewhere"], _neg(app))


def _photo(app, name):
    app.send("ready")
    app.move(app.size()[0] // 2, 3)
    app.send("sleep 0.3")
    x, y, width, height = [int(v) for v in app.state()["shown"]]
    # without the messages, that are over its foot
    return app.pixels(name, x + 4, y + 4, width - 8, round(0.9 * height))


def _far(a, b):
    return max(max(abs(p - q) for p, q in zip(s, t)) for s, t in zip(a[::37], b[::37]))


def test_settings_from_before(app, check):
    """what was set on the negative, then the conversion and both ways back"""
    app.quit()
    negatifs.save(os.path.join(app.photos, "avant.tif"),
                  negatifs.srgb(negatifs.negative(negatifs.scene())[0] * 0.5))
    app.start()
    app.send("show photo")
    app.send("tool reglages")
    _go(app, 0)
    check.equal("the new photo", app.state()["title"], "avant.tif")
    plain = _photo(app, "brut")
    app.send("reglages-set exp 0.6 haz 20")
    app.send("sleep 0.6")
    negative = _photo(app, "negatif")
    check("lighter as a negative", sum(map(sum, negative)) > 1.05 * sum(map(sum, plain)))
    app.send("negatif-convertir")
    check("converted", _settle(app, lambda n: n["converted"])["converted"])
    check.equal("the settings are there", [_all(app)["values"][k] for k in ("exp", "haz")], [0.6, 20])
    with_it = _card(app)
    app.send("reglages-set exp 0")
    without = _card(app)
    check("and act on the positive", with_it[1] > without[1] + 8, (without, with_it))
    app.key("ctrl+z")
    app.send("ready")
    app.key("ctrl+z")
    app.send("ready")
    far = _far(_photo(app, "annule"), negative)
    check("undone: the very same negative", far == 0, far)
    app.key("ctrl+shift+z")
    app.send("ready")
    check("redone: the same positive", max(abs(a - b) for a, b in zip(_card(app), with_it)) < 1)
    app.click_on("app-negatif-revenir")
    check("the button too gives that negative", _far(_photo(app, "revenu"), negative) == 0,
          _far(_photo(app, "revenu"), negative))


def test_balance_behind_the_eye(app, check):
    """a temperature given to the negative, the eye closed, does not stay under
    the positive"""
    app.key("ctrl+z")
    before = _card(app)
    x, y, width, _ = app.where("app-reglages-negatif")
    app.click(x + width - 23, y + 20)
    app.move(x - 100, y)
    check("the eye is closed", _neg(app)["off"])
    app.send("reglages-set tmp 9000")
    app.send("ready")
    app.click(x + width - 23, y + 20)
    app.move(x - 100, y)
    check("and open", not _neg(app)["off"])
    now = _card(app)
    check("the same positive", max(abs(a - b) for a, b in zip(before, now)) < 1, (before, now))
    app.click_on("app-negatif-revenir")
    app.send("ready")


def test_crop(app, check):
    """the bare film is looked for in what the crop cuts too"""
    base = None
    app.send("negatif-convertir")
    base = _settle(app, lambda n: n["converted"])["base"]
    app.click_on("app-negatif-revenir")
    app.send("ready")
    app.key("c")
    app.send("sleep 0.6")
    x, y, width, height = app.state()["shown"]
    app.drag(round(x) + 2, round(y) + 2, round(x + 0.2 * width), round(y + 0.2 * height), steps=12)
    app.key("Return")
    app.send("sleep 0.6")
    app.send("ready")
    app.send("tool reglages")
    n = _neg(app)
    app.capture("recadre")
    app.send("negatif-convertir")
    n = _settle(app, lambda n: n["converted"])
    app.capture("recadre-converti")
    check("the same film", max(abs(a / b - 1) for a, b in zip(n["base"], base)) < 0.03
          and not n["doubt"], (base, n))
