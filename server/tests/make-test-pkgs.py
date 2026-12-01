#!/usr/bin/env python3
"""Génère de faux PKG de test (en-tête CNT minimal, SANS aucun contenu de jeu).

Chaque fichier ne contient qu'un PARAM.SFO, une icon0.png et une pic1.png fabriqués ici,
juste de quoi tester le scanner. Usage : make-test-pkgs.py <dossier de sortie>
"""
import io
import struct
import sys
from pathlib import Path

from PIL import Image


def png(color, size):
    b = io.BytesIO()
    Image.new("RGB", size, color).save(b, "PNG")
    return b.getvalue()


def sfo(fields):
    keys = b""
    data = b""
    index = b""
    for key, val in fields:
        koff = len(keys)
        keys += key.encode() + b"\0"
        if isinstance(val, int):
            raw, fmt, ln, mx = struct.pack("<I", val), 0x0404, 4, 4
        else:
            raw = val.encode() + b"\0"
            fmt, ln, mx = 0x0204, len(raw), (len(raw) + 3) // 4 * 4
            raw = raw.ljust(mx, b"\0")
        index += struct.pack("<HHIII", koff, fmt, ln, mx, len(data))
        data += raw
    key_start = 20 + len(index)
    keys = keys.ljust((len(keys) + 3) // 4 * 4, b"\0")
    data_start = key_start + len(keys)
    head = b"\0PSF" + struct.pack("<IIII", 0x101, key_start, data_start, len(fields))
    return head + index + keys + data


def pkg(entries):
    table_off = 0x2000
    body = 0x3000
    table = b""
    blobs = b""
    for eid, blob in entries:
        table += struct.pack(">IIIIII", eid, 0, 0, 0, body + len(blobs), len(blob)) + b"\0" * 8
        blobs += blob
    head = b"\x7fCNT" + b"\0" * 12
    head += struct.pack(">IHHI", len(entries), len(entries), len(entries), table_off)
    head = head.ljust(0x2000, b"\0")
    return head + table.ljust(0x1000, b"\0") + blobs


def main(out):
    out = Path(out)
    (out / "Nebula Drift").mkdir(parents=True, exist_ok=True)
    (out / "Autres").mkdir(exist_ok=True)

    base = [("APP_VER", "01.00"), ("CATEGORY", "gd"), ("CONTENT_ID", "UP0000-CUSA00001_00-NEBULADRIFT00000"),
            ("SYSTEM_VER", 0x05050000), ("TITLE", "Nebula Drift"), ("TITLE_ID", "CUSA00001")]
    patch = [("CATEGORY", "gp"), ("CONTENT_ID", "UP0000-CUSA00001_00-NEBULADRIFTPATCH0"),
             ("SYSTEM_VER", 0x06720000), ("TITLE", "Nebula Drift"), ("TITLE_ID", "CUSA00001"), ("VERSION", "01.04")]
    dlc = [("CATEGORY", "ac"), ("CONTENT_ID", "UP0000-CUSA00001_00-NEBULADRIFTDLC00"),
           ("TITLE", "Pack Anneaux de Cristal"), ("TITLE_ID", "CUSA00001"), ("VERSION", "01.00")]
    other = [("APP_VER", "01.02"), ("CATEGORY", "gd"), ("SYSTEM_VER", 0x07000000),
             ("TITLE", "Pixel Quarry"), ("TITLE_ID", "CUSA00002")]

    icon = png((60, 40, 140), (512, 512))
    pic1 = png((20, 120, 120), (1920, 1080))
    (out / "Nebula Drift" / "Nebula.Drift.CUSA00001.pkg").write_bytes(
        pkg([(0x1000, sfo(base)), (0x1200, icon), (0x1241, pic1)]))
    (out / "Nebula Drift" / "Nebula.Drift.Update.1.04.pkg").write_bytes(
        pkg([(0x1000, sfo(patch)), (0x1200, icon)]))
    (out / "Nebula Drift" / "Nebula.Drift.DLC.Anneaux.pkg").write_bytes(pkg([(0x1000, sfo(dlc))]))
    (out / "Autres" / "pixel_quarry.pkg").write_bytes(
        pkg([(0x1000, sfo(other)), (0x1200, png((140, 70, 30), (512, 512)))]))
    # PKG illisible : doit retomber sur le nom du fichier
    (out / "Autres" / "Hollow Signal [PPSA01234] v1.03.pkg").write_bytes(b"NOT A KNOWN PKG" * 100)
    print("OK ->", out)


if __name__ == "__main__":
    main(sys.argv[1])
