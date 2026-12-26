#!/usr/bin/env python3
"""Tests of the app's interface, on a virtual screen.

    src/tests/gui/run.py [--darktable build/bin/darktable] [--out DIR] [name ...]

One file per lot: test_<lot>.py, each with functions test_*(app, check). name
keeps the files whose name contains it. Every function gets the same running
app and leaves it in the photo view or the grid, no sheet open.

Needs Xvfb, xdotool and ImageMagick's import. Screenshots and logs go in --out,
never in the source tree.
"""

import argparse
import glob
import importlib.util
import os
import re
import subprocess
import sys
import tempfile
import time
import traceback
from concurrent.futures import ThreadPoolExecutor

import app as gui


class Check:
    def __init__(self):
        self.failed = 0
        self.passed = 0

    def __call__(self, what, ok, detail=""):
        if ok:
            self.passed += 1
        else:
            self.failed += 1
        print("  %s %s%s" % ("ok    " if ok else "FAILED", what,
                             "" if ok or detail == "" else " : %s" % (detail,)), flush=True)
        return ok

    def equal(self, what, found, expected):
        return self(what, found == expected, "%r, expected %r" % (found, expected))


def side_by_side(paths, options, out, start):
    """each file has its own app and its own screen: one process for each"""
    def one(path):
        name = os.path.basename(path)[5:-3]
        return subprocess.run([sys.executable, os.path.abspath(__file__), "--jobs", "1",
                               "--darktable", options.darktable, "--out", out, name],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    ok = failed = 0
    with ThreadPoolExecutor(options.jobs) as pool:
        for done in pool.map(one, paths):
            body, _, last = done.stdout.rstrip("\n").rpartition("\n")
            print(body, flush=True)
            counts = re.match(r"(\d+) ok, (\d+) failed", last)
            if not counts:
                print(last)
            ok += int(counts[1]) if counts else 0
            failed += int(counts[2]) if counts else 1
    print("%d ok, %d failed, %.0f s, screenshots in %s" % (ok, failed, time.time() - start, out))
    return 1 if failed or not ok else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--darktable",
                        default=os.path.join(gui.SOURCE, "build", "bin", "darktable"))
    parser.add_argument("--out")
    parser.add_argument("--lang", help="fr_FR.UTF-8: darktable in French")
    parser.add_argument("--jobs", type=int, default=3, help="files run at the same time")
    parser.add_argument("names", nargs="*")
    options = parser.parse_args()
    out = os.path.abspath(options.out or tempfile.mkdtemp(prefix="app-gui-out-"))
    os.makedirs(out, exist_ok=True)

    if options.lang:
        os.environ["APP_GUI_LANG"] = options.lang
        known = subprocess.run(["locale", "-a"], capture_output=True, text=True).stdout
        if options.lang.lower().replace("-", "") not in known.lower().replace("-", ""):
            sys.exit("%s is missing: locale-gen %s" % (options.lang, options.lang))

    check = Check()
    start = time.time()
    paths = [p for p in sorted(glob.glob(os.path.join(gui.HERE, "test_*.py")))
             if not options.names or any(n in os.path.basename(p)[5:-3] for n in options.names)]
    if options.jobs > 1 and len(paths) > 1:
        return side_by_side(paths, options, out, start)
    for path in paths:
        name = os.path.basename(path)[5:-3]
        spec = importlib.util.spec_from_file_location(name, path)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        print(name, flush=True)
        app = None
        try:
            app = gui.App(os.path.abspath(options.darktable), out, name,
                          **getattr(module, "APP", {}))
            for key, test in list(vars(module).items()):
                if key.startswith("test_") and callable(test):
                    print(" %s" % key[5:], flush=True)
                    test(app, check)
        except Exception:
            traceback.print_exc()
            check("%s ran to its end" % name, False)
        finally:
            if app:
                app.close()
    print("%d ok, %d failed, %.0f s, screenshots in %s"
          % (check.passed, check.failed, time.time() - start, out))
    return 1 if check.failed or not check.passed else 0


if __name__ == "__main__":
    sys.exit(main())
