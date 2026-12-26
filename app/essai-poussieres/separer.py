"""Sépare le jeu de test en photos de réglage et de contrôle, par tirage fixe.

À lancer une seule fois, avant tout réglage. Les scans d'une même pellicule
restent ensemble : leurs défauts et leur grain se ressemblent.
"""

import json
import random
from pathlib import Path

ICI = Path(__file__).resolve().parent
GRAINE = 20261226


def separer(jeu):
    alea = random.Random(GRAINE)
    lots = {"reglage": {"raw": [], "scans": []}, "controle": {"raw": [], "scans": []}}
    for avec in (True, False):
        noms = sorted(p["fichier"] for p in jeu["raw"] if p["poussieres"] is avec)
        alea.shuffle(noms)
        moitie = len(noms) // 2
        lots["reglage"]["raw"] += sorted(noms[:moitie])
        lots["controle"]["raw"] += sorted(noms[moitie:])
    scans = sorted(p["fichier"] for p in jeu["scans"] if not p["propre"])
    pellicules = sorted({Path(s).name.split("_")[0] for s in scans})
    alea.shuffle(pellicules)
    choisis = []
    for pellicule in pellicules:
        cote = "reglage" if len(choisis) < len(scans) // 2 else "controle"
        groupe = [s for s in scans if Path(s).name.split("_")[0] == pellicule]
        if cote == "reglage":
            choisis += groupe
        lots[cote]["scans"] += groupe
    for lot in lots.values():
        lot["scans"].sort()
    return lots


if __name__ == "__main__":
    jeu = json.loads((ICI / "jeu_test.json").read_text())
    sortie = json.dumps(separer(jeu), indent=2, ensure_ascii=False) + "\n"
    (ICI / "separation.json").write_text(sortie)
    print(sortie)
