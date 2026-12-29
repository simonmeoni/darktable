"""the sheet of the keys: no line twice, one heading by screen."""

APP = {"pictures": 2, "raw": False}


def test_lines(app, check):
    app.send("show grid")
    app.click_on("app-tool-raccourcis")
    app.send("sleep 0.5")
    app.capture("touches")
    lines = [(k.get("group"), k["label"]) for k in app.state()["keys"]]
    check.equal("no line twice", sorted(k for k in set(lines) if lines.count(k) > 1), [])
    labels = [k[1] for k in lines]
    check.equal("nor the same words for two things", sorted(k for k in set(labels) if labels.count(k) > 1), [])
    keys = [(k.get("group"), one) for k in app.state()["keys"] for one in k["keys"]]
    check.equal("nor a key twice in a screen", sorted(k for k in set(keys) if keys.count(k) > 1), [])
    said = app.send("text app-keys")
    check("the headings", all(t in said for t in ("Partout", "Grille", "Retouche", "Revue", "Masques")), said[:300])
