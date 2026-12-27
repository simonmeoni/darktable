"""lot 8, "Imprimer…": one photo on one sheet, through CUPS. What CUPS
receives is a PDF: its page, its margins, the place of the photo and
its pixels are read there.

A private cupsd is started for that. CUPS_ROOT: the folder where the packages
cups-daemon and cups-client (and what they need) are unpacked, "/" when they are
installed. Without them only what is said without a printer is checked."""

import atexit
import glob
import json
import os
import re
import struct
import subprocess
import sys
import time
import zlib

import app as gui

sys.path.insert(0, gui.HERE)
from test_lot8_albums import pick, rows, take_keyboard  # noqa: E402
from test_lot8_export import choose, fill, preset, text  # noqa: E402
from test_lot8_pixels import cli, pixels  # noqa: E402

APP = {"pictures": 2, "raw": True}
MM = 72 / 25.4

PPD = """*PPD-Adobe: "4.3"
*FormatVersion: "4.3"
*FileVersion: "1.0"
*LanguageVersion: English
*LanguageEncoding: ISOLatin1
*PCFileName: "TEST.PPD"
*Manufacturer: "Test"
*Product: "(Test)"
*ModelName: "Test"
*ShortNickName: "Test"
*NickName: "Test"
*PSVersion: "(3010.000) 0"
*LanguageLevel: "3"
*ColorDevice: True
*DefaultColorSpace: RGB
*cupsFilter2: "application/pdf application/pdf 0 -"
*DefaultResolution: 300dpi
*HWMargins: 9 15 9 12
*OpenUI *PageSize: PickOne
*DefaultPageSize: Letter
*PageSize Letter/US Letter: ""
*PageSize A4/A4: ""
*PageSize A5/A5: ""
*PageSize A4.Borderless/A4 borderless: ""
*CloseUI: *PageSize
*OpenUI *PageRegion: PickOne
*DefaultPageRegion: Letter
*PageRegion Letter/US Letter: ""
*PageRegion A4/A4: ""
*PageRegion A5/A5: ""
*PageRegion A4.Borderless/A4 borderless: ""
*CloseUI: *PageRegion
*OpenUI *MediaType/Media: PickOne
*DefaultMediaType: Mat
*MediaType Mat/Papier mat: ""
*MediaType Brillant/Papier brillant: ""
*CloseUI: *MediaType
*DefaultImageableArea: Letter
*ImageableArea Letter: "9 15 603 780"
*ImageableArea A4: "9 15 586 830"
*ImageableArea A5: "9 15 411 583"
*ImageableArea A4.Borderless: "0 0 595.28 841.89"
*DefaultPaperDimension: Letter
*PaperDimension Letter: "612 792"
*PaperDimension A4: "595.28 841.89"
*PaperDimension A5: "419.53 595.28"
*PaperDimension A4.Borderless: "595.28 841.89"
"""


class Cups:
    """a server of our own: the other programs of this computer do not see it"""

    def __init__(self, app):
        self.root = os.environ.get("CUPS_ROOT", "/")
        self.dir = os.path.join(app.home, "cups")
        self.socket = os.path.join(self.dir, "sock")
        self.env = dict(app.env, CUPS_SERVER=self.socket)
        if self.root != "/":
            self.env["LD_LIBRARY_PATH"] = os.path.join(self.root, "usr/lib/x86_64-linux-gnu")
        self.process = None
        self.seen = 0

    def can_run(self):
        return os.path.exists(os.path.join(self.root, "usr/sbin/cupsd")) and os.getuid() == 0

    def start(self):
        for name in ("conf", "spool", "cache", "state", "log"):
            os.makedirs(os.path.join(self.dir, name), exist_ok=True)
        with open(self.dir + "/conf/cups-files.conf", "w") as f:
            f.write("User nobody\nGroup nogroup\nSystemGroup root\nFileDevice Yes\nServerRoot {0}/conf\n"
                    "ServerBin {1}/usr/lib/cups\nDataDir {1}/usr/share/cups\nRequestRoot {0}/spool\n"
                    "CacheDir {0}/cache\nStateDir {0}/state\nErrorLog {0}/log/error\nAccessLog {0}/log/access\n"
                    "PageLog {0}/log/page\nPrintcap {0}/printcap\n".format(self.dir, self.root.rstrip("/")))
        with open(self.dir + "/conf/cupsd.conf", "w") as f:
            f.write("LogLevel debug\nListen %s\nBrowsing Off\nWebInterface No\nPreserveJobFiles Yes\n"
                    "<Location />\nOrder allow,deny\nAllow all\n</Location>\n"
                    "<Policy default>\n<Limit All>\nOrder deny,allow\n</Limit>\n</Policy>\n" % self.socket)
        self.process = subprocess.Popen(
            [self.root + "/usr/sbin/cupsd", "-f", "-c", self.dir + "/conf/cupsd.conf", "-s",
             self.dir + "/conf/cups-files.conf"], env=self.env, stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL)
        atexit.register(self.stop)
        end = time.time() + 20
        while not os.path.exists(self.socket) and time.time() < end:
            time.sleep(0.05)

    def stop(self):
        if self.process:
            self.process.terminate()
            self.process.wait()
            self.process = None

    def admin(self, *options):
        subprocess.run([self.root + "/usr/sbin/lpadmin", *options], env=self.env, check=True,
                       capture_output=True)

    def add(self, name, description=None):
        ppd = os.path.join(self.dir, "test.ppd")
        with open(ppd, "w") as f:
            f.write(PPD)
        self.admin("-p", name, "-v", "file:/dev/null", "-P", ppd, "-E",
                   *(["-D", description] if description else []))

    def jobs(self):
        """the documents that CUPS was given, the last one at the end"""
        return sorted(glob.glob(self.dir + "/spool/d*-001"))

    def received(self, name):
        """the PDF of the only new job, that must be for this printer"""
        end = time.time() + 30
        while len(self.jobs()) == self.seen and time.time() < end:
            time.sleep(0.05)
        jobs = self.jobs()
        assert len(jobs) == self.seen + 1, jobs
        self.seen += 1
        while self.log().count(']="PRINTER=') < self.seen and time.time() < end:
            time.sleep(0.05)
        started = re.findall(r'\]="PRINTER=(\w+)', self.log())
        assert started[-1] == name and len(started) == self.seen, started
        with open(jobs[-1], "rb") as f:
            return f.read()

    def log(self):
        with open(self.dir + "/log/error", errors="replace") as f:
            return f.read()

    def options(self):
        """of the last job"""
        found = [line for line in self.log().split("\n") if "argv[5]=" in line]
        return found[-1] if found else ""


def printing(app):
    return json.loads(app.send("print"))


def until(app, test, timeout=60):
    end = time.time() + timeout
    while time.time() < end:
        found = printing(app)
        if test(found):
            return found
        time.sleep(0.05)
    raise AssertionError("still %s" % found)


def done(app):
    return until(app, lambda a: not a["printing"])


def sheet(app, name, timeout=10):
    assert app.wait(lambda s: s["sheet"] == name)["sheet"] == name, "no sheet " + name
    app.send("sleep 0.3")


def button(app, wanted, timeout=20):
    """what the button of the export says, once it says it"""
    end = time.time() + timeout
    while text(app, "app-exporter-print") != wanted and time.time() < end:
        time.sleep(0.05)
    return text(app, "app-exporter-print")


def open_print(app):
    take_keyboard(app)
    app.click_on("app-export")
    sheet(app, "exporter")
    button(app, "Imprimer…")
    app.click_on("app-exporter-print")
    sheet(app, "imprimer")
    end = time.time() + 20
    while not text(app, "app-imprimer-note") and time.time() < end:
        time.sleep(0.05)


def read_pdf(data):
    """page and photo, in mm from the bottom left, and the pixels"""
    page = [float(v) for v in re.search(rb"/MediaBox\s*\[([^\]]*)\]", data).group(1).split()]
    head = re.search(rb"/Subtype /Image.*?/Width (\d+)\s*/Height (\d+)\s*(.*?)/BitsPerComponent (\d+)"
                     rb".*?stream\n", data, re.S)
    place = None
    for start in re.finditer(rb"stream\n", data):
        try:
            body = zlib.decompressobj().decompress(data[start.end():], 2000)
        except zlib.error:
            body = data[start.end():start.end() + 2000]
        # moved, then made larger: darktable's own two lines
        place = place or re.search(rb"1 0 0 1 ([\d.-]+) ([\d.-]+) cm\s+([\d.]+) 0 0 ([\d.]+) 0 0 cm", body)
    x, y, w, h = (float(v) / MM for v in place.groups())
    return {"page": (page[2] / MM, page[3] / MM), "photo": (x, y, w, h),
            "size": (int(head.group(1)), int(head.group(2))), "bits": int(head.group(4)),
            "colors": head.group(3), "pages": len(re.findall(rb"/Type\s*/Page\b", data)),
            "pixels": zlib.decompressobj().decompress(data[head.end():])}


def near(found, wanted, most=0.3):
    return len(found) == len(wanted) and all(abs(a - b) <= most for a, b in zip(found, wanted))


def tmp_files():
    folder = os.environ.get("TMPDIR", "/tmp")
    return {f for f in os.listdir(folder) if f.startswith("app-print.")}


def test_no_printer(app, check):
    app.quit()
    app.cups = Cups(app)
    app.before = tmp_files()
    os.environ["CUPS_SERVER"] = app.cups.socket
    try:
        app.empty = True
        app.start()
    finally:
        del os.environ["CUPS_SERVER"]
    pick(app, 0)
    app.click_on("app-export")
    sheet(app, "exporter")
    check.equal("the button says it", button(app, "Imprimer : aucune imprimante trouvée"),
                "Imprimer : aucune imprimante trouvée")
    app.capture("sans-imprimante")
    app.click_on("app-exporter-print")
    app.send("sleep 0.3")
    check.equal("and does nothing", app.state()["sheet"], "exporter")
    preset(app, 1)
    check("not on Web", not app.where("app-exporter-print"))
    app.key("Escape")


def test_the_sheet(app, check):
    if not app.cups.can_run():
        print("  (no cupsd here: nothing is printed)")
        return
    app.cups.start()
    app.cups.add("Epson_photo")
    app.cups.add("Bureau", "Canon du salon")
    app.cups.admin("-d", "Epson_photo")
    # the app was not started again
    pick(app, 0, 1)
    app.click_on("app-export")
    sheet(app, "exporter")
    check.equal("one photo at a time", button(app, "Imprimer : une photo à la fois"),
                "Imprimer : une photo à la fois")
    app.key("Escape")
    app.wait(lambda s: not s["sheet"])
    pick(app, 0)
    open_print(app)
    said = text(app, "app-sheet-imprimer")
    check.equal("the default printer, A4 before the paper of the printer, its first kind of paper",
                printing(app)["lists"], ["Epson photo", "A4 (21 × 29,7 cm)", "Papier mat"])
    check("the size on the paper is said", re.search(r"Photo de 2\d(,\d)? × 1\d(,\d)? cm, à 300 dpi",
                                                    text(app, "app-imprimer-note")),
          text(app, "app-imprimer-note"))
    app.capture("imprimer")
    for word in ("print", "paper", "media", "margin", "size", "letter", "intent", "profile"):
        check("no English: " + word, word not in said.lower())
    choose(app, "app-imprimer-size", 3)
    check("30 x 20 does not fit on A4", "ne tient pas" in text(app, "app-imprimer-problem"))
    app.click_on("app-imprimer-go")
    app.send("sleep 0.3")
    check.equal("the button does nothing", (app.state()["sheet"], printing(app)["printing"]), ("imprimer", 0))
    app.capture("trop-grand")
    choose(app, "app-imprimer-size", 4)
    fill(app, "app-imprimer-size-text", "grand")
    check("a size that means nothing is said", "Écris une taille" in text(app, "app-imprimer-problem"))
    choose(app, "app-imprimer-size", 0)
    choose(app, "app-imprimer-margin", 0)
    check("a margin smaller than that of the printer is said", "bord blanc" in text(app, "app-imprimer-note"))
    choose(app, "app-imprimer-paper", 3)
    check("but not for a paper without a border", printing(app)["lists"][1].startswith("A4 sans bordure")
          and "bord blanc" not in text(app, "app-imprimer-note"), text(app, "app-imprimer-note"))
    choose(app, "app-imprimer-paper", 0)
    app.key("Escape")
    app.wait(lambda s: not s["sheet"])
    check.equal("Escape prints nothing", printing(app)["sent"], 0)


def test_one_print(app, check):
    if not app.cups.process:
        return
    pick(app, 0)
    photo = app.state()["photo"]
    open_print(app)
    choose(app, "app-imprimer-size", 1)
    choose(app, "app-imprimer-sharpen", 0)
    choose(app, "app-imprimer-medium", 1)
    app.click_on("app-imprimer-go")
    found = done(app)
    check("it is said", found["sent"] == 1 and "envoyée à l’imprimante" in found["printed"], found)
    app.send("sleep 0.3")
    app.capture("envoyee")
    check("no message of darktable is shown", not app.where("app-log"), app.send("text app-log"))
    pdf = read_pdf(app.cups.received("Epson_photo"))
    check.equal("one page", pdf["pages"], 1)
    check("A4 on its side", near(pdf["page"], (297, 210)), pdf["page"])
    x, y, w, h = pdf["photo"]
    check("inside 15 x 10 cm, and touching", w <= 150.2 and h <= 100.2 and (w > 149.7 or h > 99.7), (w, h))
    check("in the middle", near((x + w / 2, y + h / 2), (148.5, 105)), pdf["photo"])
    check("300 dpi", near(pdf["size"], (w / 25.4 * 300, h / 25.4 * 300), 1.5), pdf["size"])
    check.equal("8 bits, colors left to the printer", (pdf["bits"], b"DeviceRGB" in pdf["colors"]), (8, True))
    options = app.cups.options()
    for option in ("media=A4", "MediaType=Brillant"):
        check("CUPS is told " + option, option in options, options)
    ours = subprocess.run(["convert", "-size", "%dx%d" % pdf["size"], "-depth", "8", "rgb:-", "-depth", "16",
                           "rgb:-"], input=pdf["pixels"], capture_output=True, check=True).stdout
    app.photo = photo
    theirs = pixels(cli(app, "srgb.png", "--icc-type", "SRGB", "--width", "1771", "--height", "1181",
                        "--upscale", "true", conf=("plugins/imageio/format/png/bpp=8",)))
    check("the pixels are those of the export", len(ours) > 1000000 and ours == theirs,
          (len(ours), len(theirs)))
    tags = [t for t, in rows(app, "select t.name from data.tags t join tagged_images i on i.tagid = t.id"
                                  " where i.imgid = %d" % photo)] if has_data(app) else None
    check("the photo is known as printed", tags is None or "darktable|printed|Epson_photo" in tags, tags)


def has_data(app):
    """rows() may see the library only"""
    try:
        rows(app, "select 1 from data.tags limit 1")
        return True
    except Exception:
        return False


def swapped(data):
    """a PDF is big endian, ImageMagick as this computer"""
    out = bytearray(data)
    out[0::2], out[1::2] = data[1::2], data[0::2]
    return bytes(out)


def paper_profile():
    """of a printer whose tables are not the same for each intent: with curves
    and a matrix only, darktable has one answer for all of them"""
    def table(white):
        colors = bytearray()
        for i in range(8):  # L, a, b, each 0 or 1
            light, a, b = i >> 2, (i >> 1 & 1) - 0.5, (i & 1) - 0.5
            for v in (light + a + b / 2, light - a + b / 2, light - b):
                colors.append(round(white * min(max(v, 0), 1)))
        ramp = bytes(range(256)) * 3
        return (b"mft1\0\0\0\0" + bytes((3, 3, 2, 0)) + struct.pack(">9i", *[65536, 0, 0, 0] * 2, 65536)
                + ramp + bytes(colors) + ramp)

    def words(value):
        return b"desc\0\0\0\0" + struct.pack(">I", len(value) + 1) + value + b"\0" + bytes(78)

    white = b"XYZ \0\0\0\0" + struct.pack(">3i", 63190, 65536, 54061)
    tags = [(b"desc", words(b"Papier")), (b"cprt", b"text\0\0\0\0-\0\0\0"), (b"wtpt", white),
            (b"A2B0", table(255)), (b"B2A0", table(255)), (b"B2A1", table(200)), (b"B2A2", table(230))]
    index, body, at = b"", b"", 132 + 12 * len(tags)
    for name, value in tags:
        value += bytes(-len(value) % 4)
        index += name + struct.pack(">II", at + len(body), len(value))
        body += value
    head = (struct.pack(">I", at + len(body)) + b"lcms\x02\x10\0\0prtrRGB Lab " + bytes(12) + b"acsp" + bytes(28)
            + struct.pack(">3i", 63190, 65536, 54061))
    return head.ljust(128, b"\0") + struct.pack(">I", len(tags)) + index + body


def test_paper_profile(app, check):
    if not app.cups.process:
        return
    data = paper_profile()
    icc = os.path.join(app.home, "Papier.icc")
    # and where darktable-cli looks for it: elsewhere it takes sRGB
    os.makedirs(app.home + "/cli/color/out", exist_ok=True)
    for path in (icc, app.home + "/cli/color/out/Papier.icc"):
        with open(path, "wb") as f:
            f.write(data)
    seen = []
    for intent, name in ((0, "PERCEPTUAL"), (1, "RELATIVE_COLORIMETRIC")):
        open_print(app)
        if not intent:
            choose(app, "app-imprimer-color", 1)
            app.choose(icc)
            app.send("sleep 0.5")
        check("the profile of the paper is named, and kept", app.where("app-imprimer-icc-text"))
        choose(app, "app-imprimer-size", 1)
        choose(app, "app-imprimer-sharpen", 0)
        choose(app, "app-imprimer-intent", intent)
        app.capture("profil-" + name.lower())
        app.click_on("app-imprimer-go")
        check("sent", "envoyée" in done(app)["printed"])
        pdf = read_pdf(app.cups.received("Epson_photo"))
        check.equal("16 bits", pdf["bits"], 16)
        check("CUPS leaves the colors alone", "cm-calibration" in app.cups.options(), app.cups.options())
        theirs = pixels(cli(app, name + ".tif", "--icc-type", "FILE", "--icc-file",
                            app.home + "/cli/color/out/Papier.icc", "--icc-intent", name,
                            "--width", "1771", "--height", "1181", "--upscale", "true",
                            conf=("plugins/imageio/format/tiff/bpp=16", "plugins/imageio/format/tiff/compress=0")))
        check("the pixels of the export with %s" % name, len(theirs) > 1000000
              and swapped(pdf["pixels"]) == theirs, (len(pdf["pixels"]), len(theirs)))
        seen.append(theirs)
    check("the two intents differ, so the check can fail", seen[0] != seen[1])


def test_another_printer_and_paper(app, check):
    """as large as possible, and sharpened"""
    if not app.cups.process:
        return
    app.click_on("app-all-photos")
    pick(app, 0)
    open_print(app)
    choose(app, "app-imprimer-printer", 1)
    choose(app, "app-imprimer-paper", 1)
    choose(app, "app-imprimer-margin", 3)
    choose(app, "app-imprimer-color", 0)
    app.capture("a5")
    app.click_on("app-imprimer-go")
    found = done(app)
    check("to the other one", found["printed"].endswith("Canon du salon"), found)
    pdf = read_pdf(app.cups.received("Bureau"))
    check("A5", near(pdf["page"], (210, 148)), pdf["page"])
    x, y, w, h = pdf["photo"]
    check("2 cm on every side at least, exactly on two", min(x, y) > 19.7 and (near((x,), (20,)) or near((y,), (20,)))
          and near((2 * x + w, 2 * y + h), pdf["page"]), pdf["photo"])


def test_what_goes_wrong(app, check):
    if not app.cups.process:
        return
    # the original is gone
    raw = app.photos + "/a_raw.cr2"
    pick(app, 0)
    open_print(app)
    os.rename(raw, raw + ".away")
    sent = printing(app)["sent"]
    app.click_on("app-imprimer-go")
    found = done(app)
    check("an original that is gone is said", "original introuvable" in found["printed"]
          and found["sent"] == sent, found)
    os.rename(raw + ".away", raw)
    app.click_on("app-message-button")
    check("Réessayer prints it", until(app, lambda a: a["sent"] == sent + 1)["sent"] == sent + 1)
    app.cups.received("Bureau")
    said = app.send("text app-messages")
    check("by its description, and once", said.count("envoyée à l’imprimante") == 1
          and "Canon du salon" in said, said)
    # nothing but a print: quitting asks, and stops asking once it is sent
    open_print(app)
    app.click_on("app-imprimer-go")
    app.xdotool("key", "ctrl+q")
    end = time.time() + 5
    while "L’impression n’est pas finie" not in app.send("text app-messages") and time.time() < end:
        time.sleep(0.05)
    check("quitting asks", "L’impression n’est pas finie" in app.send("text app-messages")
          and printing(app)["printing"] == 1, app.send("text app-messages"))
    app.capture("quitter")
    check("it is printed all the same", done(app)["sent"] == sent + 2)
    app.cups.received("Bureau")
    app.send("sleep 0.3")
    check("the question goes with it", "pas finie" not in app.send("text app-messages"))
    # the printer is taken away while the photo is computed
    app.cups.add("Partante")
    open_print(app)
    choose(app, "app-imprimer-printer", 2)
    assert printing(app)["lists"][0] == "Partante", printing(app)
    app.click_on("app-imprimer-go")
    app.send("sleep 0.3")
    app.cups.admin("-x", "Partante")
    check("computed at that moment", printing(app)["printing"] == 1)
    found = done(app)
    check("a printer that goes meanwhile is said", "imprimante introuvable" in found["printed"], found)
    check.equal("without a PDF", tmp_files() - app.before, set())
    # the printer is taken away while the sheet is open
    open_print(app)
    choose(app, "app-imprimer-printer", 1)
    app.cups.admin("-x", "Bureau")
    app.click_on("app-imprimer-go")
    found = done(app)
    check("a printer that is gone is said", "imprimante introuvable" in found["printed"], found)
    app.send("sleep 0.3")
    app.capture("imprimante-partie")
    # one that takes nothing
    open_print(app)
    check("the other one is offered", printing(app)["lists"][0] == "Epson photo")
    subprocess.run([app.cups.root + "/usr/sbin/cupsreject", "Epson_photo"], env=app.cups.env, check=True)
    app.click_on("app-imprimer-go")
    found = done(app)
    check("a refusal is said, never a success", "refusée par l’imprimante" in found["printed"]
          and found["sent"] == sent + 2, found)
    # and the server itself
    open_print(app)
    app.cups.stop()
    app.click_on("app-imprimer-go")
    check("without CUPS too", "imprimante introuvable" in done(app)["printed"])
    app.click_on("app-export")
    sheet(app, "exporter")
    check("then there is no printer", button(app, "Imprimer : aucune imprimante trouvée").startswith(
          "Imprimer : aucune"))
    app.key("Escape")
    check.equal("no PDF is left", tmp_files() - app.before, set())


def test_quiet(app, check):
    app.cups.stop()
    said = [line for line in open(app.log.name, errors="replace")
            if "CRITICAL" in line and "gtk_widget_event" not in line]
    check("no error of GTK", not said, said[:4])
