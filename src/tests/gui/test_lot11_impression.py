"""lot 11: "Quitter quand même" while a photo is printed. Needs a cupsd, see
test_lot8_impression.py."""

import os
import time

from test_lot8_impression import Cups, open_print, printing, tmp_files
from test_lot8_albums import pick

APP = {"pictures": 1}


def test_quit_all_the_same(app, check):
    cups = Cups(app)
    if not cups.can_run():
        print("      skipped: no cupsd, see CUPS_ROOT")
        return check("nothing to do", True)
    cups.start()
    cups.add("Bureau")
    os.environ["CUPS_SERVER"] = cups.socket
    app.quit()
    before = tmp_files()
    app.start()
    app.send("show grid")
    app.send("sleep 1")
    pick(app, 0)
    open_print(app)
    app.click_on("app-imprimer-go")
    app.xdotool("key", "ctrl+q")
    end = time.time() + 5
    while "pas finie" not in app.send("text app-messages") and time.time() < end:
        time.sleep(0.05)
    check.equal("it is still computed", printing(app)["printing"], 1)
    app.click_on("app-message-button")
    check.equal("the app quits", app.process.wait(timeout=60), 0)
    time.sleep(1)
    check.equal("nothing went to the printer", cups.jobs(), [])
    check.equal("no file is left", tmp_files() - before, set())
    cups.stop()
    del os.environ["CUPS_SERVER"]
    app.start()
