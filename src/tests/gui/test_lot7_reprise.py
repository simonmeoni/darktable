"""lot 7, folders exported by Lightroom: twenty photos with settings made here,
beside them or inside, and those that go wrong."""

import glob
import hashlib
import json
import os
import shutil
import sqlite3
import struct
import subprocess

import app as gui
from test_lot7_fichiers import CRS, FADED, HEAD, RGB, TAIL, _lists

APP = {"pictures": 0, "raw": False, "empty": True}
IMAGES = os.path.join(gui.SOURCE, "src", "tests", "integration", "images")
XMP = "http://ns.adobe.com/xap/1.0/\0"

SETTINGS = [
    {"Exposure2012": "+0.45", "Contrast2012": "+12", "Highlights2012": "-40", "Shadows2012": "+25"},
    {"HasCrop": "True", "CropTop": "0.1", "CropLeft": "0.15", "CropBottom": "0.9",
     "CropRight": "0.85", "CropAngle": "0", "Vibrance": "+18"},
    {"HasCrop": "True", "CropTop": "0.12", "CropLeft": "0.08", "CropBottom": "0.93",
     "CropRight": "0.9", "CropAngle": "2.35", "Exposure2012": "-0.30"},
    {"ConvertToGrayscale": "True", "Contrast2012": "+25", "GrainAmount": "20"},
    {"SaturationAdjustmentBlue": "-30", "HueAdjustmentGreen": "+20", "Dehaze": "+8"},
    {"WhiteBalance": "Custom", "Temperature": "6100", "Tint": "+4", "Clarity2012": "+15"},
    {"PostCropVignetteAmount": "-18", "SplitToningShadowHue": "220",
     "SplitToningShadowSaturation": "15", "Texture": "+12"},
    {"LensBlurAmount": "30", "Whites2012": "+10", "Blacks2012": "-10"},
]


def packet(settings, extension=None, curves={}, extra="", more=""):
    text = "".join('\n   crs:%s="%s"' % s for s in
                   {"Version": "15.4", "ProcessVersion": "11.0", **settings,
                    "HasSettings": "True"}.items())
    if extension:
        text += '\n   photoshop:SidecarForExtension="%s"' % extension
    return (HEAD + '  <rdf:Description rdf:about=""\n    %s\n    xmlns:xmp="http://ns.adobe.com/xap/1.0/"'
            '\n    xmlns:dc="http://purl.org/dc/elements/1.1/"\n    xmlns:tiff="http://ns.adobe.com/tiff/1.0/"'
            '\n    xmlns:photoshop="http://ns.adobe.com/photoshop/1.0/"\n   xmp:CreatorTool="Adobe Lightroom'
            ' Classic 13.0"%s%s>\n%s%s  </rdf:Description>\n' % (CRS, text, more, _lists(None, curves), extra)
            + TAIL)


SPOTS = ('   <crs:RetouchAreas>\n    <rdf:Seq>\n     <rdf:li>\n      <rdf:Description crs:SpotType="heal"'
         ' crs:SourceState="sourceSetExplicitly" crs:Method="gaussian" crs:SourceX="0.62"'
         ' crs:OffsetY="0.41" crs:Opacity="1" crs:Feather="0.5" crs:Seed="-1">\n'
         '       <crs:Masks>\n        <rdf:Seq>\n         <rdf:li crs:What="Mask/Ellipse"'
         ' crs:MaskActive="true" crs:MaskBlendMode="0" crs:MaskInverted="false" crs:MaskValue="1"'
         ' crs:X="0.55" crs:Y="0.4" crs:SizeX="0.02" crs:SizeY="0.02" crs:Alpha="0"'
         ' crs:CenterValue="1" crs:PerimeterValue="0"/>\n        </rdf:Seq>\n       </crs:Masks>\n'
         '      </rdf:Description>\n     </rdf:li>\n    </rdf:Seq>\n   </crs:RetouchAreas>\n')
MASKS = ('   <crs:MaskGroupBasedCorrections>\n    <rdf:Seq>\n     <rdf:li>\n      <rdf:Description'
         ' crs:What="Correction" crs:CorrectionAmount="1" crs:CorrectionActive="true"'
         ' crs:CorrectionName="Ciel" crs:LocalExposure2012="-0.2"/>\n     </rdf:li>\n    </rdf:Seq>\n'
         '   </crs:MaskGroupBasedCorrections>\n')
WORDS = ('   <dc:subject>\n    <rdf:Bag>\n     <rdf:li>phare</rdf:li>\n     <rdf:li>mer</rdf:li>\n'
         '    </rdf:Bag>\n   </dc:subject>\n')


def jpeg(path, xmp=None):
    subprocess.run(["convert", "-size", "900x600", "gradient:orange-navy", "-quality", "92", path],
                   check=True)
    if xmp:
        with open(path, "rb") as f:
            data = f.read()
        body = XMP.encode() + xmp.encode()
        with open(path, "wb") as f:
            f.write(data[:2] + b"\xff\xe1" + struct.pack(">H", len(body) + 2) + body + data[2:])


def make(top):
    """20 photos in three folders, and what is only there to go wrong"""
    count = 0
    raws = ["mire1.cr2", "bayer4.crw", "hlrecovery.arw", "mire1-xtrans.raf"]
    for album in ("", "Islande", os.path.join("Japon", "Kyoto")):
        os.makedirs(os.path.join(top, album), exist_ok=True)
    for i in range(16):
        raw = raws[i % 4]
        folder = os.path.join(top, ["Islande", os.path.join("Japon", "Kyoto")][i // 8])
        extension = raw.split(".")[1].upper()
        name = "IMG_%04d" % (i + 1)
        shutil.copyfile(os.path.join(IMAGES, raw), os.path.join(folder, name + "." + extension))
        extra, more = "", ""
        if i == 0:
            extra, more = WORDS, '\n   xmp:Rating="4"'
        if i == 4:
            extra = SPOTS
        if i == 5:
            extra = MASKS
        with open(os.path.join(folder, name + ".xmp"), "w", encoding="utf-8") as f:
            f.write(packet(SETTINGS[i % 8], extension, FADED if i == 9 else RGB if i == 10 else {},
                           extra, more))
        count += 1
    for i in range(4):
        jpeg(os.path.join(top, "export_%d.jpg" % (i + 1)), packet(SETTINGS[i]))
        count += 1
    assert count == 20
    odd = os.path.join(top, "Divers")
    os.mkdir(odd)
    # no settings
    jpeg(os.path.join(odd, "nue.jpg"))
    # the .xmp is for the raw
    shutil.copyfile(gui.RAW, os.path.join(odd, "paire.CR2"))
    jpeg(os.path.join(odd, "paire.jpg"))
    with open(os.path.join(odd, "paire.xmp"), "w") as f:
        f.write(packet(SETTINGS[0], "CR2"))
    # damaged settings
    shutil.copyfile(gui.RAW, os.path.join(odd, "abimee.CR2"))
    with open(os.path.join(odd, "abimee.xmp"), "w") as f:
        f.write(packet(SETTINGS[0], "CR2")[:600])
    # a damaged original
    with open(os.path.join(odd, "coupee.CR2"), "wb") as f:
        f.write(open(gui.RAW, "rb").read(50000))
    with open(os.path.join(odd, "coupee.xmp"), "w") as f:
        f.write(packet(SETTINGS[0], "CR2"))
    # somebody else's file has the name of ours
    shutil.copyfile(gui.RAW, os.path.join(odd, "prise.CR2"))
    with open(os.path.join(odd, "prise.CR2.xmp"), "w") as f:
        f.write(packet({"Exposure2012": "+1.00"}))


def files(folder):
    found = {}
    for top, _, names in os.walk(folder):
        for name in names:
            path = os.path.join(top, name)
            with open(path, "rb") as f:
                found[os.path.relpath(path, folder)] = (hashlib.sha256(f.read()).hexdigest(),
                                                        os.stat(path).st_mtime_ns)
    return found


def rows(app, query, base="library.db"):
    path = glob.glob(os.path.join(app.home, ".config", "**", base), recursive=True)[0]
    db = sqlite3.connect("file:%s?mode=ro" % path, uri=True, timeout=20)
    if base == "library.db":
        db.execute("attach database 'file:%s?mode=ro' as data" % path.replace("library.db", "data.db"))
    try:
        return db.execute(query).fetchall()
    finally:
        db.close()


def resume(app, folder):
    app.send("prereglages-reprendre " + folder)
    for _ in range(600):
        said = json.loads(app.send("prereglages-reprendre"))
        if not said["running"]:
            return said
        app.send("sleep 0.5")
    raise AssertionError("it does not end")


HISTORY = "select imgid, num, operation, op_params, enabled, multi_name from history order by 1, 2"


def test_resume(app, check):
    top = os.path.join(app.home, "Voyages")
    os.mkdir(top)
    make(top)
    before = files(top)
    said = resume(app, top)
    app.send("sleep 0.5")
    app.capture("bilan")
    photos = {p["name"]: p for p in said["photos"]}
    good = [n for n in photos if n.startswith(("IMG_", "export_"))]
    check("twenty photos with their settings",
          len(good) == 20 and all(photos[n]["status"] == 0 for n in good),
          {n: photos[n] for n in good if photos[n]["status"]})
    check("each has something in its report",
          all(photos[n]["kept"] + photos[n]["near"] for n in good), photos)
    check("no settings: said", photos["nue.jpg"]["status"] == 1, photos["nue.jpg"])
    check("the raw has its settings, not the jpeg beside",
          (photos["paire.CR2"]["status"], photos["paire.jpg"]["status"]) == (0, 1),
          (photos["paire.CR2"], photos["paire.jpg"]))
    check("damaged settings: said", photos["abimee.CR2"]["status"] == 3, photos["abimee.CR2"])
    check("damaged original: said", photos["coupee.CR2"]["status"] >= 3, photos["coupee.CR2"])
    check("a file of another program: refused", photos["prise.CR2"]["status"] == 4, photos["prise.CR2"])
    print("      what is missing: " + said["missing"].replace("\n", " ; "))
    check("what is missing is said", "photo" in said["missing"], said["missing"])

    after = files(top)
    check("not a byte nor a date of the originals and of Lightroom's files has changed",
          all(after.get(n) == before[n] for n in before),
          [n for n in before if after.get(n) != before[n]])
    ours = [n for n in after if n not in before]
    check("ours are beside, under the name of darktable",
          all(n.endswith(".xmp") and n[:-4] in before for n in ours), ours)

    albums = {r[0] for r in rows(app, "select distinct t.name from tagged_images i join data.tags t"
                                      " on t.id = i.tagid where t.name like 'albums|%'")}
    check("an album for each folder", albums == {
        "albums|Voyages", "albums|Voyages|Islande", "albums|Voyages|Japon|Kyoto",
        "albums|Voyages|Divers"}, albums)
    first = rows(app, "select id, flags & 7 from images where filename = 'IMG_0001.CR2'")[0]
    check("the stars", first[1] == 4, first)
    words = {r[0] for r in rows(app, "select t.name from tagged_images i join data.tags t"
                                     " on t.id = i.tagid where i.imgid = %d" % first[0])}
    check("the keywords", {"phare", "mer"} <= words, words)
    spots = rows(app, "select h.enabled from history h join images i on i.id = h.imgid"
                      " where i.filename = 'IMG_0005.CR2' and h.operation = 'retouch'")
    check("the spot", spots and spots[-1][0] == 1, spots)
    lr = rows(app, "select count(*) from history where multi_name = 'lr import'")
    check("nothing twice", lr[0][0] == 0, lr)
    frames = rows(app, "select i.filename, h.op_params from history h join images i on i.id = h.imgid"
                       " where h.operation = 'crop' and h.enabled = 1 and i.filename in"
                       " ('IMG_0002.CRW', 'export_2.jpg') order by 1")
    boxes = {n: [round(v, 3) for v in struct.unpack("<4f", p[:16])] for n, p in frames}
    check("the frame", all(b == [0.15, 0.1, 0.85, 0.9] for b in boxes.values()) and len(boxes) == 2,
          boxes)


def test_report(app, check):
    names = [p["name"] for p in json.loads(app.send("prereglages-reprendre"))["photos"]]
    row = "app-reprise-%d" % names.index("export_3.jpg")
    for _ in range(60):
        if 465 < app.where(row)[1] < 620:
            break
        app.move(750, 560)
        app.xdotool("click", 5)
        app.send("sleep 0.1")
    app.click_on(row)
    app.send("sleep 0.5")
    check("its report opens", app.state()["sheet"] == "lr-bilan", app.state()["sheet"])
    app.capture("photo")
    app.click_on("app-report-back")
    check("and back", app.state()["sheet"] == "reprise")
    app.send("sheet -")


def test_undo(app, check):
    app.send("show grid")
    app.send("sleep 2")
    full = rows(app, HISTORY)
    app.key("ctrl+z")
    app.send("ready")
    app.send("sleep 1")
    none = rows(app, HISTORY)
    check("one undo takes the settings away", len(none) < len(full), (len(none), len(full)))
    app.key("ctrl+shift+z")
    app.send("ready")
    app.send("sleep 1")
    check("redo brings them back", rows(app, HISTORY) == full)


def test_open(app, check):
    """the settings are not read a second time by darktable"""
    top = os.path.join(app.home, "Voyages")
    query = "select operation, enabled, op_params from history where imgid = %d order by num"
    disk = files(top)
    before = {r[0]: rows(app, query % r[0]) for r in rows(app, "select id from images")}
    app.send("show photo")
    app.send("tool reglages")
    app.send("ready")
    app.send("sleep 0.5")
    app.capture("ouverte")
    shown = app.state()["photo"]
    values = app.state()["tools"]["reglages"]["reglages"]["values"]
    app.send("show grid")
    app.send("sleep 1")
    check("darktable adds nothing", rows(app, query % shown) == before[shown], shown)
    check("the sliders show them", any(v for k, v in values.items() if k not in ("tmp", "len", "fra")),
          values)
    now = files(top)
    check("Lightroom's files are the same", all(
        now[n] == disk[n] for n in disk if not (n.endswith(".xmp") and n[:-4] in disk)))


def test_button(app, check):
    app.click_on("app-tool-importer")
    app.send("sleep 0.7")
    app.capture("importer")
    app.click_on("app-import-lightroom")
    app.wait(lambda s: s["sheet"] == "reprise")
    folder = os.path.join(app.home, "Un seul")
    os.mkdir(folder)
    jpeg(os.path.join(folder, "seule.jpg"), packet(SETTINGS[0]))
    app.click_on("app-reprise-choose")
    app.choose(folder)
    app.send("sleep 2")
    said = json.loads(app.send("prereglages-reprendre"))
    check("the button of the import sheet leads there", [p["name"] for p in said["photos"]]
          == ["seule.jpg"], said)
    app.send("sheet -")


def test_again(app, check):
    top = os.path.join(app.home, "Voyages")
    before = rows(app, HISTORY)
    said = resume(app, top)
    status = {p["name"]: p["status"] for p in said["photos"]}
    check("known photos keep their settings",
          status["IMG_0001.CR2"] == 2 and rows(app, HISTORY) == before, status)
    app.send("sheet -")
    log = app.send("log")
    # its thumbnails say so of any photo that is cut, however it came
    check("darktable had nothing else to say", log.count("image '") == log.count("'coupee.CR2'"), log)
