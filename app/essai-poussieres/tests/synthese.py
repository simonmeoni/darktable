"""Images de synthèse : on y connaît exactement la place de chaque défaut."""

import numpy as np
from scipy import ndimage as nd


def ciel(h=800, l=1200, bruit=0.01, graine=0):
    """Ciel linéaire en dégradé, avec un bruit de capteur."""
    alea = np.random.default_rng(graine)
    y, x = np.mgrid[:h, :l]
    fond = 0.35 + 0.2 * y / h + 0.05 * x / l
    return (fond * (1 + alea.normal(0, bruit, (h, l)))).astype(np.float32)


def poussiere(image, x, y, rayon, perte):
    """Ombre ronde au bord doux ; `perte` est la part de lumière perdue au centre."""
    yy, xx = np.ogrid[: image.shape[0], : image.shape[1]]
    d = np.hypot(xx - x, yy - y)
    bord = max(rayon * 0.25, 0.7)
    image *= (1 - perte / (1 + np.exp(np.clip((d - rayon) / bord, -50, 50)))).astype(
        np.float32
    )


def oiseau(image, x, y, envergure):
    """Silhouette en V, fine et presque noire."""
    e = envergure / 2
    for t in np.linspace(-1, 1, int(envergure * 4)):
        cx, cy = x + t * e, y - abs(t) * e * 0.6
        r = max(1.0, e * 0.18 * (1.2 - abs(t)))
        yy, xx = np.ogrid[: image.shape[0], : image.shape[1]]
        image[np.hypot(xx - cx, yy - cy) <= r] = 0.03


def film(h=700, l=1000, grain=5.0, graine=0):
    """Scan : fond en dégradé et grain un peu flou, comme sur une vraie pellicule."""
    alea = np.random.default_rng(graine)
    y, x = np.mgrid[:h, :l]
    fond = 90 + 60 * x / l + 20 * y / h
    g = nd.gaussian_filter(alea.normal(0, 1, (h, l)), 0.8)
    return (fond + g / g.std() * grain).astype(np.float32)


def grain_en(image, x, y, rayon, ecart):
    yy, xx = np.ogrid[: image.shape[0], : image.shape[1]]
    image[np.hypot(xx - x, yy - y) <= rayon] += ecart


def poil(image, x0, y0, longueur, courbure, epaisseur, ecart):
    """Trait courbe d'épaisseur constante."""
    masque = np.zeros(image.shape, bool)
    a, x, y = 0.4, float(x0), float(y0)
    yy, xx = np.mgrid[-3:4, -3:4]
    for _ in range(longueur * 2):
        x += np.cos(a) / 2
        y += np.sin(a) / 2
        a += courbure / 2
        i, j = round(float(y)), round(float(x))
        masque[i - 3 : i + 4, j - 3 : j + 4] |= np.hypot(xx, yy) <= epaisseur / 2
    image[masque] += ecart
    return masque


def en_rgb(image):
    return np.repeat(np.clip(image, 0, 255).astype(np.uint8)[..., None], 3, axis=2)
