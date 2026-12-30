#!/usr/bin/env python3
"""Opens the app on copies of photos, drives it, and takes pictures of it.

    app/atelier.sh voir [--photos DIR] [--out DIR] [--size 1500x950] [step ...]

Without a step: a tour, the grid then the photo with each tool open.

A step is one line in quotes. Those of src/gui/app/app_probe.h, such as
"show photo", "tool retouche", "press 0.5 0.5", "state", "where app-export", and:

    image <name>          a picture of the window, in --out
    mouse <widget>        a real click on a widget, found by its name
    type <key>            a real key, as xdotool names it: ctrl+z  (Linux)
    drag <x0> <y0> <x1> <y1>  a real drag in the window             (Linux)

The originals are never touched, nor the library of an installed app.
"""

import argparse
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "src", "tests", "gui"))

import app as gui  # noqa: E402


class App(gui.App):
    given = None

    def start(self, conf=None):
        if self.given:
            shutil.copytree(self.given, self.photos, dirs_exist_ok=True)
        super().start(conf)


def step(app, line):
    name, _, rest = line.strip().partition(" ")
    if name == "image":
        # the photo is in a layer of macOS that the picture would miss
        if gui.MAC:
            app.send("cairo on")
            app.send("sleep 1")
        app.send("ready")
        print(app.capture(rest), flush=True)
        if gui.MAC:
            app.send("cairo off")
    elif name == "mouse":
        app.send("click " + rest) if gui.MAC else app.click_on(rest)
    elif name == "type":
        app.key(rest)
    elif name == "drag":
        app.drag(*map(int, rest.split()))
    else:
        answer = app.send(line.strip())
        if answer or name not in ("ready", "sleep", "show", "tool", "close", "sheet"):
            print("%s: %s" % (line.strip(), answer or "ok"), flush=True)


def tour(app):
    step(app, "show grid")
    step(app, "image 00-grille")
    step(app, "show photo")
    step(app, "image 01-photo")
    for i, tool in enumerate(sorted(app.state()["tools"])):
        step(app, "tool " + tool)
        step(app, "sleep 0.3")
        step(app, "image %02d-%s" % (i + 2, tool))
        step(app, "close " + tool)
        # importer and raccourcis are sheets: they would hide what follows
        step(app, "sheet -")


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--darktable", default=os.path.join(gui.SOURCE, "build", "bin", "darktable"))
    parser.add_argument("--photos", help="a folder of photos to use, copied first")
    parser.add_argument("--out", help="where the pictures go")
    parser.add_argument("--size", default="1500x950")
    parser.add_argument("steps", nargs="*")
    options = parser.parse_args()
    out = os.path.abspath(options.out or tempfile.mkdtemp(prefix="voir-"))
    os.makedirs(out, exist_ok=True)
    width, height = map(int, options.size.split("x"))
    app = None
    try:
        App.given = options.photos
        app = App(os.path.abspath(options.darktable), out, "voir", width=width, height=height,
                  pictures=0 if options.photos else 12, raw=not options.photos)
        if options.steps:
            for line in options.steps:
                step(app, line)
        else:
            tour(app)
    finally:
        if app:
            app.close()
    print("Images et journal : " + out)


if __name__ == "__main__":
    main()
