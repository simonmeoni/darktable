"""small things: what a photo without data says of itself, the bubbles, a long name."""

import json
import os
import subprocess

import cv2
import numpy as np

APP = {"pictures": 3, "raw": False}
LONG = "Tirage 30 x 40 cm sur papier baryte, un peu plus dense dans le ciel"


def _bubble(app, name, x, y):
    """what comes over the window when the pointer rests there: width and height"""
    app.move(700, 3)
    app.send("sleep 0.6")
    before = cv2.imread(app.screenshot(name + "-avant")).astype(int)
    app.move(x - 3, y)
    app.move(x, y)
    app.send("sleep 1.5")
    after = cv2.imread(app.screenshot(name)).astype(int)
    # the ground of a bubble: #262626
    new = (np.abs(after - before).max(2) > 0) & (np.abs(after - 0x26).max(2) <= 1)
    count, _, boxes, _ = cv2.connectedComponentsWithStats(new.astype(np.uint8))
    if count < 2:
        return 0, 0
    big = max(boxes[1:], key=lambda b: b[4])
    return (int(big[2]), int(big[3])) if big[4] > 300 else (0, 0)


def test_grid(app, check):
    app.quit()
    subprocess.run(["convert", "-size", "900x600", "gradient:gray20-gray80", "-depth", "16",
                    os.path.join(app.photos, "a_scan.tif")], check=True)
    app.start()
    app.send("ready")
    x, y, width, height = app.state()["center"] if "center" in app.state() else (260, 60, 900, 700)
    found = _bubble(app, "vignette", x + 90, y + 90)
    check.equal("no bubble of darktable on a photo", found, (0, 0))


def test_photo(app, check):
    app.send("show photo")
    app.send("ready")
    app.send("tool infos")
    app.send("sleep 0.5")
    check.equal("no date", app.send("text app-infos-date").strip(), "Inconnue")
    app.capture("infos")
    x, y, width, height = app.where("app-tool-reglages") or app.where("app-rail-reglages")
    width, height = _bubble(app, "bulle", x + width // 2, y + height // 2)
    # at 13 px, 88; it was 103
    check("the text of a bubble is not bigger than in the app", 60 < width < 96, (width, height))


def test_name(app, check):
    app.send("tool versions")
    app.send("sleep 0.4")
    app.click_on("app-version-enregistrer")
    app.send("sleep 0.5")
    app.click_on("app-version-nom-0")
    app.key("ctrl+a")
    app.xdotool("type", "--", LONG)
    app.key("Return")
    app.send("sleep 0.5")
    app.capture("nom")
    check.equal("the whole name", [v["name"] for v in json.loads(app.send("versions-state"))["versions"]], [LONG])
    app.click_on("app-version-revenir-0")
    app.send("sleep 0.6")
    app.capture("nom-retour")
