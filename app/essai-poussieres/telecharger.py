"""Télécharge le jeu de test dans data/ et vérifie chaque empreinte."""
import hashlib
import json
import sys
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ICI = Path(__file__).resolve().parent


def valide(contenu, photo):
    algo = "sha256" if "sha256" in photo else "md5"
    return hashlib.new(algo, contenu).hexdigest() == photo[algo]


def recuperer(photo):
    cible = ICI / "data" / photo["fichier"]
    if cible.exists() and valide(cible.read_bytes(), photo):
        return None
    try:
        requete = urllib.request.Request(photo["url"], headers={"User-Agent": "dust-study/1.0"})
        contenu = urllib.request.urlopen(requete, timeout=120).read()
    except OSError as erreur:
        return f"{photo['fichier']} : {erreur}"
    if not valide(contenu, photo):
        return f"{photo['fichier']} : empreinte différente"
    cible.parent.mkdir(parents=True, exist_ok=True)
    cible.write_bytes(contenu)
    return None


jeu = json.loads((ICI / "jeu_test.json").read_text())
photos = jeu["raw"] + jeu["scans"]
with ThreadPoolExecutor(6) as groupe:
    erreurs = [e for e in groupe.map(recuperer, photos) if e]
print(f"{len(photos) - len(erreurs)}/{len(photos)} fichiers vérifiés")
sys.exit("\n".join(erreurs) or 0)
