"""lot 11, the view of a straightened photo: a place that cannot be computed
while the photo changes must not stay, it hides the photo for good."""

import random
import time

APP = {"pictures": 4}


def test_place(app, check):
    app.send("show photo")
    app.send("ready")
    app.send("tool recadrer")
    for turn in range(4):
        app.send("sleep 0.4")
        x, y, width, _ = app.where("app-recadrer-redresser")
        app.click(x + width - 14, y + 10)
        app.send("sleep 0.3")
        app.key("ctrl+a")
        app.xdotool("type", "5")
        app.key("Return")
        app.send("sleep 0.7")
        app.send("ready")
        app.send("run suivante")
        app.send("ready")
    app.send("tool infos")
    app.send("ready")
    check.equal("in the photo", app.state()["view"], "photo")
    choose = random.Random(11)
    lost = []
    for turn in range(120):
        app.xdotool("key", "Left" if turn % 6 < 3 else "Right")
        time.sleep(choose.uniform(0, 0.12))
        # from elsewhere each time: two at one place would be a double click
        x = 500 + 40 * (turn % 7)
        app.drag(x, 400, x + 90, 460, steps=4)
        # not a number that JSON knows
        if "nan" in app.send("state").split('"names"')[0]:
            lost.append(turn)
    check.equal("the photo always has a place", lost, [])
    app.send("ready")
    check("and is seen", app.state()["shown"][2] > 100, app.state()["shown"])
    with open(app.log.name, errors="replace") as f:
        check.equal("GTK could draw it all the time", f.read().count("invalid matrix"), 0)
