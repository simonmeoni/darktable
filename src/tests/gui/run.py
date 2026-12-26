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
import subprocess
import sys
import tempfile
import time
import traceback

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


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--darktable",
                        default=os.path.join(gui.SOURCE, "build", "bin", "darktable"))
    parser.add_argument("--out")
    parser.add_argument("--lang", help="fr_FR.UTF-8: darktable in French")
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
    for path in sorted(glob.glob(os.path.join(gui.HERE, "test_*.py"))):
        name = os.path.basename(path)[5:-3]
        if options.names and not any(n in name for n in options.names):
            continue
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
