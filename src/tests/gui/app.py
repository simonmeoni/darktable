"""Runs the app in a private home on a virtual screen, and drives it.

Real mouse and keyboard events come from xdotool; what the app shows is read
through its probe (src/gui/app/app_probe.h), never from the pixels. There is
no window manager on the virtual screen.
"""

import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import queue
import re
import zlib

# on a Mac, for app/voir.py only: the real screen, and the probe without xdotool
MAC = sys.platform == "darwin"
HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
RAW = os.path.join(SOURCE, "src", "tests", "integration", "images", "mire1.cr2")


def _png(path, width, height, seed):
    """a small photo-like picture, made here so that none is kept in the tree"""
    r, g, b = [(seed * k) % 200 + 40 for k in (37, 71, 113)]
    rows = bytearray()
    for y in range(height):
        rows.append(0)
        shade = 0.4 + 0.6 * y / height
        for x in range(width):
            t = shade * (0.7 + 0.3 * x / width)
            rows += bytes((int(r * t), int(g * t), int(b * t)))

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n"
                + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(bytes(rows), 1)) + chunk(b"IEND", b""))


class App:
    def __init__(self, darktable, out, name, width=1500, height=950, pictures=40, conf=None,
                 raw=True, lang=None, names=(), empty=False, sidecar=None, keep=()):
        self.out = out
        self.name = name
        self.home = tempfile.mkdtemp(prefix="app-gui-")
        self.photos = os.path.join(self.home, "photos")
        os.mkdir(self.photos)
        # the raw first in the order of the names, always a copy
        if raw:
            shutil.copy(RAW, os.path.join(self.photos, "a_raw.cr2"))
        if sidecar:
            with open(sidecar) as f:
                text = f.read()
            if keep:
                text = re.sub(r"<rdf:li\b[^>]*darktable:operation=\"(\w+)\"[^>]*>",
                              lambda m: m.group(0) if m.group(1) in keep else
                              m.group(0).replace('darktable:enabled="1"', 'darktable:enabled="0"'),
                              text)
            with open(os.path.join(self.photos, "a_raw.cr2.xmp"), "w") as f:
                f.write(text)
        for i, other in enumerate(names):
            _png(os.path.join(self.photos, other), 300, 200, 60 + i)
        for i in range(pictures):
            _png(os.path.join(self.photos, "photo_%02d.png" % (i + 1)), 300, 200, i + 1)
        self.empty = empty
        self.darktable = darktable
        # "C" for darktable in English, "fr_FR.UTF-8" for the Mac of the user
        self.lang = lang or os.environ.get("APP_GUI_LANG", "C.UTF-8")
        self.conf = {"ui/show_welcome_screen": "FALSE", "ui_last/fullscreen": "FALSE",
                     "ui_last/maximized": "FALSE", "ui_last/window_x": "0",
                     "ui_last/window_y": "0", "ui_last/window_w": str(width),
                     "ui_last/window_h": str(height)}
        self.conf.update(conf or {})
        self.xvfb = None
        self.display = ""
        if not MAC:
            read, write = os.pipe()
            self.xvfb = subprocess.Popen(
                ["Xvfb", "-displayfd", str(write), "-screen", "0", "1600x1000x24",
                 "-nolisten", "tcp"],
                pass_fds=[write], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            os.close(write)
            with os.fdopen(read) as f:
                self.display = ":" + f.readline().strip()
        self.process = None
        open(os.path.join(out, name + ".log"), "wb").close()
        self.start()

    # paths given at the start after self.photos
    more = ()

    def start(self, conf=None):
        """starts darktable; again after quit(), on the same home"""
        run = os.path.join(self.home, "run")
        os.makedirs(run, mode=0o700, exist_ok=True)
        self.fifo = os.path.join(run, "probe")
        if os.path.exists(self.fifo):
            os.unlink(self.fifo)
        os.mkfifo(self.fifo)
        self.env = dict(os.environ, HOME=self.home, XDG_RUNTIME_DIR=run, DISPLAY=self.display,
                        GDK_BACKEND="x11", NO_AT_BRIDGE="1", LANG=self.lang,
                        LANGUAGE=self.lang.split("_")[0] if "_" in self.lang else "")
        for key in ("XDG_CONFIG_HOME", "XDG_CACHE_HOME", "WAYLAND_DISPLAY", "LC_ALL",
                    *(("DISPLAY", "GDK_BACKEND") if MAC else ())):
            self.env.pop(key, None)
        command = [self.darktable, "--disable-opencl", "--conf", "app/probe=" + self.fifo]
        if MAC:
            command += ["--configdir", os.path.join(self.home, "config"),
                        "--cachedir", os.path.join(self.home, "cache")]
        for key, value in {**self.conf, **(conf or {})}.items():
            command += ["--conf", "%s=%s" % (key, value)]
        if not self.empty:
            command += [self.photos, *self.more]
        self.log = open(os.path.join(self.out, self.name + ".log"), "ab")
        self.process = subprocess.Popen(command, env=self.env, stdout=subprocess.PIPE,
                                        stderr=self.log, cwd=self.home)
        self.answers = queue.Queue()
        self.events = []
        threading.Thread(target=self._read, args=(self.process, self.answers), daemon=True).start()
        # waits for the app to open its end
        self.probe = None
        for _ in range(600):
            try:
                self.probe = os.fdopen(os.open(self.fifo, os.O_WRONLY | os.O_NONBLOCK), "w")
                break
            except OSError:
                if self.process.poll() is not None:
                    raise RuntimeError("darktable stopped at its start, see " + self.log.name)
                time.sleep(0.1)
        if not self.probe:
            raise RuntimeError("the app did not open its probe in 60 s")
        os.set_blocking(self.probe.fileno(), True)
        self.send("ready")
        if MAC:
            return
        self.window = self._main_window()
        self.xdotool("windowfocus", self.window)
        # away from everything
        self.move(self.size()[0] // 2, 3)

    def _main_window(self):
        # the window of the start may still be there: it is small, and closes
        def area(window):
            try:
                g = self.xdotool("getwindowgeometry", "--shell", window)
            except subprocess.CalledProcessError:
                return 0
            g = dict(l.split("=") for l in g.split())
            return int(g["WIDTH"]) * int(g["HEIGHT"])
        return max(self.xdotool("search", "--onlyvisible", "--class", "darktable").split(),
                   key=area)

    def _read(self, process, answers):
        # not self.answers: the end of a run must not be read as that of the next
        for line in process.stdout:
            self.log.write(line)
            self.log.flush()
            if line.startswith(b"[app] "):
                answers.put(line[6:].decode().rstrip("\n"))
        answers.put(None)

    def send(self, line, timeout=90):
        """one line of the probe; returns what it answers after its name"""
        self.probe.write(line + "\n")
        self.probe.flush()
        name = line.split(" ")[0]
        while True:
            try:
                answer = self.answers.get(timeout=timeout)
            except queue.Empty:
                raise RuntimeError("no answer to '%s' in %d s, see %s"
                                   % (line, timeout, self._stacks())) from None
            if answer is None:
                raise RuntimeError("the app stopped at '%s', see %s" % (line, self.log.name))
            if answer.split(" ")[0] == name:
                return answer.partition(" ")[2]
            # said by itself, not in answer to this line
            self.events.append(answer)

    def _stacks(self):
        """where every thread of a frozen app is; a hang seldom comes twice"""
        path = os.path.join(self.out, "%s-frozen-%d.txt" % (self.name, self.process.pid))
        if not shutil.which("gdb"):
            return self.log.name
        with open(path, "wb") as f:
            subprocess.run(["gdb", "-p", str(self.process.pid), "-batch", "-ex",
                            "thread apply all bt 30"], stdout=f, stderr=subprocess.STDOUT,
                           timeout=180)
        return path

    def state(self):
        return json.loads(self.send("state"))

    def where(self, name):
        return json.loads(self.send("where " + name))

    def size(self):
        return self.state()["window"]

    def capture(self, name):
        path = os.path.join(self.out, "%s-%s.png" % (self.name, name))
        self.send("capture " + path)
        return path

    def pixels(self, name, x, y, width, height):
        """(r, g, b) of a part of the window, row after row"""
        path = self.capture(name)
        data = subprocess.run(["convert", path, "-crop", "%dx%d+%d+%d" % (width, height, x, y),
                               "+repage", "-alpha", "off", "-depth", "8", "rgb:-"],
                              check=True, capture_output=True).stdout
        return list(zip(data[::3], data[1::3], data[2::3]))

    def screenshot(self, name):
        """the screen itself: with the menus, that are windows of their own"""
        path = os.path.join(self.out, "%s-%s.png" % (self.name, name))
        subprocess.run(["import", "-window", "root", path], env=self.env, check=True)
        return path

    def wait(self, test, timeout=8.0):
        """the last state once test(state) is true, or at the end of the time"""
        end = time.time() + timeout
        while True:
            state = self.state()
            if test(state) or time.time() > end:
                return state
            time.sleep(0.05)

    def xdotool(self, *arguments):
        return subprocess.run(["xdotool", *map(str, arguments)], env=self.env, check=True,
                              capture_output=True, text=True).stdout

    def run_text(self, *command):
        return subprocess.run(command, env=self.env, check=True,
                              capture_output=True, text=True).stdout

    def run(self, *command):
        """a program on the virtual screen"""
        subprocess.run(command, env=self.env, check=True)

    def key(self, *keys):
        for key in keys:
            self.xdotool("key", "--clearmodifiers", key)
        self.send("sleep 0.1")

    def move(self, x, y):
        self.xdotool("mousemove", x, y)

    def click(self, x, y, button=1, repeat=1):
        self.xdotool("mousemove", x, y, "click", "--repeat", repeat, "--delay", 60, button)
        self.send("sleep 0.1")

    def click_on(self, name, button=1):
        """the middle of a widget, found by its name"""
        place = self.where(name)
        if not place:
            raise AssertionError("%s is not on screen" % name)
        self.click(place[0] + place[2] // 2, place[1] + place[3] // 2, button)

    def drag(self, x0, y0, x1, y1, steps=8):
        self.xdotool("mousemove", x0, y0, "mousedown", 1)
        for i in range(1, steps + 1):
            self.xdotool("mousemove", x0 + (x1 - x0) * i // steps, y0 + (y1 - y0) * i // steps)
            time.sleep(0.02)
        self.xdotool("mouseup", 1)
        self.send("sleep 0.1")

    def on_photo(self, u, v):
        """from a place of the photo as shown, 0 to 1, to the window"""
        x, y, width, height = self.state()["shown"]
        return round(x + u * width), round(y + v * height)

    def choose(self, path):
        """answers the open dialog of GTK"""
        end = time.time() + 10
        dialog = None
        while not dialog:
            time.sleep(0.2)
            try:
                windows = self.xdotool("search", "--onlyvisible", "--class", "darktable").split()
                other = [w for w in windows if w != self.window][-1]
                self.xdotool("windowfocus", other)
                time.sleep(0.2)
                if self.xdotool("getwindowfocus").strip() == other:
                    dialog = other
            except (IndexError, subprocess.CalledProcessError):
                # not there yet, or not ready for the focus
                pass
            if time.time() > end:
                raise AssertionError("the dialog does not take the focus")
        time.sleep(0.5)
        self.xdotool("key", "ctrl+l")
        self.xdotool("type", "--delay", "15", path)
        time.sleep(0.5)
        self.xdotool("key", "Return")
        time.sleep(0.5)
        # a folder is opened first, then chosen
        if os.path.isdir(path) and dialog in self.xdotool("search", "--onlyvisible", "--class", "darktable").split():
            self.xdotool("key", "Return")
            time.sleep(0.5)
        self.xdotool("windowfocus", self.window)

    def export(self, photo, xmp, name):
        """width, height and pixels of an export by darktable-cli"""
        path = os.path.join(self.home, name + ".ppm")
        subprocess.run([self.darktable + "-cli", photo, xmp, path, "--width", "900",
                        "--core", "--disable-opencl", "--library", ":memory:",
                        # the one of the app is in use
                        "--configdir", os.path.join(self.home, "cli"),
                        "--cachedir", os.path.join(self.home, "cli")],
                       env=self.env, check=True, capture_output=True)
        with open(path, "rb") as f:
            data = f.read()
        kind, width, height, most = data.split(None, 4)[:4]
        size = int(width) * int(height) * (6 if int(most) > 255 else 3)
        assert kind == b"P6"
        pixels = data[-size:]
        return int(width), int(height), pixels[::2] if int(most) > 255 else pixels

    def resize(self, width, height):
        self.xdotool("windowsize", "--sync", self.window, width, height)
        self.wait(lambda s: s["window"] == [width, height])
        self.send("sleep 0.3")

    def quit(self):
        """a clean end: what is kept for the next run is written"""
        self.probe.write("quit\n")
        self.probe.flush()
        code = self.process.wait(timeout=60)
        self.probe.close()
        return code

    def close(self):
        if self.process and self.process.poll() is None:
            self.process.kill()
            self.process.wait()
        if self.xvfb:
            self.xvfb.terminate()
            self.xvfb.wait()
        shutil.rmtree(self.home, ignore_errors=True)
