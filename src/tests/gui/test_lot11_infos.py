"""lot 11, "Infos": the albums of the photo, its title and its keywords."""

import os

APP = {"pictures": 3}


def fill(app, name, text, end="Return"):
    app.click_on(name)
    app.key("ctrl+a", "BackSpace")
    app.xdotool("type", text)
    if end:
        app.key(end)
    app.send("sleep 0.4")


def shown(app):
    return {k: app.send("text app-infos-" + k).strip() for k in ("title", "words", "albums")}


def xmp(app, name):
    app.send("sleep 0.5")
    with open(os.path.join(app.photos, name + ".xmp"), encoding="utf-8") as f:
        return f.read()


def test_fields(app, check):
    app.send("show photo")
    app.send("run suivante")
    app.send("ready")
    app.send("tool infos")
    app.send("sleep 0.3")
    first = app.first = app.state()["title"]
    check.equal("nothing at first", shown(app), {"title": "", "words": "", "albums": "Aucun"})
    fill(app, "app-infos-title", "Mer & sable")
    fill(app, "app-infos-words", "voilier, plage, , voilier,albums|Non,  mer du Nord ")
    check.equal("the keywords are put in order", shown(app)["words"], "mer du Nord, plage, voilier")
    app.capture("rempli")
    text = xmp(app, first)
    check("in the .xmp", "Mer &amp; sable" in text and all("<rdf:li>%s</rdf:li>" % w in text
          for w in ("mer du Nord", "plage", "voilier")) and "albums" not in text, text[:1500])

    app.send("run suivante")
    app.send("ready")
    check.equal("another photo has none", shown(app), {"title": "", "words": "", "albums": "Aucun"})
    fill(app, "app-infos-title", "Sans Entrée", end=None)
    second = app.state()["title"]
    app.send("run precedente")
    app.send("ready")
    check.equal("back", (shown(app)["title"], shown(app)["words"]),
                ("Mer & sable", "mer du Nord, plage, voilier"))
    check("what was typed is kept, on its own photo", "Sans Entr" in xmp(app, second))

    fill(app, "app-infos-words", "plage")
    check("one is taken away", "voilier" not in xmp(app, first))
    app.send("run annuler")
    app.send("sleep 0.5")
    check.equal("undo", shown(app)["words"], "mer du Nord, plage, voilier")
    check("in the .xmp too", "voilier" in xmp(app, first))
    app.send("run retablir")
    app.send("sleep 0.5")
    check.equal("redo", shown(app)["words"], "plage")
    fill(app, "app-infos-title", "Autre", end="Escape")
    check.equal("Escape forgets what was typed", shown(app)["title"], "Mer & sable")


def test_after_a_restart(app, check):
    app.quit()
    app.start()
    app.send("show photo")
    app.send("ready")
    for turn in range(4):
        if app.state()["title"] != app.first:
            app.send("run suivante")
            app.send("ready")
    app.send("tool infos")
    app.send("sleep 0.3")
    check.equal("still there", (shown(app)["title"], shown(app)["words"]), ("Mer & sable", "plage"))
