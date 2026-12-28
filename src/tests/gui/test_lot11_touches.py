"""lot 11, the keys can be changed in the sheet "Raccourcis"."""

APP = {"pictures": 3}


def keys(app, label):
    return [k["keys"] for k in app.state()["keys"] if k["label"] == label][0]


def tip(app, name):
    return app.send("tooltip " + name).strip()


def text(app, name):
    return app.send("text " + name).strip()


def change(app, command, *press):
    app.click_on("app-key-" + command)
    app.send("sleep 0.2")
    if press:
        app.key(*press)
    app.send("sleep 0.2")


def test_change(app, check):
    app.send("show grid")
    app.click_on("app-tool-raccourcis")
    app.send("sleep 0.5")
    check("nothing to put back", not app.where("app-keys-reset"))
    change(app, "reglages")
    check("the sheet asks for a key", "Échap" in text(app, "app-keys-note"), text(app, "app-keys-note"))
    app.capture("attend")
    app.key("Escape")
    app.send("sleep 0.2")
    check.equal("Escape gives up the change, not the sheet", app.state()["sheet"], "raccourcis")
    check.equal("the same key", keys(app, "Réglages"), ["E"])

    change(app, "reglages", "t")
    check("a key in use is refused, and by what", "« Retouche »" in text(app, "app-keys-note"),
          text(app, "app-keys-note"))
    app.key("Tab")
    app.send("sleep 0.2")
    check("Tab too, by its name", "« Tabulation »" in text(app, "app-keys-note"),
          text(app, "app-keys-note"))
    app.key("k")
    app.send("sleep 0.2")
    check.equal("another one is taken at once", keys(app, "Réglages"), ["K"])
    change(app, "avant-apres", "ctrl+shift+b")
    check.equal("with Cmd and Maj", keys(app, "Avant / après"), ["Cmd Maj B"])
    change(app, "masques-pinceau", "s")
    check("the same in one tool", "« Objet »" in text(app, "app-keys-note"), text(app, "app-keys-note"))
    app.key("n")
    change(app, "reperes", "j")
    check.equal("of a tool", keys(app, "Pinceau"), ["N"])
    app.capture("changees")
    app.key("Escape")
    app.send("sleep 0.3")
    check.equal("the sheet closes", app.state()["sheet"], "")


def works(app, check):
    app.send("show photo")
    app.send("ready")
    app.key("m")
    app.send("sleep 0.3")
    app.key("k")
    app.send("sleep 0.3")
    check("K opens the settings", app.where("app-reglages-exp"))
    app.key("m")
    app.send("sleep 0.3")
    app.key("e")
    app.send("sleep 0.3")
    check("E does not any more", not app.where("app-reglages-exp"))
    app.key("ctrl+shift+b")
    app.send("ready")
    check("before and after", app.state()["before_after"])
    app.key("ctrl+shift+b")
    app.send("ready")
    check.equal("the buttons say it", (tip(app, "app-tool-reglages"), tip(app, "app-before-after"),
                                       tip(app, "app-grid")),
                ("Réglages (K)", "Avant / après (Cmd Maj B)", "Grille (G)"))


def test_works(app, check):
    works(app, check)


def test_after_a_restart(app, check):
    app.quit()
    app.start()
    works(app, check)


def test_put_back(app, check):
    app.click_on("app-tool-raccourcis")
    app.send("sleep 0.5")
    app.click_on("app-keys-reset")
    app.send("sleep 0.3")
    check.equal("all as before", (keys(app, "Réglages"), keys(app, "Avant / après"), keys(app, "Pinceau"),
                                  keys(app, "Cacher les repères")), (["E"], ["Y"], ["B"], ["H"]))
    check("no button any more", not app.where("app-keys-reset"))
    app.key("Escape")
    app.send("sleep 0.3")
    app.key("e")
    app.send("sleep 0.3")
    check("E again", app.where("app-reglages-exp"))
    check.equal("and in its tooltip", tip(app, "app-tool-reglages"), "Réglages (E)")
