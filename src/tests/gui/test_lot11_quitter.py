"""lot 11, quitting: from the grid that a photo on the whole screen was left for."""

import time

APP = {"pictures": 5}


def test_quit(app, check):
    codes = []
    for turn in range(24):
        app.send("show photo")
        app.send("ready")
        app.xdotool("key", "f")
        app.xdotool("key", "g")
        time.sleep((0.05, 0.1, 0.4)[turn % 3])
        codes.append(app.quit())
        app.start()
    check.equal("each end is clean", codes, [0] * 24)
