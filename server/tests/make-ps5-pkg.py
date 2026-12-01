#!/usr/bin/env python3
"""Génère un faux PKG PS5 (en-tête FIH + CNT embarqué avec param.json et icon0), sans contenu de jeu.

Usage : make-ps5-pkg.py <fichier.pkg> <titre> <PPSA#####> [dlc]
"""
import io
import json
import struct
import sys

from PIL import Image

out, title, tid = sys.argv[1:4]
dlc = len(sys.argv) > 4
png = io.BytesIO()
Image.new("RGB", (64, 64), (200, 60, 90)).save(png, "PNG")
pj = json.dumps({"titleId": tid, "contentId": "UP0001-%s_00-FAKECONTENT00001" % tid, "contentVersion": "01.002.000",
                 "masterVersion": "01.00", "applicationCategoryType": 2 if dlc else 0,
                 "localizedParameters": {"defaultLanguage": "en-US", "en-US": {"titleName": title}}}).encode()
cnt_base = 0x2000
entries = [(0x2000, pj), (0x1200, png.getvalue())]
table_off = 0x400
body = b""
rows = b""
data_off = 0x800
for ident, blob in entries:
    rows += struct.pack(">IIIIII", ident, 0, 0, 0, data_off + len(body), len(blob)) + b"\0" * 8
    body += blob
cnt = bytearray(0x1000 + len(body) + 0x1000)
cnt[0:4] = b"\x7fCNT"
struct.pack_into(">I", cnt, 0x10, len(entries))
struct.pack_into(">I", cnt, 0x18, table_off)
cnt[0x40:0x40 + 36] = ("UP0001-%s_00-FAKECONTENT00001" % tid).encode()
cnt[table_off:table_off + len(rows)] = rows
cnt[data_off:data_off + len(body)] = body
head = bytearray(cnt_base)
head[0:4] = b"\x7fFIH"
struct.pack_into("<Q", head, 0x58, cnt_base)
struct.pack_into("<Q", head, 0xA0, len(cnt))
open(out, "wb").write(bytes(head) + bytes(cnt))
