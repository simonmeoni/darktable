"""the photo changes while a second instance of a module has the focus"""

APP = {"pictures": 3, "raw": True}
STEPS = 30
NAMES = ("exp", "sh", "hl", "con", "vib")


def test_photo_after_undo(app, check):
    app.send("show photo")
    app.send("tool reglages")
    app.send("ready")
    for i in range(STEPS):
        name = NAMES[i % len(NAMES)]
        app.send("reglages-set %s %s" % (name, 0.02 * (i + 1) if name == "exp" else i + 3))
        # one step of the undo each
        app.send("sleep 0.3")
    app.send("sleep 1")
    done = app.state()["history"]
    for _ in range(STEPS):
        app.key("ctrl+z")
    app.send("ready")
    undone = app.state()["history"]
    check("the undo takes modules away", undone < done, (undone, done))
    for _ in range(STEPS):
        app.key("ctrl+shift+z")
    app.send("ready")
    check.equal("the redo gives them back", app.state()["history"], done)
    turns = 0
    try:
        for turns in range(1, 16):
            app.key("Right")
            app.send("sleep 0.3")
            app.key("Left")
            app.send("sleep 0.3")
    except (OSError, RuntimeError) as error:
        check("the app is still there after going to and fro", False, (turns, str(error)))
        return
    check("the app is still there after going to and fro", True)
