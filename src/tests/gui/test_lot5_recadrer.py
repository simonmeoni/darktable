"""Lot 5: the tool "Recadrer", by hand on the photo, and what is exported."""

import os
import shutil

import cv2
import numpy as np

APP = {"pictures": 2, "height": 1000}


def _state(app):
    app.send("ready")
    return app.state()["tools"]["recadrer"]["recadrer"]


def _frame(app):
    state = _state(app)
    return [state[k] for k in "xywh"]


def _at(app, u, v):
    """a place on the whole photo"""
    x, y, width, height = app.state()["shown"]
    return round(x + u * width), round(y + v * height)


def _still(app):
    """waits for the photo to be drawn at its place: a busy machine is late"""
    app.send("ready")
    last, same = None, 0
    for _ in range(50):
        app.send("sleep 0.2")
        shown = app.state()["shown"]
        same, last = same + 1 if shown == last else 0, shown
        if same == 4:
            return


def _rail(app, name, at):
    x, y, width, height = app.where("app-recadrer-" + name)
    return round(x + 7 + at * (width - 14)), y + height - 10


def _export(app, name):
    app.send("reglages-save")
    xmp = os.path.join(app.home, name + ".xmp")
    shutil.copy(os.path.join(app.photos, "a_raw.cr2.xmp"), xmp)
    if os.path.exists(os.path.join(app.home, name + ".ppm")):
        os.unlink(os.path.join(app.home, name + ".ppm"))
    width, height, pixels = app.export(os.path.join(app.photos, "a_raw.cr2"), xmp, name)
    return np.frombuffer(pixels, np.uint8).reshape(height, width, 3)


def _near(a, b, by=0.01):
    return all(abs(x - y) < by for x, y in zip(a, b))


def test_open(app, check):
    app.send("show photo")
    app.send("ready")
    app.key("c")
    state = _state(app)
    check("the whole photo, no format", [state[k] for k in "xywh"] == [0, 0, 1, 1]
          and state["format"] == 0 and state["whole"], state)
    check("nothing is done to the photo by opening it", not app.state()["undo"])
    check("no panel of darktable is on screen", not app.state().get("panels"), app.state().get("panels"))
    app.capture("ouvert")


def test_drag_the_frame(app, check):
    base = _export(app, "base")
    app.drag(*_at(app, 0, 0), *_at(app, 0.2, 0.3), steps=12)
    check("the corner follows the hand", _near(_frame(app), [0.2, 0.3, 0.8, 0.7]), _frame(app))
    app.drag(*_at(app, 1, 0.6), *_at(app, 0.7, 0.9), steps=12)
    check("a side moves alone", _near(_frame(app), [0.2, 0.3, 0.5, 0.7]), _frame(app))
    app.capture("cadre")
    app.drag(*_at(app, 0.45, 0.6), *_at(app, 0.55, 0.4), steps=12)
    check("the inside moves the frame, not out of the photo",
          _near(_frame(app), [0.3, 0.1, 0.5, 0.7]), _frame(app))
    check("the whole photo is still there", _state(app)["whole"])
    cut = _export(app, "cut")
    h, w = base.shape[:2]
    # both are exported in 900 px: the proportions tell
    check("the exported photo has those proportions",
          abs(cut.shape[1] / cut.shape[0] - 0.5 * w / (0.7 * h)) < 0.01, (cut.shape, base.shape))
    x, y, fw, fh = _frame(app)
    same = base[round(y * h):round((y + fh) * h), round(x * w):round((x + fw) * w)]
    small = cv2.resize(same, (60, 40), interpolation=cv2.INTER_AREA).astype(float)
    found = cv2.resize(cut, (60, 40), interpolation=cv2.INTER_AREA).astype(float)
    check("and is that part of it", np.abs(small - found).mean() < 3, np.abs(small - found).mean())
    app.key("ctrl+z")
    check("one undo step for each drag", _near(_frame(app), [0.2, 0.3, 0.5, 0.7]), _frame(app))
    app.key("ctrl+z", "ctrl+z")
    check("all undone", _frame(app) == [0, 0, 1, 1], _frame(app))
    check("the same photo as before", np.array_equal(_export(app, "back"), base))


def test_formats(app, check):
    aspect = _state(app)["aspect"]
    wanted = {1: 3 / 2, 2: 4 / 5, 3: 1, 4: 16 / 9}
    for k, ratio in wanted.items():
        app.click_on("app-recadrer-format-%d" % k)
        x, y, w, h = _frame(app)
        check("format %.2f" % ratio, abs(w * aspect / h - ratio) < 0.003, w * aspect / h)
        photo = _export(app, "format")
        check("  exported", abs(photo.shape[1] / photo.shape[0] - ratio) < 0.01, photo.shape)
    app.send("sleep 0.7")
    app.click_on("app-recadrer-tourner")
    x, y, w, h = _frame(app)
    check("portrait", abs(w * aspect / h - 9 / 16) < 0.003 and _state(app)["turned"],
          w * aspect / h)
    app.capture("portrait")
    app.drag(*_at(app, x + w, y + h), *_at(app, x + w * 0.7, y + h * 0.6), steps=10)
    x, y, w, h = _frame(app)
    check("the format stays under the hand", abs(w * aspect / h - 9 / 16) < 0.003 and h < 0.8,
          (w, h))
    app.click_on("app-recadrer-format-0")
    check("free leaves the frame there", _near(_frame(app), [x, y, w, h], 1e-6))
    app.click_on("app-recadrer-tourner")
    check("free has no portrait", _near(_frame(app), [x, y, w, h], 1e-6))
    app.capture("libre")
    app.click_on("app-recadrer-zero")
    check("all at zero", _frame(app) == [0, 0, 1, 1], _frame(app))


def _slope(photo):
    """how much the bar that holds the threads leans, in degrees, clockwise"""
    # found in the untouched photo: the straight top of the wooden bar
    gray = cv2.cvtColor(photo, cv2.COLOR_RGB2GRAY)
    edges = cv2.Canny(gray, 60, 160)
    lines = cv2.HoughLinesP(edges, 1, np.pi / 1800, 80, minLineLength=photo.shape[1] // 5,
                            maxLineGap=12)
    angles = [np.degrees(np.arctan2(y1 - y0, x1 - x0)) for x0, y0, x1, y1 in
              (lines.reshape(-1, 4) if lines is not None else [])]
    angles = [a for a in angles if abs(a) < 20]
    return float(np.median(angles)) if angles else float("nan")


def _turned(a, b):
    """degrees from one photo to the other, clockwise"""
    orb = cv2.ORB_create(4000)
    (ka, da), (kb, db) = (orb.detectAndCompute(i, None) for i in (a, b))
    pairs = cv2.BFMatcher(cv2.NORM_HAMMING, crossCheck=True).match(da, db)
    move, _ = cv2.estimateAffinePartial2D(np.float32([ka[p.queryIdx].pt for p in pairs]),
                                          np.float32([kb[p.trainIdx].pt for p in pairs]))
    return float(np.degrees(np.arctan2(move[1, 0], move[0, 0])))


def _black(photo):
    """pixels of a black corner"""
    size = 6
    return min(photo[:size, :size].mean(), photo[:size, -size:].mean(),
               photo[-size:, :size].mean(), photo[-size:, -size:].mean())


def test_straighten(app, check):
    base = _export(app, "base")
    level = _slope(base)
    app.drag(*_rail(app, "redresser", 0.5), *_rail(app, "redresser", 0.7), steps=12)
    angle = _state(app)["angle"]
    check("the slider moves", 5 < angle < 7, angle)
    turned = _export(app, "turned")
    check("the photo turns by that angle, clockwise", abs(_slope(turned) - level - angle) < 0.6,
          (level, _slope(turned), angle))
    check("no black corner", _black(turned) > 40, _black(turned))
    check("same proportions", abs(turned.shape[1] / turned.shape[0]
                                  - base.shape[1] / base.shape[0]) < 0.01, turned.shape)
    app.capture("redresse")
    app.key("ctrl+z")
    check("one undo step", _state(app)["angle"] == 0 and np.array_equal(_export(app, "b"), base))


def test_turn_beside_the_frame(app, check):
    app.drag(*_at(app, 1, 1), *_at(app, 0.6, 0.6), steps=8)
    app.send("sleep 0.7")
    app.drag(*_at(app, 0.8, 0.2), *(a + b for a, b in zip(_at(app, 0.8, 0.2), (80, 0))), steps=16)
    angle = _state(app)["angle"]
    check("a drag beside the frame turns the photo", abs(angle - 4) < 0.15, angle)
    check("the frame does not move", _near(_frame(app), [0, 0, 0.6, 0.6]), _frame(app))
    app.key("ctrl+z")
    check("one undo step", _state(app)["angle"] == 0)
    app.click_on("app-recadrer-zero")


def _apart(a, b):
    """pixels between two photos, and what differs once they are aligned"""
    a, b = (cv2.GaussianBlur(cv2.cvtColor(i.astype(np.float32), cv2.COLOR_RGB2GRAY), (0, 0), 1.5)
            for i in (a, b))
    (dx, dy), _ = cv2.phaseCorrelate(a, b)
    back = cv2.warpAffine(b, np.float32([[1, 0, -dx], [0, 1, -dy]]), (b.shape[1], b.shape[0]))
    inner = np.s_[8:-8, 8:-8]
    return float(np.hypot(dx, dy)), float(np.abs(a - back)[inner].mean())


def test_mirror(app, check):
    base = _export(app, "base")
    app.send("sleep 0.7")
    app.drag(*_rail(app, "redresser", 0.5), *_rail(app, "redresser", 0.6), steps=8)
    # the photo is drawn elsewhere once it is turned: its corner is read after
    _still(app)
    app.drag(*_at(app, 0, 0), *_at(app, 0.3, 0.2), steps=8)
    before = _state(app)
    app.send("sleep 0.7")
    straight = _export(app, "straight")
    app.click_on("app-recadrer-retourner")
    after = _state(app)
    check("the frame and the angle are those seen in the mirror", after["mirrored"]
          and abs(after["angle"] + before["angle"]) < 1e-6
          and _near(_frame(app), [0, 0.2, 0.7, 0.8]), after)
    mirror = _export(app, "mirror")
    same_size = mirror.shape == straight.shape
    shift, left = _apart(straight, mirror[:, ::-1]) if same_size else (99, 99)
    # darktable's flip alone moves the exported photo by one pixel
    check("the photo is the same in a mirror", shift < 2 and left < 1.5,
          (mirror.shape, straight.shape, shift, left))
    app.drag(*_rail(app, "redresser", 0.5), *_rail(app, "redresser", 0.7), steps=8)
    angle = _state(app)["angle"]
    # by the details of both photos: the frame can leave the wooden bar out
    turned = _turned(mirror, _export(app, "again"))
    check("the slider still turns clockwise", abs(turned - (angle - after["angle"])) < 0.3,
          (turned, angle, after["angle"]))
    app.capture("miroir")
    app.click_on("app-recadrer-zero")
    check("all at zero: the first photo", np.array_equal(_export(app, "zero"), base), _state(app))


def test_perspective(app, check):
    base = _export(app, "base")
    for name, key in (("verticale", "vertical"), ("horizontale", "horizontal")):
        app.drag(*_rail(app, name, 0.5), *_rail(app, name, 0.8), steps=12)
        value = _state(app)[key]
        photo = _export(app, key)
        check(name, 50 < value < 70 and not np.array_equal(photo, base), value)
        check("  no black corner", _black(photo) > 40, _black(photo))
        # what is at the end that grows covers more of the photo: compare with
        # the untouched one by its features
        orb = cv2.ORB_create(3000)
        ka, da = orb.detectAndCompute(base, None)
        kb, db = orb.detectAndCompute(photo, None)
        pairs = cv2.BFMatcher(cv2.NORM_HAMMING, crossCheck=True).match(da, db)
        a = np.float32([ka[m.queryIdx].pt for m in pairs])
        b = np.float32([kb[m.trainIdx].pt for m in pairs])
        m, _ = cv2.findHomography(a, b, cv2.RANSAC, 3)
        h, w = base.shape[:2]
        corners = cv2.perspectiveTransform(
            np.float32([[[0, 0], [w, 0], [w, h], [0, h]]]), m)[0]
        top, right, bottom, left = (np.linalg.norm(corners[(i + 1) % 4] - corners[i])
                                    for i in range(4))
        grown = bottom / top if key == "vertical" else right / left
        check("  the bottom, or the right, grows", grown > 1.2, (top, right, bottom, left))
        app.capture(name)
        app.key("ctrl+z")
        check("  one undo step", _state(app)[key] == 0)


def test_done(app, check):
    app.drag(*_at(app, 0, 0), *_at(app, 0.3, 0.3), steps=8)
    app.send("sleep 0.7")
    app.click_on("app-recadrer-termine")
    app.send("ready")
    app.send("sleep 0.3")
    app.capture("termine")
    state = app.state()
    check("the photo is cut on screen", abs(state["shown"][2] / state["shown"][3]
                                            - _state(app)["aspect"]) < 0.02, state["shown"])
    check("no other step was made", _near(_frame(app), [0.3, 0.3, 0.7, 0.7]), _frame(app))
    app.key("c")
    check("the tool comes back with the frame", _state(app)["whole"]
          and _near(_frame(app), [0.3, 0.3, 0.7, 0.7]), _state(app))
    app.key("Right")
    app.send("ready")
    check("the next photo has its own", _frame(app) == [0, 0, 1, 1], _frame(app))
    app.capture("suivante")
    app.key("Left")
    app.send("ready")
    check("the first one kept its frame", _near(_frame(app), [0.3, 0.3, 0.7, 0.7]), _frame(app))
    app.key("ctrl+z")
    app.send("show grid")
    app.send("sleep 0.5")
    check("the app is still there", app.state()["view"] == "grid")
