"""lot 7, folders of Lightroom with photos that have settings already, here or
in their pixels, taken over again after an undo, or that cannot be written to."""

import json
import os
import re
import shutil
import subprocess

import app as gui
from test_lot7_reprise import APP, HISTORY, SETTINGS, SPOTS, files, jpeg, packet, resume, rows

APP = APP
OPS = ("select operation, enabled, multi_name, op_params from history h join images i on i.id = h.imgid"
       " where i.filename = '%s' order by num")


def folder(app, name, count=0, settings=SETTINGS[0]):
    """count raws, each with its .xmp of Lightroom"""
    top = os.path.join(app.home, name)
    os.mkdir(top)
    for i in range(count):
        shutil.copy(gui.RAW, os.path.join(top, "%s%d.CR2" % (name[0], i)))
        with open(os.path.join(top, "%s%d.xmp" % (name[0], i)), "w") as f:
            f.write(packet(settings, "CR2"))
    return top


def same(a, b):
    """bytes and date, to the microsecond"""
    return a[0] == b[0] and a[1] // 1000 == b[1] // 1000


def status(said):
    return {p["name"]: p["status"] for p in said["photos"]}


def ours(app, name):
    """the operations put by the take-over"""
    return [r[0] for r in rows(app, OPS % name) if r[1] and r[2] in ("Lumière", "Couleur")]


def test_edited(app, check):
    """edited with darktable, with a library that is not this one"""
    there = folder(app, "Avant", 1)
    with open(os.path.join(there, "A0.xmp"), "w") as f:
        f.write(packet({"Vibrance": "+20"}, "CR2", {}, SPOTS))
    resume(app, there)
    edited = os.path.join(there, "A0.CR2.xmp")
    for _ in range(20):
        if os.path.exists(edited) and "retouch" in open(edited).read():
            break
        app.send("sleep 0.5")
    top = folder(app, "Edite", 3)
    shutil.copy(edited, os.path.join(top, "E0.CR2.xmp"))
    shutil.copy(edited, os.path.join(top, "E0_01.CR2.xmp"))
    # darktable's, of a photo that nobody has touched
    with open(edited) as f:
        text = f.read()
    a, b = text.index("<darktable:history>"), text.index("</darktable:history>")
    with open(os.path.join(top, "E1.CR2.xmp"), "w") as f:
        f.write(text[:a] + "<darktable:history>\n    <rdf:Seq/>\n   " + text[b:])
    before = files(top)
    said = resume(app, top)
    app.send("sleep 3")
    app.capture("deja")
    now = files(top)
    check("the settings made here are kept, the others come",
          status(said) == {"E0.CR2": 2, "E1.CR2": 0, "E2.CR2": 0}, status(said))
    check("not a byte nor the date of its .xmp has changed", same(now["E0.CR2.xmp"], before["E0.CR2.xmp"]),
          (now["E0.CR2.xmp"], before["E0.CR2.xmp"]))
    check("nor that of its version", same(now["E0_01.CR2.xmp"], before["E0_01.CR2.xmp"]))
    ops = rows(app, OPS % "E0.CR2")
    check("its retouch is there, nothing of Lightroom",
          "retouch" in [o[0] for o in ops] and set(ours(app, "E0.CR2")) == {"colorbalancergb"}, [o[:3] for o in ops])
    check("the untouched one has those of Lightroom", ours(app, "E1.CR2"))
    check("it is said", "1 photo" in said.get("said", "") and "gardés" in said.get("said", ""),
          said.get("said"))
    albums = rows(app, "select count(*) from tagged_images i join data.tags t on t.id = i.tagid"
                       " where t.name = 'albums|Edite'")
    check("the three are in the album", albums[0][0] >= 3, albums)
    said = resume(app, top)
    app.send("sleep 3")
    check("again: all are kept", set(status(said).values()) == {2}, status(said))
    check("and still the same .xmp", same(files(top)["E0.CR2.xmp"], before["E0.CR2.xmp"]))


def test_damaged(app, check):
    """a .xmp of darktable that cannot be read is not written over"""
    text = open(os.path.join(app.home, "Avant", "A0.CR2.xmp")).read()
    top = folder(app, "Troue", 5)
    contents = {0: text[:len(text) // 2],        # cut
                1: text[:120],                   # before its first name space
                2: "",                           # as if there were none
                # of a darktable to come
                3: re.sub(r'(darktable:xmp_version=")\d+', r'\g<1>99', text)}
    for i, content in contents.items():
        with open(os.path.join(top, "T%d.CR2.xmp" % i), "w") as f:
            f.write(content)
    # the version has the work, not the photo
    shutil.copy(os.path.join(app.home, "Avant", "A0.CR2.xmp"), os.path.join(top, "T4_01.CR2.xmp"))
    before = files(top)
    said = resume(app, top)
    app.send("sleep 3")
    app.capture("abime")
    now = files(top)
    for i in (0, 1, 3, 4):
        name = "T%d%s.CR2.xmp" % (i, "_01" if i == 4 else "")
        check("%s is as it was" % name, same(now[name], before[name]), i)
    notes = {p["name"]: (p["status"], p.get("note")) for p in said["photos"]}
    check("damaged: said, and left out", all(notes["T%d.CR2" % i][0] == 4 and "abîmé" in
                                            notes["T%d.CR2" % i][1] for i in (0,)), notes)
    check("not read at all: left out too", notes["T1.CR2"][0] == 4, notes)
    check("an empty one is none", notes["T2.CR2"][0] == 0 and ours(app, "T2.CR2")
          and now["T2.CR2.xmp"] != before["T2.CR2.xmp"], notes)
    check("one that darktable cannot read: said, and nothing on it",
          "pas pu être lus" in (notes["T3.CR2"][1] or "") and not ours(app, "T3.CR2"), notes["T3.CR2"])
    check("the work of a version is kept", notes["T4.CR2"][0] == 2, notes)


def test_star_meanwhile(app, check):
    top = folder(app, "Note", 16)
    shutil.copy(os.path.join(app.home, "Avant", "A0.CR2.xmp"), os.path.join(top, "N0.CR2.xmp"))
    app.send("sheet -")
    app.send("show grid")
    app.send("prereglages-reprendre " + top)
    app.send("sheet -")
    find = "select id from images where filename = 'N0.CR2'"
    for _ in range(100):
        if rows(app, find):
            break
        app.send("sleep 0.05")
    app.send("sleep 0.3")
    app.key("ctrl+a")
    app.key("5")
    app.send("sleep 0.2")
    check("in the middle of it", json.loads(app.send("prereglages-reprendre"))["running"])
    while json.loads(app.send("prereglages-reprendre"))["running"]:
        app.send("sleep 0.2")
    app.send("sleep 3")
    stars = rows(app, "select flags & 7 from images where filename = 'N0.CR2'")[0][0]
    text = open(os.path.join(top, "N0.CR2.xmp")).read()
    check("the star is in the library and in the .xmp", stars == 5 and 'xmp:Rating="5"' in text, stars)
    check("with its settings", "retouch" in text)


def test_applied(app, check):
    """finished photos: Lightroom has put its settings in the pixels"""
    top = folder(app, "Finis")
    frame = {"HasCrop": "True", "CropTop": "0.3", "CropLeft": "0.3", "CropBottom": "0.7",
             "CropRight": "0.7", "CropAngle": "0"}
    jpeg(os.path.join(top, "fini.jpg"), packet({**SETTINGS[0], **frame, "AlreadyApplied": "True"}))
    jpeg(os.path.join(top, "original.jpg"), packet({**SETTINGS[0], "AlreadyApplied": "False"}))
    jpeg(os.path.join(top, "rien.jpg"),
         packet(SETTINGS[0]).replace('HasSettings="True"', 'HasSettings="False"'))
    subprocess.run(["convert", "-size", "300x200", "gradient:red-blue",
                    os.path.join(top, "image.png")], check=True)
    said = resume(app, top)
    app.send("sleep 0.5")
    app.capture("appliques")
    notes = {p["name"]: p.get("note") for p in said["photos"]}
    check("nothing is put twice", not ours(app, "fini.jpg")
          and not [o for o in rows(app, OPS % "fini.jpg") if o[0] == "crop" and o[1]],
          [o[:3] for o in rows(app, OPS % "fini.jpg")])
    check("it is said", "déjà appliqués dans le fichier" in (notes["fini.jpg"] or ""), notes)
    check("the other one has its settings", ours(app, "original.jpg"))
    check("without settings", not ours(app, "rien.jpg"))
    check("not read is not none", "non lus" in (notes["image.png"] or ""), notes)


def test_again_after_undo(app, check):
    top = folder(app, "Voyage", 3, SETTINGS[3])
    with open(os.path.join(top, "V0.xmp"), "w") as f:
        f.write(packet(SETTINGS[0], "CR2", {}, SPOTS))
    resume(app, top)
    app.send("sheet -")
    app.send("show grid")
    app.send("sleep 1")
    full = {n: rows(app, OPS % n) for n in ("V0.CR2", "V1.CR2", "V2.CR2")}
    app.key("ctrl+z")
    app.send("sleep 1.5")
    check("undone", not any(rows(app, OPS % n) for n in full))
    said = resume(app, top)
    check("they can be taken again", set(status(said).values()) == {0}, status(said))
    # the forms of the retouch get new numbers
    full, again = [{n: [r[:3] if r[0] == "retouch" else r for r in side[n]] for n in side}
                   for side in (full, {n: rows(app, OPS % n) for n in full})]
    check("with the same settings", again == full, [(n, [r[:3] for r in full[n] if r not in again[n]],
                                                     [r[:3] for r in again[n] if r not in full[n]])
                                                    for n in full])
    # as after a kill between the photo and its settings: in the library only
    top = folder(app, "Seules", 2)
    app.send("sheet -")
    app.quit()
    app.empty = False
    photos, app.photos = app.photos, top
    app.start()
    app.empty, app.photos = True, photos
    found = rows(app, "select filename from images where filename like 'S%'")
    if found:
        said = resume(app, top)
        check("those that came alone get them", set(status(said).values()) == {0}
              and ours(app, "S1.CR2"), status(said))
    else:
        check("the photos came alone", False, found)


def test_protected(app, check):
    top = folder(app, "Lecture", 2)
    app.send("sheet -")
    subprocess.run(["chattr", "+i", top], check=True)
    try:
        app.send("prereglages-reprendre " + top)
        shown, after = 0, 0
        while after < 15: # a while after the end too
            said = json.loads(app.send("prereglages-reprendre"))
            shown += said["darktable"]
            after += not said["running"]
            app.send("sleep 0.15")
        app.capture("protege")
        check("no .xmp could be written", len(files(top)) == 4, files(top))
        check("it is said, with how many", "2 photos" in said.get("said", "")
              and "écrits" in said.get("said", ""), said.get("said"))
        check("the settings are in the library", ours(app, "L0.CR2") and ours(app, "L1.CR2"))
        check("darktable says nothing itself", not shown, shown)
    finally:
        subprocess.run(["chattr", "-i", top], check=True)
    said = resume(app, folder(app, "Normal", 1))
    check("and nothing is said when all is written", not said.get("said"), said.get("said"))


def test_killed(app, check):
    """in the middle of a folder, then the same folder again"""
    top = folder(app, "Panne", 24)
    app.send("prereglages-reprendre " + top)
    done = "select count(distinct imgid) from history where multi_name = 'Lumière' and imgid in" \
           " (select id from images where filename like 'P%')"
    for _ in range(100):
        if rows(app, done)[0][0] > 4:
            break
        app.send("sleep 0.05")
    app.process.kill()
    app.process.wait()
    before = rows(app, done)[0][0]
    # what the kill may leave of those that were done
    left = [r[0] for r in rows(app, "select distinct i.filename from images i join history h on"
                                    " h.imgid = i.id where h.multi_name = 'Lumière'"
                                    " and i.filename like 'P%'")]
    for k, name in enumerate(left[:2]):
        path = os.path.join(top, name + ".xmp")
        if k:
            open(path, "w").close()
        elif os.path.exists(path):
            os.unlink(path)
    # the .xmp from before the settings is there, theirs was still to come
    old = [r[0] for r in rows(app, "select filename from images where write_timestamp = 1099511627776")]
    bare = [n for n in left if n in old or not os.path.exists(os.path.join(top, n + ".xmp"))
            or not os.path.getsize(os.path.join(top, n + ".xmp"))]
    app.empty = True
    app.start()
    said = resume(app, top)
    app.capture("reecrit")
    print("      killed after %d photos" % before)
    texts = [open(os.path.join(top, n + ".xmp")).read() for n in left[:2]
             if os.path.exists(os.path.join(top, n + ".xmp"))]
    check("the lost .xmp are written again", len(texts) == 2 and all("Lumière" in x for x in texts))
    check("and it is said", "%d photos réglées ici n’avaient pas de fichier .xmp à jour" % len(bare) in said["said"],
          (len(bare), said["said"]))
    check("killed on the way", 4 < before < 24, before)
    lost = [n for n in status(said) if not os.path.getsize(os.path.join(top, n + ".xmp"))]
    check("each has its .xmp", not lost, lost)
    check("each photo is either kept or taken", set(status(said).values()) <= {0, 2}
          and len(status(said)) == 24, status(said))
    check("and all have their settings", rows(app, done)[0][0] == 24, rows(app, done))
