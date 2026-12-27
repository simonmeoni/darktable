"""Lot 5: the top of the panel "Réglages" and its other sections, by hand."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_lot5_reglages import _mean, _photo, _rail, _state, _values  # noqa: E402

SECTIONS = ("lumiere", "courbe", "couleur", "melangeur", "etalonnage", "effets", "detail",
            "optique")


def _only(*shown):
    return {"app/sections/reglages/" + s: "TRUE" if s in shown else "FALSE" for s in SECTIONS}


APP = {"pictures": 2, "height": 1150, "conf": _only("courbe", "melangeur")}


def _fold(app, section):
    x, y, width, height = app.where("app-reglages-" + section)
    app.click(x + 80, y + 20)
    app.send("sleep 0.2")


def _at(app, u, v):
    """a place on the drawing of the curve, both from 0 to 1"""
    x, y, width, height = app.where("app-reglages-dessin")
    return round(x + 7 + u * (width - 14)), round(y + 7 + (1 - v) * (height - 14))


def _channel(app, index):
    x, y, width, height = app.where("app-reglages-canaux")
    app.click(x + width * (index + 0.5) / 4, y + height / 2)


def test_curve(app, check):
    app.send("show photo")
    app.send("tool reglages")
    before = _photo(app, "avant")
    app.capture("courbe-droite")
    app.click(*_at(app, 0.5, 0.7))
    curve = _state(app)["curves"][0]
    check("a click adds a point there", len(curve) == 3 and abs(curve[1][0] - 0.5) < 0.02
          and abs(curve[1][1] - 0.7) < 0.02, curve)
    lighter = _photo(app, "clair")
    check("the photo is lighter", _mean(lighter)[1] > _mean(before)[1] + 5,
          (_mean(before), _mean(lighter)))
    app.send("sleep 0.7")
    app.drag(*_at(app, *curve[1]), *_at(app, 0.4, 0.2), steps=15)
    curve = _state(app)["curves"][0]
    check("the point is dragged", len(curve) == 3 and abs(curve[1][0] - 0.4) < 0.03
          and abs(curve[1][1] - 0.2) < 0.03, curve)
    check("the photo is darker", _mean(_photo(app, "sombre"))[1] < _mean(before)[1] - 5)
    app.capture("courbe")
    app.key("ctrl+z")
    check("one undo for the drag", abs(_state(app)["curves"][0][1][1] - 0.7) < 0.02,
          _state(app)["curves"][0])
    app.send("sleep 0.7")
    app.click(*_at(app, 0.5, 0.7), repeat=2)
    check("a double click removes it", _state(app)["curves"][0] == [[0, 0], [1, 1]],
          _state(app)["curves"][0])
    check("and the photo is the one of before", _photo(app, "apres") == before)
    app.send("sleep 0.7")
    app.click(*_at(app, 1, 1), repeat=2)
    check("the ends stay", len(_state(app)["curves"][0]) == 2, _state(app)["curves"][0])


def test_curve_of_a_channel(app, check):
    before = _mean(_photo(app, "avant-rouge"))
    _channel(app, 1)
    app.click(*_at(app, 0.5, 0.75))
    curves = _state(app)["curves"]
    after = _mean(_photo(app, "rouge"))
    check("only the curve of the red has the point", [len(c) for c in curves] == [2, 3, 2, 2], curves)
    check("there is more red", after[0] - before[0] > 5 and after[0] - before[0] >
          3 * abs(after[2] - before[2]), (before, after))
    app.capture("courbe-rouge")
    app.key("ctrl+z")
    check("undone", len(_state(app)["curves"][1]) == 2)
    _channel(app, 0)


def test_sixteen_points(app, check):
    for i in range(1, 18):
        app.send("sleep 0.5")
        app.click(*_at(app, i / 18, i / 18))
    curve = _state(app)["curves"][0]
    check("16 points, no more", len(curve) == 16, len(curve))
    for _ in range(14):
        app.key("ctrl+z")
    check("each one was an undo step", len(_state(app)["curves"][0]) == 2,
          _state(app)["curves"][0])


def test_mixer(app, check):
    _fold(app, "courbe")
    app.click_on("app-reglages-couleur-5")
    app.drag(*_rail(app, "s", 0.5), *_rail(app, "s", 0.1), steps=10)
    values = _values(app)
    check("the saturation of the blue, no other", values["s5"] < -60
          and sum(1 for k, v in values.items() if v and k[0] in "hsl" and k[1:].isdigit()) == 1,
          values)
    app.capture("melangeur")
    app.click_on("app-reglages-couleur-0")
    app.drag(*_rail(app, "l", 0.5), *_rail(app, "l", 0.8), steps=10)
    values = _values(app)
    check("then the light of the red", values["l0"] > 40 and values["s5"] < -60, values)
    app.click_on("app-reglages-couleur-5")
    app.drag(*_rail(app, "h", 0.5), *_rail(app, "h", 0.6), steps=5)
    check("then the hue of the blue", _values(app)["h5"] > 10)
    app.key("ctrl+z", "ctrl+z", "ctrl+z")
    values = _values(app)
    check("three undo steps", not values["s5"] and not values["l0"] and not values["h5"], values)
    _fold(app, "melangeur")


def test_the_other_sliders(app, check):
    for section, keys in (("etalonnage", ("gh0", "gs0", "gh1", "gs1", "gh2", "gs2")),
                          ("effets", ("tex", "cla", "haz", "vig", "gra")),
                          ("detail", ("net", "bru"))):
        _fold(app, section)
        for key in keys:
            app.drag(*_rail(app, key, 0.5), *_rail(app, key, 0.8), steps=4)
            app.send("sleep 0.3")
        app.capture(section)
        values = _values(app)
        check(section, all(values[key] > 0 for key in keys), {k: values[k] for k in keys})
        app.key(*["ctrl+z"] * len(keys))
        values = _values(app)
        check(section + ", all undone", all(values[key] == 0 for key in keys),
              {k: values[k] for k in keys})
        _fold(app, section)


def test_optics(app, check):
    _fold(app, "optique")
    app.capture("optique")
    before = _photo(app, "corrige")
    app.click_on("app-reglages-len")
    check("the lens is not corrected any more", _values(app)["len"] == 0)
    check("it is seen", _photo(app, "brut") != before)
    app.click_on("app-reglages-fra")
    values = _values(app)
    check("nor the fringes", values["fra"] == 0 and values["len"] == 0)
    app.key("ctrl+z", "ctrl+z")
    values = _values(app)
    check("two undo steps", values["fra"] == 1 and values["len"] == 1, values)
    _fold(app, "optique")


def test_black_and_white(app, check):
    app.send("reglages-set s5 40 sat 20")
    color = _photo(app, "couleurs")
    app.click_on("app-reglages-nb")
    gray = _photo(app, "gris")
    check("no color is left", all(max(p) - min(p) <= 4 for p in gray))
    values = _values(app)
    check("the colors are kept", values["s5"] == 40 and values["sat"] == 20, values)
    app.capture("noir-et-blanc")
    app.click_on("app-reglages-nb")
    check("and come back the same", _photo(app, "couleurs-revenues") == color)
    app.key("ctrl+z", "ctrl+z", "ctrl+z")


def test_profile(app, check):
    before = _photo(app, "neutre")
    x, y, width, height = app.where("app-reglages-prof")
    app.click(x + width / 2, y + height / 2)
    app.send("sleep 0.4")
    app.capture("profils")
    app.click(x + 40, y + height + 60)
    chosen = _values(app)["prof"]
    check("a profile is chosen in the list", chosen > 0, chosen)
    check("the photo changes", _photo(app, "profil") != before)
    app.key("ctrl+z")
    check("undone", _values(app)["prof"] == 0 and _photo(app, "neutre-revenu") == before)


def test_auto(app, check):
    app.send("reglages-set tmp 6000 s1 20 cla 10 exp 3 vib -50")
    # darktable undoes together what was done in half a second
    app.send("sleep 0.7")
    app.click_on("app-reglages-auto")
    app.send("sleep 0.5")
    values = _values(app)
    kept = {k: values[k] for k in ("tmp", "s1", "cla", "sat", "prof", "nb")}
    check("only Lumière and Vibrance move", kept == {"tmp": 6000, "s1": 20, "cla": 10, "sat": 0,
                                                     "prof": 0, "nb": 0}, kept)
    check("from what the photo is, not from the sliders", -1.5 <= values["exp"] <= 1.5
          and values["vib"] >= 0, values)
    app.capture("auto")
    app.send("sleep 0.7")
    app.click_on("app-reglages-auto")
    app.send("sleep 0.5")
    check("twice gives the same", _values(app) == values, _values(app))
    app.key("ctrl+z")
    if _values(app)["exp"] != 3:
        app.key("ctrl+z")
    values = _values(app)
    check("undo gives the sliders back", values["exp"] == 3 and values["vib"] == -50, values)


def test_every_section_has_its_eye(app, check):
    app.send("reglages-set tmp 5100 s1 40 cla 60 exp 0 vib 0")
    before = _photo(app, "oeil-avant")
    x, y, width, height = app.where("app-reglages-melangeur")
    app.click(x + width - 23, y + 20)
    app.move(x - 100, y)
    state = _state(app)
    check("the mixer is off, its values stay", "melangeur" in state["off"]
          and state["values"]["s1"] == 40, (state["off"], state["values"]["s1"]))
    check("it is seen", _photo(app, "oeil") != before)
    app.click(x + width - 23, y + 20)
    check("on again: the same photo", _photo(app, "oeil-apres") == before, _state(app)["off"])
