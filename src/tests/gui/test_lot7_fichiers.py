"""lot 7, the files of Lightroom: twenty presets made here, those that are not
good, and what the sheet says of them. No preset of anybody is copied."""

import os

APP = {"pictures": 0}

HEAD = ('<x:xmpmeta xmlns:x="adobe:ns:meta/" x:xmptk="Adobe XMP Core 7.0-c000">\n'
        ' <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">\n')
CRS = 'xmlns:crs="http://ns.adobe.com/camera-raw-settings/1.0/"'
TAIL = ' </rdf:RDF>\n</x:xmpmeta>\n'


def _lists(name, curves):
    text = ""
    if name:
        text += ('   <crs:Name>\n    <rdf:Alt>\n     <rdf:li xml:lang="x-default">%s</rdf:li>\n'
                 '    </rdf:Alt>\n   </crs:Name>\n' % name)
    for key, points in curves.items():
        text += "   <crs:%s>\n    <rdf:Seq>\n" % key
        text += "".join("     <rdf:li>%d, %d</rdf:li>\n" % p for p in points)
        text += "    </rdf:Seq>\n   </crs:%s>\n" % key
    return text


def attributes(name, version, settings, curves={}, preset=True):
    """as Lightroom writes them now"""
    all_of_them = {"Version": "15.4", "ProcessVersion": version, **settings}
    if preset:
        all_of_them = {"PresetType": "Normal", "Cluster": "", "UUID": "0" * 31 + "7",
                       "SupportsAmount": "True", **all_of_them, "HasSettings": "True"}
    text = "".join('\n   crs:%s="%s"' % s for s in all_of_them.items())
    return (HEAD + '  <rdf:Description rdf:about=""\n    %s%s>\n%s  </rdf:Description>\n'
            % (CRS, text, _lists(name, curves)) + TAIL)


def elements(name, version, settings, curves={}):
    """as other programs, and older versions, write them"""
    text = "".join("   <crs:%s>%s</crs:%s>\n" % (k, v, k)
                   for k, v in {"Version": "7.0", "ProcessVersion": version, **settings}.items())
    return (HEAD + '  <rdf:Description rdf:about="" %s>\n%s%s  </rdf:Description>\n'
            % (CRS, text, _lists(name, curves)) + TAIL)


def lrtemplate(name, version, settings, curves={}):
    def value(v):
        if isinstance(v, bool):
            return str(v).lower()
        return '"%s"' % v if isinstance(v, str) else str(v)
    text = "".join("\t\t\t%s = %s,\n" % (k, value(v))
                   for k, v in {**settings, "ProcessVersion": version}.items())
    for key, points in curves.items():
        text += "\t\t\t%s = {\n%s\t\t\t},\n" % (
            key, "".join("\t\t\t\t%d,\n\t\t\t\t%d,\n" % p for p in points))
    return ('s = {\n\tid = "00000000-0000-4000-8000-000000000007",\n\tinternalName = "%s",\n'
            '\ttitle = "%s",\n\ttype = "Develop",\n\tvalue = {\n\t\tsettings = {\n%s\t\t},\n'
            '\t\tuuid = "00000000-0000-4000-8000-000000000008",\n\t},\n\tversion = 0,\n}\n'
            % (name, name, text))


FADED = {"ToneCurvePV2012": [(0, 24), (64, 70), (192, 200), (255, 240)]}
RGB = {"ToneCurvePV2012": [(0, 0), (255, 255)],
       "ToneCurvePV2012Red": [(0, 0), (128, 138), (255, 255)],
       "ToneCurvePV2012Green": [(0, 0), (255, 255)],
       "ToneCurvePV2012Blue": [(0, 18), (128, 122), (255, 240)]}

PRESETS = {
    "lumiere douce.xmp": attributes("Lumière douce", "11.0", {
        "Exposure2012": "+0.25", "Contrast2012": "-12", "Highlights2012": "-45",
        "Shadows2012": "+35", "Whites2012": "+8", "Blacks2012": "-6", "Texture": "+10",
        "Clarity2012": "-8", "Vibrance": "+14", "Saturation": "-3"}),
    "film passe.xmp": attributes("Film passé", "11.0", {
        "Contrast2012": "-20", "GrainAmount": "28", "GrainSize": "30", "GrainFrequency": "50",
        "PostCropVignetteAmount": "-14", "PostCropVignetteMidpoint": "50",
        "ToneCurveName2012": "Custom"}, FADED),
    "canaux.xmp": attributes("Canaux croisés", "11.0", {"Saturation": "+6"}, RGB),
    "noir et blanc.xmp": attributes("Noir et blanc franc", "11.0", {
        "ConvertToGrayscale": "True", "Contrast2012": "+30", "Clarity2012": "+20",
        "GrayMixerRed": "-10", "GrayMixerOrange": "+12", "GrayMixerBlue": "-30"}),
    "noir et blanc 2.xmp": attributes("Noir et blanc doux", "15.4", {
        "Treatment": "Black &amp; White", "ConvertToGrayscale": "True", "Shadows2012": "+22"}),
    "foret.xmp": attributes("Forêt", "11.0", {
        "HueAdjustmentGreen": "+24", "SaturationAdjustmentGreen": "-30",
        "LuminanceAdjustmentGreen": "-12", "HueAdjustmentYellow": "+16",
        "SaturationAdjustmentYellow": "-14", "Dehaze": "+9"}),
    "etalonnage.xmp": attributes("Bleu et sable", "11.0", {
        "SplitToningShadowHue": "215", "SplitToningShadowSaturation": "22",
        "SplitToningHighlightHue": "42", "SplitToningHighlightSaturation": "16",
        "SplitToningBalance": "+10", "ColorGradeMidtoneHue": "30", "ColorGradeMidtoneSat": "6",
        "ColorGradeShadowLum": "-5", "ColorGradeMidtoneLum": "0", "ColorGradeHighlightLum": "+4",
        "ColorGradeBlending": "50", "ColorGradeGlobalHue": "0", "ColorGradeGlobalSat": "0"}),
    "soir.xmp": attributes("Soir", "11.0", {
        "WhiteBalance": "Custom", "Temperature": "7200", "Tint": "+9", "Exposure2012": "-0.40"}),
    "ombre.xmp": attributes("Balance ombre", "11.0", {
        "WhiteBalance": "Shade", "Vibrance": "+8"}),
    "nettete.xmp": attributes("Net et propre", "11.0", {
        "Sharpness": "55", "SharpenRadius": "+1.0", "SharpenDetail": "25",
        "LuminanceSmoothing": "18", "ColorNoiseReduction": "25", "LensProfileEnable": "1",
        "DefringePurpleAmount": "3"}),
    "avec masque.xmp": attributes("Ciel dramatique", "15.4", {
        "Highlights2012": "-60", "Clarity2012": "+15", "LensBlurAmount": "20",
        "CameraProfile": "Adobe Landscape", "CropTop": "0.1", "CropLeft": "0.05",
        "CropBottom": "0.9", "CropRight": "0.95", "CropAngle": "1.5", "HasCrop": "True"}),
    "elements 1.xmp": elements("Éléments simples", "6.7", {
        "Exposure2012": "+0.30", "Contrast2012": "+18", "Saturation": "-12", "Vibrance": "+9"}),
    "elements 2.xmp": elements("Éléments et courbe", "10.0", {
        "ParametricShadows": "+12", "ParametricDarks": "-8", "ParametricLights": "+10",
        "ParametricHighlights": "-15", "Texture": "+20"}, FADED),
    "ancien 2003.xmp": elements("Ancien 2003", "5.0", {
        "Exposure": "+0.35", "Brightness": "+60", "Contrast": "+40", "Shadows": "8",
        "FillLight": "10", "HighlightRecovery": "20", "Saturation": "+5"}),
    "ancien 2010.xmp": attributes("Ancien 2010", "5.7", {
        "Exposure": "-0.15", "Brightness": "+50", "Contrast": "+25", "Shadows": "5",
        "Clarity": "+18", "Vibrance": "+20"}, {"ToneCurve": [(0, 0), (64, 56), (192, 196),
                                                             (255, 255)]}),
    "matin.lrtemplate": lrtemplate("Matin", "6.7", {
        "Exposure2012": 0.2, "Highlights2012": -30, "Shadows2012": 24, "Vibrance": 12,
        "EnableColorAdjustments": True}),
    "sepia.lrtemplate": lrtemplate("Sépia", "6.7", {
        "ConvertToGrayscale": True, "SplitToningShadowHue": 38, "SplitToningShadowSaturation": 25,
        "SplitToningHighlightHue": 45, "SplitToningHighlightSaturation": 18,
        "SplitToningBalance": 0}),
    "courbe.lrtemplate": lrtemplate("Courbe en S", "6.7", {"Contrast2012": 6}, {
        "ToneCurvePV2012": [(0, 0), (60, 48), (190, 204), (255, 255)]}),
    "vieux.lrtemplate": lrtemplate("Vieux tirage", "5.0", {
        "Exposure": -0.1, "Brightness": 42, "Contrast": 10, "Shadows": 3,
        "Saturation": -18, "GrainAmount": 35}),
    "teintes.lrtemplate": lrtemplate("Teintes chaudes", "6.7", {
        "HueAdjustmentOrange": -8, "SaturationAdjustmentOrange": 10,
        "LuminanceAdjustmentOrange": 12, "SaturationAdjustmentBlue": -35,
        "PostCropVignetteAmount": -20, "WhiteBalance": "As Shot"}),
}

BAD = {
    "vide.xmp": (b"", "vide"),
    "tronque.xmp": (PRESETS["foret.xmp"].encode()[:500], ""),
    "photo.xmp": (b"\xff\xd8\xff\xe0" + bytes(range(256)) * 8, ""),
    "bombe.xmp": (b'<?xml version="1.0"?><!DOCTYPE a [<!ENTITY a "aaaaaaaaaa"><!ENTITY b '
                  b'"&a;&a;&a;&a;&a;&a;&a;&a;"><!ENTITY c SYSTEM "file:///etc/passwd">]>'
                  b"<a>&b;&c;</a>", ""),
    "profond.xmp": (b"<a>" * 60000 + b"</a>" * 60000, ""),
    "enorme.xmp": (b"<a>" + b" " * (5 * 1024 * 1024) + b"</a>", ""),
    "code.lrtemplate": (b's = { value = { settings = { Exposure2012 = os.execute("touch '
                        b'PIRATE") } } }', ""),
    "sans reglage.xmp": (HEAD.encode() + b'<rdf:Description rdf:about=""/>' + TAIL.encode(), ""),
}


def make(folder, bad=True):
    """the twenty, in folders as a pack has them, and those that are not good"""
    os.makedirs(os.path.join(folder, "Sous-dossier"))
    for i, (name, text) in enumerate(PRESETS.items()):
        where = os.path.join(folder, "Sous-dossier") if i % 2 else folder
        with open(os.path.join(where, name), "w", encoding="utf-8") as f:
            f.write(text)
    for name, (data, _) in BAD.items() if bad else ():
        with open(os.path.join(folder, name), "wb") as f:
            f.write(data)


def presets(app):
    return app.state()["tools"]["prereglages"]


def read(app, path):
    """path given to the sheet; what could not be read"""
    app.send("prereglages-lire " + path)
    for _ in range(100):
        import json
        said = json.loads(app.send("prereglages-lire"))
        if not said["running"]:
            return said["errors"]
        app.send("sleep 0.2")
    raise AssertionError("the import does not end")


def test_folder(app, check):
    folder = os.path.join(app.home, "pack")
    os.mkdir(folder)
    make(folder)
    app.send("show grid")
    errors = read(app, folder)
    names = presets(app)["names"]
    check("the five of the app and the twenty are there", len(names) == 25, names)
    check("each bad file is named", all(any(e.startswith(n + " : ") for e in errors)
                                        for n in BAD), errors)
    check("and only those", len(errors) == len(BAD), errors)
    check("no code of a file has run", not os.path.exists(os.path.join(app.home, "PIRATE")))
    app.send("sleep 0.5")
    app.capture("feuille")
    read(app, folder)
    names = presets(app)["names"]
    check("the same ones again have another name", len(names) == 45 and "Forêt 2" in names, names)


def test_report(app, check):
    app.click_on("app-lr-0")
    check("a click opens its report", app.state()["sheet"] == "lr-bilan", app.state()["sheet"])
    app.send("sleep 0.5")
    app.capture("bilan")
    app.click_on("app-report-back")
    check("and back", app.state()["sheet"] == "lr", app.state()["sheet"])


def test_example(app, check):
    app.click_on("app-lr-example")
    app.wait(lambda s: s["sheet"] == "lr-bilan")
    app.send("sleep 0.5")
    app.capture("exemple")
    before = presets(app)["names"]
    app.click_on("app-report-remove")
    app.wait(lambda s: s["sheet"] == "lr")
    check("it is gone", len(presets(app)["names"]) == len(before) - 1, presets(app)["names"])


def test_chooser(app, check):
    path = os.path.join(app.home, "pack", "foret.xmp")
    if not os.path.exists(path):
        path = os.path.join(app.home, "pack", "Sous-dossier", "foret.xmp")
    app.send("sheet lr")
    app.click_on("app-lr-files")
    app.choose(path)
    app.wait(lambda s: s["sheet"] == "lr-bilan")
    check("a single good file opens its report", "Forêt 3" in presets(app)["names"],
          presets(app)["names"])


def test_kept(app, check):
    before = presets(app)["names"]
    app.quit()
    app.start()
    check("they are there the next time", presets(app)["names"] == before,
          presets(app)["names"])
    log = app.send("log")
    check("darktable had nothing to say", not log.strip("[]\" "), log)
