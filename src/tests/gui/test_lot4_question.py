"""lot 4, "Quitter ?" while a sheet is open: in front of it, whichever it is,
and the sheet stays as it was."""

from test_lot4_export import messages
from test_lot8_albums import album, new, until
from test_lot8_export import export, fill, text

APP = {"pictures": 40, "raw": False}
SHEETS = ("raccourcis", "planche", "serie", "reprise", "lr", "lr-bilan", "exporter", "importer", "copier")


def working(app):
    """an export that lasts longer than a sheet"""
    if not export(app)["running"]:
        for _ in range(6):
            app.send("export album %d 2" % app.all)
        until(app, lambda a: export(app)["running"])


def front(app):
    """where the question is, None if it is not over a sheet: empty, that place is
    one pixel high"""
    place = app.where("app-messages-front")
    return place if place and place[3] > 1 else None


def bright(app, name, place):
    """the lightest dot there: a text behind the layer of a sheet is dimmed"""
    dots = app.pixels(name, *place)
    return max(sum(dot[:3]) for dot in dots)


def asked(app):
    app.key("ctrl+q")
    until(app, lambda a: front(app), 3)
    app.send("sleep 0.3")


def click(app, from_the_right):
    x, y, width, height = front(app)
    app.click(x + width - from_the_right, y + height // 2)
    app.send("sleep 0.3")


def test_open(app, check):
    app.key("ctrl+a")
    app.wait(lambda s: s["photos"] == 40)
    app.all = album(new(app, "Tout"), "Tout")["id"]


def test_in_front_of_each_sheet(app, check):
    for name in SHEETS:
        working(app)
        app.send("sheet " + name)
        app.send("sleep 0.4")
        check.equal("%s is open" % name, app.state()["sheet"], name)
        asked(app)
        place = front(app)
        check("%s: the question is over it" % name, place)
        if place:
            light = bright(app, "question-" + name, place)
            check("%s: and nothing dims it" % name, light > 600, light)
            click(app, place[2] - 6)
            check("%s: a click on its text changes nothing" % name, front(app) and app.state()["sheet"] == name)
            click(app, 32)
            check("%s: its cross closes it" % name, not front(app))
        check.equal("%s stays" % name, app.state()["sheet"], name)
        app.send("sheet -")
        app.send("sleep 0.2")


def test_what_was_typed_stays(app, check):
    working(app)
    app.send("sheet exporter")
    app.send("sleep 0.4")
    fill(app, "app-exporter-name", "{nom}_typed")
    before = app.where("app-sheet-exporter")
    asked(app)
    click(app, 32)
    check.equal("the field is as it was", text(app, "app-exporter-name"), "{nom}_typed")
    check.equal("and so is the sheet", (app.state()["sheet"], app.where("app-sheet-exporter")), ("exporter", before))


def test_it_follows(app, check):
    """a sheet that is closed or opened does not hide the question"""
    working(app)
    asked(app)
    app.key("Escape")
    app.send("sleep 0.3")
    check.equal("Escape closes the sheet", app.state()["sheet"], "")
    check("the question is still there", "Quitter quand même" in messages(app), messages(app))
    app.send("sheet raccourcis")
    app.send("sleep 0.4")
    check("and goes over the next one", front(app) and "Quitter quand même" in messages(app), front(app))


def test_quit_from_there(app, check):
    app.send("sheet exporter")
    app.send("sleep 0.3")
    working(app)
    asked(app)
    check.equal("the sheet is still open", app.state()["sheet"], "exporter")
    click(app, 110)
    check.equal("Quitter quand même quits", app.process.wait(timeout=60), 0)
    app.empty = True
    app.start()
