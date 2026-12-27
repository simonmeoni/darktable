"""lot 2, what a tool may use: src/gui/app/essai/ is a tool that says all it hears.

The raw is rotated, cropped and corrected for its lens and its perspective, for
the coordinates before and after the distortions to be different ones."""

import base64
import json
import os
import re
import struct
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
APP = {"pictures": 2, "conf": {"app/essai": "TRUE",
                # the first is nowhere, the second has no bold letters
                "app/fonts": "Nulle Part,D050000L,Carlito"},
       "sidecar": os.path.join(HERE, "..", "benchmark", "darktable-bench-4.2.xmp"),
       # the others only make it slow
       "keep": ("ashift", "clipping", "crop", "flip", "lens", "retouch", "demosaic",
                "rawprepare", "temperature", "colorin", "colorout", "exposure")}


def _events(app, *names):
    """what the tool heard since the last time; only those names, if any"""
    events = app.state()["tools"]["essai"]["events"]
    app.send("essai clear")
    return [e for e in events if not names or e["name"] in names]


def _place(app, fx, fy):
    """a place of the area of the photo: in the view, and in the window"""
    x, y, width, height = app.state()["zones"]["photo"]
    vx, vy = round(width * fx), round(height * fy)
    return vx, vy, x + vx, y + vy


def _to(app, what, a, b):
    return json.loads(app.send("essai %s %r %r" % (what, a, b)))


def test_open(app, check):
    app.send("show photo")
    app.send("ready")
    app.send("tool essai")
    app.send("sleep 0.3")
    app.capture("essai")
    check("its icon, its panel", app.where("app-tool-essai") and app.where("app-essai-text"))
    check("its drawing", app.state()["tools"]["essai"]["drawn"] > 0)


def test_css_of_the_tool(app, check):
    x, y, width, height = app.where("app-essai-text")
    pixels = app.pixels("css", x, y, width, height)
    check("the text has the color of essai.css",
          any(r > 200 and g < 60 and b > 200 for r, g, b in pixels), pixels[:3])


def test_font(app, check):
    """the first family that is there, with bold letters, as on a Mac"""
    if "Carlito" not in app.run_text("fc-list", ":", "family"):
        check("no Carlito here: not tried", True)
        return
    title, text = app.send("font app-title-essai"), app.send("font app-essai-text")
    check("a bold title", 'family "Carlito"' in title and "weight 700" in title, title)
    check("and a normal text", 'family "Carlito"' in text and "weight 400" in text, text)


def test_slider(app, check):
    """a selected value can be read, and the name has the whole line"""
    x, y, width, height = app.where("app-essai-slider")
    app.click(x + width - 20, y + 10)
    app.key("ctrl+a")
    app.send("sleep 0.2")
    pixels = app.pixels("curseur", x + width - 66, y, 66, 24)
    light = sum(min(p) > 200 for p in pixels)
    dark = sum(max(p) < 70 for p in pixels[len(pixels) // 6:-len(pixels) // 6])
    check("dark text on the light selection", light > 150 and dark > 25, (light, dark))
    app.key("Escape")


def test_slider_typing(app, check):
    """a click in the value, then a number: the number replaces the value"""
    x, y, width, _ = app.where("app-essai-slider")
    app.send("sleep 0.6")
    app.click(x + width - 20, y + 10)
    app.key("6", "2", "0", "0", "Return")
    app.send("sleep 0.2")
    said = app.send("text app-essai-slider")
    check("6200 K", "6\u202f200" in said or "6200" in said or "6\u00a0200" in said, said)
    app.key("Escape")


def test_slider_there_and_back(app, check):
    """a drag that comes back to its start gives the value of its start"""
    x, y, width, height = app.where("app-essai-slider")
    at = x + width // 3, y + height - 10
    app.move(*at)
    app.xdotool("mousedown", 1)
    app.send("sleep 0.2")
    first = app.send("text app-essai-slider")
    app.move(at[0] + 40, at[1])
    app.send("sleep 0.2")
    away = app.send("text app-essai-slider")
    app.move(*at)
    app.send("sleep 0.2")
    back = app.send("text app-essai-slider")
    app.xdotool("mouseup", 1)
    app.send("sleep 0.2")
    check("the value follows", away != first, (first, away))
    check.equal("and comes back", back, first)


def test_mouse(app, check):
    _events(app)
    vx, vy, x, y = _place(app, 0.4, 0.5)
    zoom = app.state()["zoom"]
    app.click(x, y)
    e = _events(app, "pressed", "released")
    check.equal("pressed, released", [i["name"] for i in e], ["pressed", "released"])
    check.equal("with the left button, once", (e[0]["button"], e[0]["clicks"]), (1, 1))
    check("on the photo", e[0]["on_photo"])

    # not the third click of the same series
    app.send("sleep 0.6")
    app.click(x, y, repeat=2)
    app.send("sleep 0.6")
    e = _events(app, "pressed", "released")
    check.equal("a double click", [(i["name"], i["clicks"]) for i in e if i["name"] == "pressed"],
                [("pressed", 1), ("pressed", 2)])
    check.equal("goes nowhere else", app.state()["view"], "photo")

    app.click(x, y, button=3)
    check.equal("the right button", _events(app, "pressed")[0]["button"], 3)

    app.send("ready")
    app.key("z")
    app.send("ready")
    _events(app)
    zoom = app.state()["zoom"]
    app.drag(x, y, x + 60, y + 40)
    e = _events(app)
    check("moves are heard", [i for i in e if i["name"] == "moved" and i["button"] == 1])
    check.equal("the release too", e[-1]["name"], "released")
    check.equal("the photo does not move", app.state()["zoom"], zoom)
    app.xdotool("keydown", "shift")
    app.drag(x, y, x + 60, y + 40)
    app.xdotool("keyup", "shift")
    e = _events(app, "pressed", "released")
    check.equal("not used, with Maj", [(i["name"], i["mods"]) for i in e], [("pressed", "shift ")])
    check("so the photo moves", app.state()["zoom"] != zoom, zoom)

    zoom = app.state()["zoom"]
    app.xdotool("keydown", "space")
    app.drag(x, y, x + 60, y + 40)
    app.xdotool("keyup", "space")
    check.equal("Espace + glisser is for the frame", _events(app, "pressed", "space"), [])
    check("and moves the photo", app.state()["zoom"] != zoom, zoom)
    app.key("z")
    app.send("ready")

    app.xdotool("keydown", "ctrl")
    app.click(x, y)
    app.xdotool("keyup", "ctrl")
    check.equal("Cmd", _events(app, "pressed")[0]["mods"], "command ")


def test_wheel(app, check):
    vx, vy, x, y = _place(app, 0.4, 0.5)
    app.move(x, y)
    detail = app.state()["shown"]
    _events(app)
    app.xdotool("click", 4)
    app.xdotool("click", 5)
    e = _events(app, "scrolled")
    check.equal("up, then down", [i["scroll"] for i in e], [1.0, -1.0])
    app.send("ready")
    check.equal("no zoom", app.state()["shown"], detail)
    app.xdotool("keydown", "shift")
    app.xdotool("click", 4)
    app.xdotool("keyup", "shift")
    app.send("ready")
    check("not used: darktable zooms", app.state()["shown"] != detail, detail)
    app.key("z", "z")
    app.send("ready")


def test_enter_leave(app, check):
    vx, vy, x, y = _place(app, 0.4, 0.5)
    app.move(x, y)
    _events(app)
    app.move(app.size()[0] // 2, 3)
    app.move(x, y)
    app.send("sleep 0.2")
    check.equal("left, then entered", [e["name"] for e in _events(app, "entered", "left")],
                ["left", "entered"])


def test_cursor(app, check):
    vx, vy, x, y = _place(app, 0.4, 0.5)
    app.move(x, y)
    check("a cursor", not app.state()["tools"]["essai"]["no_cursor"])
    app.send("essai hide")
    app.move(x + 4, y)
    app.send("sleep 0.2")
    check("no cursor, the tool draws its own", app.state()["tools"]["essai"]["no_cursor"])
    app.key("Escape")
    app.send("sleep 0.2")
    state = app.state()
    check.equal("Escape is for the tool first", (state["view"], state["tools"]["essai"]["no_cursor"]),
                ("photo", False))


def test_keys(app, check):
    _events(app)
    app.key("n")
    check.equal("a key of its table", [e["name"] for e in _events(app)], ["next"])
    app.xdotool("keydown", "o")
    app.send("sleep 0.7")
    check.equal("held", [e["name"] for e in _events(app)], ["hold"])
    app.xdotool("keyup", "o")
    check.equal("and let go", [e["name"] for e in _events(app)], ["let go"])
    app.xdotool("keydown", "v")
    app.send("sleep 0.1")
    e = _events(app)
    check.equal("a key of the photo", (e[0]["name"], e[0]["more"]), ("key", "v"))
    app.xdotool("keyup", "v")
    check.equal("its release", _events(app)[-1]["name"], "key up")
    app.key("space")
    check.equal("Espace alone", [e["name"] for e in _events(app)], ["space"])
    app.key("2")
    app.send("ready")
    check.equal("the keys of the frame still work", app.state()["stars"], 2)
    app.key("ctrl+z")
    rows = {row["label"]: row["keys"] for row in app.state()["keys"]}
    check.equal("the sheet lists them", (rows["Essai suivant"], rows["Essai tenu"], rows["Essai partout"]),
                (["N"], ["O maintenu"], ["Option C"]))

    app.send("tool infos")
    app.send("sleep 0.2")
    _events(app)
    app.key("n")
    app.key("alt+c")
    check.equal("closed: only the key marked everywhere",
                [e["name"] for e in _events(app)], ["everywhere"])
    vx, vy, x, y = _place(app, 0.4, 0.5)
    app.click(x, y)
    check.equal("and no mouse", _events(app, "pressed", "moved"), [])
    app.send("tool essai")
    app.send("sleep 0.2")


def test_a_mode_above(app, check):
    app.send("essai push")
    _events(app)
    vx, vy, x, y = _place(app, 0.4, 0.5)
    app.click(x, y)
    app.click(x, y, button=3)
    app.key("Return")
    app.key("n")
    check.equal("asked first, the tool hears the rest",
                [e["name"] for e in _events(app, "pressed", "above pressed", "above key", "next")],
                ["above pressed", "above pressed", "pressed", "above key", "next"])
    app.send("essai pop")
    app.click(x, y)
    check.equal("gone", [e["name"] for e in _events(app, "pressed", "above pressed")], ["pressed"])
    app.send("essai push")
    app.send("tool infos")
    app.send("sleep 0.2")
    app.send("tool essai")
    app.send("sleep 0.2")
    _events(app)
    app.click(x, y)
    check.equal("gone too when the tool closes",
                [e["name"] for e in _events(app, "pressed", "above pressed")], ["pressed"])


def test_coordinates(app, check):
    app.send("ready")
    for detail in (True, False):
        if app.state()["detail"] != detail:
            app.key("z")
            app.send("ready")
        for fx, fy in ((0.3, 0.4), (0.55, 0.6), (0.7, 0.45)):
            vx, vy, x, y = _place(app, fx, fy)
            u, v, _ = _to(app, "photo", vx, vy)
            bx, by, _ = _to(app, "view", u, v)
            check("there and back within a pixel or so", abs(bx - vx) < 1.5 and abs(by - vy) < 1.5,
                  (vx, vy, bx, by))
            _events(app)
            app.click(x, y)
            e = _events(app, "pressed")[0]
            check("the same in the events", abs(e["u"] - u) < 1e-3 and abs(e["v"] - v) < 1e-3, (u, v, e))

    zx, zy, _, _ = app.state()["zones"]["photo"]
    mx, my, _ = _to(app, "view", 0.25, 0.25)
    x, y = round(zx + mx), round(zy + my)
    pixels = app.pixels("mark", x - 20, y - 20, 41, 41)
    marks = [(i % 41 - 20, i // 41 - 20) for i, (r, g, b) in enumerate(pixels)
             if r > 240 and g < 20 and b > 240]
    check("the square drawn at 0.25, 0.25 is there", len(marks) >= 100
          and abs(sum(p[0] for p in marks) / len(marks)) <= 1.5
          and abs(sum(p[1] for p in marks) / len(marks)) <= 1.5, len(marks))


def _circles(path):
    """the centers and radii of the circles of a sidecar"""
    with open(path) as f:
        text = f.read()
    found = []
    for item in re.findall(r"<rdf:li\b[^>]*mask_type[^>]*>", text):
        kind = int(re.search(r'mask_type="(\d+)"', item).group(1))
        if not kind & 1:
            continue
        points = re.search(r'mask_points="([^"]*)"', item).group(1)
        data = (zlib.decompress(base64.b64decode(points[4:]))
                if points.startswith("gz") else bytes.fromhex(points))
        found.append(struct.unpack_from("<3f", data))
    return found


def test_same_place_as_the_masks(app, check):
    """a correction by darktable's own module is saved at our u, v"""
    xmp = os.path.join(app.photos, "a_raw.cr2.xmp")
    app.send("ready")
    before = _circles(xmp)
    app.send("tool retouche")
    app.wait(lambda s: s["module"] == "retouch")
    app.send("ready")
    # once the panel is open: the crop is not the same with this module
    vx, vy, x, y = _place(app, 0.45, 0.42)
    u, v, length = _to(app, "photo", vx, vy)
    sx, sy, width, height = app.state()["shown"]
    check("the distortions matter here", abs((x - sx) / width - u) > 0.005
          or abs((y - sy) / height - v) > 0.005, ((x - sx) / width, (y - sy) / height, u, v))
    x0, y0, width, _ = app.where("app-module-retouch")
    app.click(x0 + width - 94, y0 + 32)
    app.send("sleep 0.3")
    check("a circle to place", app.state()["armed"])
    app.click(x, y)
    app.send("ready")
    app.send("sleep 0.5")
    app.key("g")
    app.send("ready")
    app.send("sleep 0.5")
    new = [c for c in _circles(xmp) if c not in before]
    check.equal("one circle more", len({c[:2] for c in new}), 1)
    if new:
        check("at the same place, less than one pixel of the view away",
              abs(new[0][0] - u) < 0.002 and abs(new[0][1] - v) < 0.002, (new[0][:2], (u, v)))


def test_history_changed(app, check):
    app.send("show photo")
    app.send("ready")
    app.send("tool essai")
    app.send("sleep 0.4")
    _events(app)
    app.send("tool retouche")
    app.wait(lambda s: s["module"] == "retouch")
    _events(app)
    x0, y0, width, _ = app.where("app-module-retouch")
    app.click(x0 + width - 94, y0 + 32)
    app.send("sleep 0.3")
    app.click(*_place(app, 0.6, 0.6)[2:])
    app.send("ready")
    check("told of the change of another tool", _events(app, "history changed"))
    app.key("ctrl+z")
    app.send("ready")
    check("and of an undo", _events(app, "history changed"))
    app.key("Right")
    app.send("ready")
    e = [i["name"] for i in _events(app, "history changed", "photo changed")]
    check("another photo is not a change of history", "photo changed" in e
          and "history changed" not in e, e)


def test_cropped_photo_again_and_again(app, check):
    """darktable kept the crop module of the photo before (dev->cropping.exposer)"""
    app.send("show photo")
    app.key("Left")
    app.send("tool retouche")
    for _ in range(5):
        app.send("ready")
        app.key("g")
        app.send("ready")
        app.key("d")
        app.send("sleep 0.3")
    app.send("ready")
    check.equal("still there", app.state()["view"], "photo")
    zones, shown = app.state()["zones"]["photo"], app.state()["shown"]
    check("in the middle", abs(shown[0] + shown[2] / 2 - zones[0] - zones[2] / 2) <= 3
          and abs(shown[1] + shown[3] / 2 - zones[1] - zones[3] / 2) <= 3, (zones, shown))
