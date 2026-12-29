"""the history of the session names what was done to a mask."""

import json
import os

from test_lot6_masques import FIRST, LINEAR, _drag, _slide, _state, _wait  # noqa: F401
from test_lot6_modules import _open

APP = {"pictures": 1}


def _steps(app):
    app.send("ready")
    app.send("sleep 0.4")
    return json.loads(app.send("versions-state"))["steps"]


def test_mask(app, check):
    _open(app, os.path.join(app.photos, "0_essai.png"))
    app.key("m")
    app.send("sleep 0.4")
    _steps(app)
    app.key("l")
    _drag(app, (0.5, 0.2), (0.5, 0.6))
    _wait(app, lambda t: t["masks"])
    check.equal("made", _steps(app)[0], "Masque ajouté")
    _slide(app, "exposition", 0.7)
    check.equal("a slider", _steps(app)[0], "Masque modifié")
    _drag(app, (0.5, 0.2), (0.4, 0.3))
    check.equal("its place", _steps(app)[0], "Masque modifié")
    app.key("BackSpace")
    _wait(app, lambda t: not t["masks"])
    check.equal("removed", _steps(app)[0], "Masque supprimé")
    app.key("ctrl+z")
    app.send("sleep 0.5")
    check.equal("no step more by an undo", _steps(app)[:4],
                ["Masque supprimé", "Masque modifié", "Masque modifié", "Masque ajouté"])
