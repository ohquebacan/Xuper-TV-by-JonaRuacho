#!/usr/bin/env python3
"""Genera romfs/logos.tsv: nombre normalizado de canal -> URL de su logo.

Los datos vienen de iptv-org (https://github.com/iptv-org/api, dominio publico).
Se guarda solo lo necesario (paises de habla hispana, Brasil, Portugal, EE. UU.
y canales internacionales) para no bajar ~14 MB de JSON en la consola.
Uso: python3 tools/make_channel_logos.py [carpeta_con_channels_y_logos_json]
"""
import json, os, re, sys, unicodedata, urllib.request

API = "https://iptv-org.github.io/api/"
COUNTRIES = ["MX", "CO", "VE", "AR", "PE", "CL", "EC", "BO", "PY", "UY", "CR", "PA", "GT", "HN",
             "SV", "NI", "DO", "CU", "PR", "ES", "US", "BR", "PT", "INT", "UK", "GB", "FR", "IT", "DE"]
FORMATS = {"PNG", "JPEG", "WebP"}
OUT = os.path.join(os.path.dirname(__file__), "..", "romfs", "logos.tsv")


def load(folder, name):
    if folder:
        with open(os.path.join(folder, name), encoding="utf-8") as f:
            return json.load(f)
    with urllib.request.urlopen(API + name, timeout=60) as r:
        return json.load(r)


def normalize(name):
    """Mismo criterio que xs::logo_key en source/logos.cpp."""
    s = unicodedata.normalize("NFKD", name).encode("ascii", "ignore").decode().lower()
    s = re.sub(r"^\s*[a-z]{2,3}\s*[|:\-]\s*", "", s)          # "CO | Caracol" -> "Caracol"
    s = re.sub(r"\((.*?)\)|\[(.*?)\]", " ", s)
    s = re.sub(r"\b(hd|fhd|uhd|sd|4k|hevc|h265|720p|1080p|backup|alt|latino|latam)\b", " ", s)
    return re.sub(r"[^a-z0-9]", "", s)


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else None
    channels = load(folder, "channels.json")
    logos = load(folder, "logos.json")
    best = {}
    for logo in logos:
        if logo.get("format") not in FORMATS or not logo.get("url", "").startswith("https://"):
            continue
        w, h = logo.get("width") or 0, logo.get("height") or 0
        if w > 2048 or h > 2048:
            continue
        score = (logo.get("in_use", False), logo.get("feed") is None, min(w, 600) * min(h, 400))
        cur = best.get(logo["channel"])
        if cur is None or score > cur[0]:
            best[logo["channel"]] = (score, logo["url"])
    rank = {c: i for i, c in enumerate(COUNTRIES)}
    table = {}
    for ch in sorted(channels, key=lambda c: rank.get(c.get("country"), 99)):
        if ch.get("is_nsfw") or ch.get("closed") or ch["id"] not in best:
            continue
        if ch.get("country") not in rank:
            continue
        for name in [ch["name"], *ch.get("alt_names", [])]:
            key = normalize(name)
            if len(key) >= 2 and key not in table:
                table[key] = best[ch["id"]][1]
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8") as f:
        f.write("# Logos de canales: iptv-org (dominio publico). Generado por tools/make_channel_logos.py\n")
        for key in sorted(table):
            f.write(f"{key}\t{table[key]}\n")
    print(f"{len(table)} nombres -> {OUT}")


if __name__ == "__main__":
    main()
