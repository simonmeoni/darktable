"""lot 11, "Infos": the albums of the photo, its title and its keywords."""

import glob
import os
import sqlite3
from xml.sax.saxutils import escape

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


SIDECAR = """<?xml version="1.0" encoding="UTF-8"?>
<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
<rdf:Description rdf:about="" xmlns:dc="http://purl.org/dc/elements/1.1/"
 xmlns:darktable="http://darktable.sf.net/" xmlns:lr="http://ns.adobe.com/lightroom/1.0/"
 darktable:xmp_version="5" darktable:raw_params="0" darktable:auto_presets_applied="1"
 darktable:history_end="0" darktable:iop_order_version="5">
<dc:title><rdf:Alt><rdf:li xml:lang="x-default">%s</rdf:li></rdf:Alt></dc:title>
<dc:subject><rdf:Bag>%s</rdf:Bag></dc:subject>
<lr:hierarchicalSubject><rdf:Bag>%s</rdf:Bag></lr:hierarchicalSubject>
<darktable:history><rdf:Seq/></darktable:history></rdf:Description></rdf:RDF></x:xmpmeta>"""
MANY = ["Lieux|Europe|France|Bretagne|plage %03d" % i for i in range(60)]
ODD = [" devant", "Paris, France", "a,b", "albumsX", "mer", "mer, plage", "Mer", "albums|Eté"]
LONG = "Titre " * 300 + "fin"


def library(app, sql, *values):
    path = glob.glob(app.home + "/.config/*/library.db")[0]
    base = sqlite3.connect(path, timeout=20)
    base.execute("attach ? as data", (os.path.join(os.path.dirname(path), "data.db"),))
    found = base.execute(sql, values).fetchall()
    base.commit()
    base.close()
    return found


def held(app, name):
    """the title and the keywords of a photo, in the library"""
    tags = library(app, "select t.name from tagged_images i join images m on m.id = i.imgid"
                        " join data.tags t on t.id = i.tagid where m.filename = ?", name)
    title = library(app, "select value from meta_data d join images m on m.id = d.id"
                         " where m.filename = ? and key = 2", name)
    return sorted(t[0] for t in tags), title


def test_only_what_is_typed(app, check):
    """keywords of another program: too long, with commas or spaces, or internal"""
    app.quit()
    config = glob.glob(app.home + "/.config/*/library.db")[0]
    for path in glob.glob(config + "*"):
        os.unlink(path)
    names = sorted(n for n in os.listdir(app.photos) if n.endswith(".png"))[:2]
    for name in names:
        tags = "".join("<rdf:li>%s</rdf:li>" % escape(t) for t in MANY)
        with open(os.path.join(app.photos, name + ".xmp"), "w", encoding="utf-8") as f:
            f.write(SIDECAR % (LONG, tags, tags))
    app.start()
    app.send("sleep 3")
    # reading a sidecar cuts at the commas: those come from the library alone
    for tag in ODD:
        library(app, "insert into data.tags (name) select ? where not exists"
                     " (select 1 from data.tags where name = ?)", tag, tag)
        library(app, "insert into tagged_images (imgid, tagid, position)"
                     " select m.id, t.id, 0 from images m, data.tags t where t.name = ?", tag)
    before = {name: held(app, name) for name in names}
    check("the photo has them all", set(before[names[0]][0]) >= set(MANY + ODD)
          and before[names[0]][1] == [(LONG,)], str(before[names[0]])[:600])

    app.send("show photo")
    app.send("ready")
    app.send("tool infos")
    app.send("sleep 0.5")
    for turn in range(4):
        app.click_on("app-infos-words")
        app.send("run suivante")
        app.send("ready")
        app.send("sleep 0.5")
        app.click_on("app-infos-title")
        app.send("sleep 0.3")
    for name in names:
        check("looking changes nothing: " + name, held(app, name) == before[name],
              sorted(set(before[name][0]) ^ set(held(app, name)[0]))[:9])

    for turn in range(2):
        app.send("run precedente")
        app.send("ready")
        app.send("sleep 0.3")
    check.equal("back on the first photo", app.state()["title"], names[0])
    tags, title = before[names[0]]
    app.click_on("app-infos-words")
    app.key("End")
    app.xdotool("type", ", phare, albums|Non")
    app.key("Return")
    app.send("sleep 0.5")
    check.equal("one word typed adds one", held(app, names[0]), (sorted(tags + ["phare"]), title))
    app.click_on("app-infos-title")
    app.key("End")
    app.xdotool("type", " vue")
    app.key("Return")
    app.send("sleep 0.5")
    check.equal("the title alone", held(app, names[0]),
                (sorted(tags + ["phare"]), [(LONG + " vue",)]))
    app.send("run annuler")
    app.send("sleep 0.5")
    app.send("run annuler")
    app.send("sleep 0.5")
    check.equal("undone, all is as before", held(app, names[0]), before[names[0]])

    app.click_on("app-infos-words")
    app.key("ctrl+a", "BackSpace")
    app.xdotool("type", "a, b, mer, Paris, France, plus")
    app.key("Return")
    app.send("sleep 0.5")
    check.equal("those with a comma stay whole", held(app, names[0])[0],
                sorted(["a,b", "mer", "Paris, France", "plus"]
                       + [t for t in tags if t.startswith(("darktable|", "albums|"))]))
    app.send("run annuler")
    app.send("sleep 0.5")
    check.equal("undone in one step", held(app, names[0]), before[names[0]])
