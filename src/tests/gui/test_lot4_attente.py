"""a paste of settings and a preset of the grid never write the same photos at
once: the second to begin is refused, and says why."""

import importlib.util
import os

import app as gui

_spec = importlib.util.spec_from_file_location("lot10_coller",
                                               os.path.join(gui.HERE, "test_lot10_coller.py"))
_coller = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_coller)

APP = {"pictures": 0}


def test_each_waits_for_the_other(app, check):
    app.quit()
    first = os.path.join(app.photos, "a_raw.cr2")
    for i in range(39):
        os.link(first, os.path.join(app.photos, "b_raw_%02d.cr2" % i))
    app.start()
    _coller.open_first(app)
    _coller.copy(app, "exp 1")
    _coller.choose_all(app)
    app.send("sleep 1")

    app.key("ctrl+shift+v")
    check("a paste runs", _coller.versions(app)["pasting"])
    app.click_on("app-selection-preset")
    app.send("sleep 0.3")
    app.click_on("app-preset-menu-0")
    said = app.send("text app-messages")
    check("the preset waits", "Attends la fin du collage" in said, said)
    check("it did not begin", "Préréglage" not in said, said)
    check("during the paste", _coller.versions(app)["pasting"])
    _coller.pasted(app)
    _coller.close_messages(app)

    app.click_on("app-selection-preset")
    app.send("sleep 0.6")
    app.click_on("app-preset-menu-0")
    app.key("ctrl+shift+v")
    said = app.send("text app-messages")
    check("the paste waits", "Attends la fin du préréglage" in said, said)
    check("it did not begin", not _coller.versions(app)["pasting"])
    app.click_on("app-stop")
    app.send("sleep 3")
    app.key("ctrl+shift+v")
    check("once the preset is stopped, it may", _coller.versions(app)["pasting"],
          app.send("text app-messages"))
    _coller.pasted(app)
