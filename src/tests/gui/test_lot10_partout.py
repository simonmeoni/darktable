"""lot 10, a photo that has versions stays one photo for all the rest: the
filters, the export of all the grid."""

import glob
import importlib.util
import json
import os
import shutil
import sqlite3
import subprocess
import threading

import app as gui


def _load(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(gui.HERE, "test_%s.py" % name))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


_voisines = _load("lot10_voisines")
_coller, rows, grid, save = (_voisines._coller, _voisines.rows, _voisines.grid, _voisines.save)

APP = {"pictures": 0, "raw": False, "names": ("a.png", "b.png", "c.png"),
       "conf": {"ask_before_remove": "FALSE", "ask_before_delete": "FALSE",
                "ask_before_discard": "FALSE", "send_to_trash": "FALSE"}}

# lines of Lua, read from a file as they come: what darktable's own actions need
SERVER = """local dt = require 'darktable'; dt.control.dispatch(function()
  while not dt.control.ending do
    local f = io.open('%(path)s')
    if f then
      local text = f:read('a'); f:close(); os.remove('%(path)s')
      local ok, said = pcall(load(text))
      local g = io.open('%(path)s.tmp', 'w'); g:write(tostring(ok) .. ' ' .. tostring(said)); g:close()
      os.rename('%(path)s.tmp', '%(path)s.done')
    end
    dt.control.sleep(100)
  end
end)"""


def lua(app, text):
    path = os.path.join(app.home, "action.lua")
    if os.path.exists(path + ".done"):
        os.unlink(path + ".done")
    with open(path + ".new", "w") as f:
        f.write("local dt = require 'darktable'; " + text)
    os.rename(path + ".new", path)
    for _ in range(100):
        app.send("sleep 0.1")
        if os.path.exists(path + ".done"):
            with open(path + ".done") as f:
                return f.read()
    return "no answer"


def start_with_lua(app):
    app.quit()
    server = SERVER % {"path": os.path.join(app.home, "action.lua")}
    popen = subprocess.Popen

    def with_lua(command, *a, **k):
        if command[0] == app.darktable:
            command = command[:-1] + ["--luacmd", server] + command[-1:]
        return popen(command, *a, **k)

    gui.subprocess.Popen = with_lua
    try:
        app.start()
    finally:
        gui.subprocess.Popen = popen
    app.send("sleep 1")


def files(app):
    return sorted(os.listdir(app.photos))


def shown(app):
    """the names of the photos of the grid"""
    return sorted(rows(app, "select filename from images where id = %d" % imgid)[0][0]
                  for imgid in json.loads(app.send("filtres")))


def test_filtres(app, check):
    save(app, "a.png", "exp 1")
    save(app, "a.png", "exp -1")
    grid(app)
    app.key("Home")
    app.key("4")
    app.key("p")
    app.send("sleep 0.5")
    app.click_on("app-tool-filtres")
    app.send("sleep 0.3")
    check.equal("no filter", shown(app), ["a.png", "b.png", "c.png"])
    for button, names in (("app-filter-stars", ["a.png"]), ("app-filter-kept", ["a.png"]),
                          ("app-filter-changed", ["a.png"]), ("app-filter-rejected", []),
                          ("app-filter-scan", ["a.png", "b.png", "c.png"])):
        app.click_on(button)
        app.send("sleep 0.5")
        check.equal(button, shown(app), names)
        app.click_on("app-filter-clear")
        app.send("sleep 0.5")
    app.click_on("app-tool-filtres")
    app.send("sleep 0.3")
    check.equal("the versions are there", rows(
        app, "select count(*) from images where filename = 'a.png'"), [(3,)])


def test_tout_ou_rien(app, check):
    """a crash at any moment of a save leaves no hidden row without its mark"""
    base = glob.glob(app.home + "/.config/*/library.db")[0]
    copied = os.path.join(app.home, "poll.db")
    seen, stop = [], threading.Event()

    def poll():
        while not stop.is_set():
            before = os.stat(base).st_mtime_ns
            shutil.copyfile(base, copied)
            if os.stat(base).st_mtime_ns != before:
                continue
            library = sqlite3.connect("file:%s?immutable=1" % copied, uri=True)
            try:
                seen.append(library.execute(
                    "select count(*) from images i where flags & 256 and not exists"
                    " (select 1 from meta_data where id = i.id)").fetchone()[0])
            except sqlite3.DatabaseError:
                # copied while it was written
                pass
            library.close()

    _voisines.panel(app, "b.png")
    thread = threading.Thread(target=poll)
    thread.start()
    try:
        for _ in range(15):
            _voisines.press(app, "app-version-enregistrer")
    finally:
        stop.set()
        thread.join()
    check.equal("15 are saved", len(_voisines.names(app)), 15)
    check.equal("no half version in %d looks" % len(seen), max(seen), 0)


def test_exporter_tout(app, check):
    """by the export of darktable, on all that Cmd A chooses"""
    start_with_lua(app)
    out = os.path.join(app.home, "sortie")
    os.mkdir(out)
    grid(app)
    app.key("ctrl+a")
    check.equal("three are chosen", app.wait(lambda s: s["photos"] == 3)["photos"], 3)
    said = lua(app, "local n = 0; for _, image in ipairs(dt.gui.selection()) do n = n + 1;"
               " dt.new_format('png'):write_image(image, '%s/' .. n .. '-' .. image.filename) end"
               " return n" % out)
    check("the export ran", said.startswith("true"), said)
    check.equal("three files, no version",
                sorted(name.split("-")[1] for name in os.listdir(out)), ["a.png", "b.png", "c.png"])


def delete(app, name):
    imgid = rows(app, "select id from images where filename = '%s' and version = 0" % name)[0][0]
    app.send("advanced on")
    app.send("sleep 1")
    lua(app, "dt.gui.selection({dt.database.get_image(%d)})" % imgid)
    said = lua(app, "dt.gui.action('lib/image/delete', 0, '', '', 1.0)")
    app.send("sleep 3")
    app.send("advanced off")
    app.send("sleep 1")
    return said


def test_supprimer_du_disque(app, check):
    """darktable's "delete from disk", in the advanced mode"""
    grid(app)
    _coller.settled(app)
    check.equal("a photo with two versions", [f for f in files(app) if f[0] == "a"],
                ["a.png", "a.png.xmp", "a_01.png.xmp", "a_02.png.xmp"])
    said = delete(app, "a.png")
    check.equal("nothing is left of it on the disk", [f for f in files(app) if f[0] == "a"], [])
    check.equal("nor in the library", rows(app, "select distinct filename from images order by filename"),
                [("b.png",), ("c.png",)])
    check("the others stay", "b.png" in files(app) and "c.png" in files(app), said)


def test_voisine(app, check):
    """scan.png is read again, then deleted, beside scan_01.png that has its own .xmp"""
    app.quit()
    for name in ("scan.png", "scan_01.png"):
        shutil.copy(os.path.join(app.photos, "c.png"), os.path.join(app.photos, name))
    app.start()
    _voisines.show(app, "scan_01.png")
    _voisines.change(app, "exp 1")
    grid(app)
    _coller.settled(app)
    start_with_lua(app)
    check.equal("no other scan.png in the grid", app.state()["count"], 4)
    before = _voisines.content(app, "scan_01.png.xmp")
    delete(app, "scan.png")
    check("scan.png is deleted", "scan.png" not in files(app), files(app))
    check("scan_01.png keeps its .xmp", _voisines.content(app, "scan_01.png.xmp") == before)
