"""Scans of negatives made from a scene that is known, for lot 12. Nothing here
is a photo."""

import subprocess

import numpy as np

WIDTH, HEIGHT = 900, 600
# gray card, in the frame of the photo: x, y, side
CARD = (430, 430, 60)


def scene(seed=1):
    """linear light, a landscape with a gray card and some colors"""
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:HEIGHT, 0:WIDTH].astype(np.float64)
    sky = np.stack([0.18 + 0.25 * y / 330, 0.32 + 0.25 * y / 330, 0.62 + 0.1 * y / 330], -1)
    wave = 0.5 + 0.5 * np.sin(x / 17.0 + seed) * np.sin(y / 11.0)
    ground = np.stack([0.05 + 0.09 * wave, 0.07 + 0.11 * wave, 0.02 + 0.04 * wave], -1)
    out = np.where((y < 330 + 25 * np.sin(x / 90.0 + seed))[..., None], sky, ground)
    for cx, cy, r, color in ((140, 440, 60, (0.42, 0.06, 0.04)), (270, 470, 45, (0.03, 0.05, 0.02)),
                             (650, 450, 65, (0.75, 0.72, 0.66)), (790, 440, 50, (0.05, 0.10, 0.35)),
                             (720, 110, 45, (0.92, 0.92, 0.90))):
        shade = 1.0 - 0.35 * (x - cx + y - cy) / (2.0 * r)
        inside = np.hypot(x - cx, y - cy) < r
        out[inside] = (np.array(color) * np.clip(shade, 0.4, 1.4)[..., None])[inside]
    cx, cy, side = CARD
    out[cy:cy + side, cx:cx + side] = 0.18
    return np.clip(out * (1.0 + rng.normal(0, 0.02, out.shape)), 5e-4, 1.0)


def negative(positive, color=True, holder="black", rebate=24, dusts=(), ev=0.0, light=1.0, seed=1):
    """linear scan of the film, with its bare edge and what holds it. dusts: x, y,
    radius in the photo. light: of the scanner. Returns the place of the photo."""
    if not color:
        positive = (positive @ np.array([0.3, 0.55, 0.15]))[..., None].repeat(3, 2)
    exposure = np.log10(np.maximum(positive, 1e-4) * 2.0 ** ev / 0.18)
    gamma = np.array([0.53, 0.62, 0.71]) if color else np.array([0.62] * 3)
    density = gamma * 0.16 * np.log1p(np.exp((exposure + 1.25) / 0.16))
    base = np.array([0.70, 0.36, 0.19]) if color else np.array([0.62] * 3)
    density += np.random.default_rng(seed).normal(0, 0.004, density.shape)
    y, x = np.mgrid[0:HEIGHT, 0:WIDTH]
    for cx, cy, r in dusts:
        density[np.hypot(x - cx, y - cy) < r] = 2.2
    edge = 40 if holder else 0
    at = edge + rebate
    out = np.empty((HEIGHT + 2 * at, WIDTH + 2 * at, 3))
    out[:] = {"black": 0.0008, "white": 1.0, None: 0.0}[holder]
    out[edge:out.shape[0] - edge, edge:out.shape[1] - edge] = base
    out[at:at + HEIGHT, at:at + WIDTH] = base * 10.0 ** -density
    out = np.clip(out * (light if holder != "white" else 1.0), 0, 1)
    return out, (at, at)


def srgb(linear):
    linear = np.clip(linear, 0, 1)
    return np.where(linear <= 0.0031308, 12.92 * linear, 1.055 * linear ** (1 / 2.4) - 0.055)


def save(path, picture, depth=16, options=()):
    """picture: as the file holds it, 0 to 1. depth 32 is of floats"""
    height, width = picture.shape[:2]
    # what is said of the input would be true of the file too
    kind = [] if depth == 32 else ["+define", "quantum:format"]
    raw = picture.astype("<f4").tobytes()
    subprocess.run(["convert", "-size", "%dx%d" % (width, height), "-depth", "32", "-define",
                    "quantum:format=floating-point", "-endian", "LSB", "rgb:-",
                    # the numbers as they are
                    "-set", "colorspace", "sRGB", *kind, "-depth", str(depth), "-type",
                    "TrueColor", "-compress", "none", *options, path], input=raw, check=True)
