""""Tout réinitialiser" has its place at the bottom of the panel, and can be
taken back."""

from test_lot4_chercher import corrections, settle

APP = dict(pictures=2, raw=False)


def _click(app, u, v):
    app.click(*app.on_photo(u, v))
    settle(app)


def _said(app):
    return app.send("text app-messages")


def test_place(app, check):
    app.send("show photo")
    app.send("ready")
    app.key("t")
    settle(app)
    app.send("sleep 0.4")
    before = app.where("app-retouche-reset")
    tiles = app.where("app-retouche-tiles")
    check("there from the start", before)
    app.click_on("app-retouche-reset")
    app.send("sleep 0.3")
    check("nothing to do yet, nothing said", "Correction" not in _said(app), _said(app))
    for u in (0.3, 0.5, 0.7):
        _click(app, u, 0.5)
    check.equal("three corrections", corrections(app), 3)
    app.key("Escape")
    app.move(1300, 500)
    app.send("sleep 0.4")
    app.capture("trois")
    now = app.where("app-retouche-reset")
    check.equal("it did not move", now, before)
    check("under all the rest", now[1] > tiles[1] + 300, (now, tiles))


def test_undo(app, check):
    app.click_on("app-retouche-reset")
    settle(app)
    app.send("sleep 0.4")
    app.capture("message")
    check.equal("all gone", corrections(app), 0)
    check("it says so", "3 corrections supprimées" in _said(app), _said(app))
    app.click_on("app-message-button")
    settle(app)
    app.send("sleep 0.5")
    check.equal("they are back", corrections(app), 3)
    check("the message is over", "supprimées" not in _said(app), _said(app))


def test_another_step(app, check):
    app.click_on("app-retouche-reset")
    settle(app)
    app.send("sleep 0.4")
    _click(app, 0.4, 0.3)
    app.send("sleep 0.5")
    check("another step: nothing to take back any more", "supprimées" not in _said(app), _said(app))
    check.equal("its correction is there", corrections(app), 1)
    app.click_on("app-retouche-reset")
    settle(app)
    app.send("sleep 0.4")
    check("one", "Correction supprimée" in _said(app), _said(app))
    app.send("run suivante")
    app.send("ready")
    app.send("sleep 0.5")
    check("another photo: the same", "supprimée" not in _said(app), _said(app))


def test_a_note_in_between(app, check):
    _click(app, 0.6, 0.6)
    check.equal("a correction", corrections(app), 1)
    app.click_on("app-retouche-reset")
    settle(app)
    app.send("sleep 0.4")
    app.key("3")
    app.send("sleep 0.3")
    check.equal("noted", app.state()["stars"], 3)
    app.click_on("app-message-button")
    settle(app)
    app.send("sleep 0.4")
    check.equal("the note is not what is undone", app.state()["stars"], 3)
    check.equal("nothing else moved", corrections(app), 0)
    check("it says why", "pas à pas" in _said(app), _said(app))
