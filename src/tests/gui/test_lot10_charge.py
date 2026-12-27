"""lot 10, undone while the thumbnails of the same photos are being made.

Each thumbnail writes the history of its photo again, from its own thread. The
library is not read during the rounds: that would slow the app down.
"""

import importlib.util
import os

import app as gui

_spec = importlib.util.spec_from_file_location("lot10_coller",
                                               os.path.join(gui.HERE, "test_lot10_coller.py"))
_coller = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_coller)

APP = {"pictures": 49}
ROUNDS = int(os.environ.get("APP_GUI_ROUNDS", "40"))


def test_charge(app, check):
    _coller.open_first(app)
    _coller.copy(app, "exp 1 vib 30")
    _coller.choose_all(app)
    app.send("sleep 2")
    _coller.settled(app)
    before = _coller.histories(app)
    wrong = []
    for i in range(ROUNDS):
        app.key("ctrl+shift+v")
        _coller.pasted(app)
        app.send("sleep %.2f" % (0.07 * (i % 8)))
        app.key("ctrl+z")
        app.send("sleep %.2f" % (0.07 * (i % 5)))
        app.key("ctrl+shift+z")
        app.send("sleep %.2f" % (0.07 * (i % 7)))
        app.key("ctrl+z")
        app.send("sleep 0.2")
        if "depuis" in app.send("text app-messages"):
            wrong.append(i)
            _coller.close_messages(app)
    print("  %d rounds of paste, undo, redo, undo on 50 photos" % ROUNDS)
    check.equal("no round says that a photo was changed since", wrong, [])
    app.send("sleep 1")
    _coller.settled(app)
    check.equal("every history as before", _coller.differ(_coller.histories(app), before), [])


def test_jamais_vues(app, check):
    """photos that have no thumbnail yet: darktable writes their first history
    when it makes one, that is not a change"""
    app.quit()
    for i in range(12):
        gui._png(os.path.join(app.photos, "neuve_%02d.png" % i), 300, 200, 100 + i)
    app.start()
    _coller.open_first(app)
    _coller.copy(app, "exp 0.7")
    _coller.choose_all(app)
    app.key("ctrl+shift+v")
    _coller.pasted(app)
    for key in ("ctrl+z", "ctrl+shift+z", "ctrl+z", "ctrl+shift+z"):
        app.key(key)
        app.send("sleep 1.5")
        said = app.send("text app-messages")
        if not check("%s: no photo is said to be changed" % key, "depuis" not in said, said):
            _coller.close_messages(app)
    exposed = _coller.rows(app, "select count(distinct imgid) from history where operation = 'exposure'"
                           " and enabled = 1 and multi_name = 'Lumière'")[0][0]
    check.equal("done again on all", exposed, 62)
