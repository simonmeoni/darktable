"""lot 7, a preset of the app in the import sheet."""

import os
import shutil

import app as gui
from test_lot9_surete import go, make, open_source, rows, settled, to

APP = {"pictures": 0, "raw": False, "empty": True}


def test_arrival(app, check):
    card = make(app, "PRESET", ["DCIM/1/P1.PNG"], 80)
    for name in ("Q1.CR2", "Q2.CR2"):
        shutil.copy(gui.RAW, os.path.join(card, "DCIM", "1", name))
    # like the import of every day: a file that is a photo by its name only
    with open(os.path.join(card, "DCIM", "1", "Q3.CR2"), "wb") as f:
        f.write(open(gui.RAW, "rb").read(60000))
    open_source(app, card, 4)
    to(app, "arrivee")
    app.click_on("app-import-preset")
    app.send("sleep 0.3")
    app.capture("liste")
    # after "Aucun": "Neutre doux", "Contraste franc"
    app.key("Down", "Down", "Return")
    app.send("sleep 0.3")
    state = go(app)
    app.capture("fini")
    check.equal("all of them came", state["done"], 4)
    check("the one without the preset is said", "1 photo est arrivée sans le préréglage" in state["text"]
          and state["detail"] == "Q3.CR2 : illisible, sans le préréglage", state)
    app.click_on("app-import-go")
    app.send("ready")
    after = settled(app)
    ours = ("select i.filename, count(*) from history h join images i on i.id = h.imgid"
            " where h.multi_name in ('Lumière', 'Couleur', 'Effets') and h.enabled = 1"
            " group by 1 order by 1")
    found = [r[0] for r in rows(app, ours)]
    check.equal("the settings are on those that can be read", found, ["P1.PNG", "Q1.CR2", "Q2.CR2"])
    app.key("ctrl+z")
    app.send("ready")
    settled(app)
    check.equal("one undo for all", rows(app, ours), [])
    app.key("ctrl+shift+z")
    app.send("ready")
    check("and redo", settled(app) == after)
