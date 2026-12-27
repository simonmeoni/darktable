"""lot 8: the pixels of an export are those of darktable-cli with the same
settings, and the sharpening and the margin are the only things added to them.
DARKTABLE_CLI may name another one, that of 5.8.0; SIDECAR the .xmp of the raw,
one of darktable's integration tests."""

import glob
import os
import subprocess
import sys

import app as gui

sys.path.insert(0, gui.HERE)
from test_lot8_albums import album, new, pick  # noqa: E402
from test_lot8_export import (choose, done, exports, fill, open_sheet, preset, text, tiff)  # noqa: E402

APP = {"pictures": 1, "raw": True, "sidecar": os.environ.get("SIDECAR")}


def cli(app, name, *options, conf=()):
    """the photo with its .xmp, by darktable-cli"""
    out = os.path.join(app.home, name)
    folder = os.path.join(app.home, "cli")
    command = [os.environ.get("DARKTABLE_CLI", app.darktable + "-cli"), app.photos + "/a_raw.cr2",
               app.photos + "/a_raw.cr2.xmp", out, *options, "--core", "--disable-opencl",
               "--library", ":memory:", "--configdir", folder, "--cachedir", folder]
    for line in conf:
        command += ["--conf", line]
    subprocess.run(command, env=app.env, check=True, capture_output=True)
    return out


def pixels(path):
    """16 or 8 bits, big endian: ImageMagick reads what it is given"""
    return subprocess.run(["convert", path, "-depth", "16", "-strip", "rgb:-"], check=True,
                          capture_output=True).stdout


def same(a, b):
    a, b = pixels(a), pixels(b)
    return len(a) == len(b) and len(a) > 1000000 and a == b


def test_the_same_pixels(app, check):
    app.send("ready")
    pick(app, 0)
    found = new(app, "Mire")
    mire = album(found, "Mire")["id"]
    folder = os.path.join(exports(app), "Mire")
    raw = ("plugins/imageio/format/tiff/bpp=16", "plugins/imageio/format/tiff/compress=0")
    jpeg = ("plugins/imageio/format/jpeg/quality=85",)

    app.send("export album %d 2" % mire)
    check.equal("Archive", done(app)["failed"], 0)
    ours = folder + "/a_raw_archive.tif"
    check("same pixels, ProPhoto, 16 bits", same(ours, cli(app, "a.tif", "--icc-type", "PROPHOTO_RGB",
                                                           conf=raw)))
    # with the settings exported beside it, too
    os.replace(app.photos + "/a_raw.cr2.xmp", app.home + "/before.xmp")
    with open(folder + "/a_raw_archive.xmp", "rb") as f, open(app.photos + "/a_raw.cr2.xmp", "wb") as g:
        g.write(f.read())
    check("and its .xmp gives them again", same(ours, cli(app, "b.tif", "--icc-type", "PROPHOTO_RGB",
                                                          conf=raw)))
    os.replace(app.home + "/before.xmp", app.photos + "/a_raw.cr2.xmp")

    for index, kind, ending, options, conf in (
            (0, "tirage", "tif", ("--icc-type", "ADOBERGB", "--width", "3543", "--height", "2362",
                                  "--upscale", "true"), raw),
            (1, "web", "jpg", ("--icc-type", "SRGB", "--width", "2048", "--height", "2048"), jpeg)):
        open_sheet(app, mire)
        preset(app, index)
        choose(app, "app-exporter-sharpen", 0)
        app.click_on("app-exporter-go")
        check.equal("%s without sharpening" % kind, done(app)["failed"], 0)
        ours = "%s/a_raw_%s.%s" % (folder, kind, ending)
        check("same pixels: " + kind, same(ours, cli(app, kind + "." + ending, *options, conf=conf)))

    app.send("export album %d 0" % mire)
    check.equal("Tirage as it is", done(app)["failed"], 0)
    a, b = pixels(folder + "/a_raw_tirage.tif"), pixels(folder + "/a_raw_tirage_1.tif")
    check("sharpened: another picture of the same size", len(a) == len(b) and a != b)

    open_sheet(app, mire)
    choose(app, "app-exporter-sharpen", 0)
    choose(app, "app-exporter-border", 1)
    app.click_on("app-exporter-go")
    check.equal("a margin", done(app)["failed"], 0)
    path = folder + "/a_raw_tirage_2.tif"
    found = tiff(path)
    width, height = found[256], found[257]
    check("still the paper", width <= 3543 and height <= 2362 and (width == 3543 or height == 2362),
          (width, height))
    inside = pixels(cli(app, "marge.tif", "--icc-type", "ADOBERGB", "--width", str(3543 - 236),
                        "--height", str(2362 - 236), "--upscale", "true", conf=raw))
    data = pixels(path)
    row = 6 * width
    middle = b"".join(data[row * y + 6 * 118:row * (y + 1) - 6 * 118] for y in range(118, height - 118))
    check("the same picture inside", middle == inside)
    check("white around", set(data[:row * 118]) == {255} and set(data[-row * 118:]) == {255})


def test_the_proof(app, check):
    """darktable's soft proof and gamut check, from the sheet"""
    mire = int(app.send("albums").split('"id":')[1].split(",")[0])
    folder = os.path.join(exports(app), "Mire")
    open_sheet(app, mire)
    check("in the grid: said, and off", "une photo ouverte" in text(app, "app-exporter-proof-note"))
    # a small profile, as that of a paper: sRGB, out of a file of darktable
    choose(app, "app-exporter-color", 0)
    fill(app, "app-exporter-name", "srgb")
    app.click_on("app-exporter-go")
    check.equal("a profile", done(app)["failed"], 0)
    papier = os.path.join(app.home, "Papier.icc")
    open(papier, "wb").write(tiff(folder + "/srgb.tif")[34675])
    app.send("show photo")
    app.send("ready")
    x, y, width, height = app.state()["shown"]
    zone = (round(x), round(y), round(width), round(height))

    def shown(name):
        app.send("ready")
        app.send("sleep 1")
        return app.pixels(name, *zone)

    def sheet():
        app.click_on("app-export")
        app.wait(lambda s: s["sheet"] == "exporter")
        app.send("sleep 0.3")

    plain = shown("sans-epreuve")
    sheet()
    choose(app, "app-exporter-color", 3)
    app.choose(papier)
    app.send("sleep 0.5")
    app.click_on("app-exporter-gamut")
    app.send("sleep 0.5")
    app.capture("epreuve-fenetre")
    app.key("Escape")
    marked = shown("epreuve-gamut")
    check("what cannot be printed is marked", marked != plain)
    app.send("show grid")
    app.send("export album %d 2" % mire)
    check.equal("an export meanwhile", done(app)["failed"], 0)
    made = sorted(glob.glob(folder + "/a_raw_archive*.tif"))
    check("has nothing of it", len(made) > 1 and same(made[0], made[-1]))
    app.send("show photo")
    app.send("ready")
    sheet()
    app.click_on("app-exporter-gamut")
    app.send("sleep 0.3")
    app.key("Escape")
    check("the paper only", shown("epreuve-papier") != marked)
    sheet()
    app.click_on("app-exporter-proof")
    app.send("sleep 0.3")
    app.key("Escape")
    check("off: exactly as before", shown("sans-epreuve-apres") == plain)
    app.send("show grid")
