#!/usr/bin/env python3
"""Builds catalog.json for Pocket Reader's "Get apps" screen.

Sources:
  * Cypher OS app bundle releases (made for Cypher OS: they return to the launcher)
  * M5Burner's public firmware list, Cardputer category (most do NOT know how to
    return to Cypher OS; the device warns before installing them)
Kept small so the Cardputer can parse it.
"""
import json, re, sys, urllib.request
from unidecode import unidecode

UA = {"User-Agent": "pocket-reader-catalog/1.0"}


def get(url):
    with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=90) as r:
        return r.read()


def short(s, n):
    s = unidecode(re.sub(r"\s+", " ", s or "")).strip()
    return s if len(s) <= n else s[: n - 3].rstrip() + "..."


def main(out):
    apps = []
    # Cypher OS bundle (GitHub releases)
    for repo in ("dkyazzentwatwa/cardputer-app-bundle",):
        try:
            rels = json.loads(get(f"https://api.github.com/repos/{repo}/releases?per_page=5"))
            seen = set()
            for rel in rels:
                for a in rel.get("assets", []):
                    n = a["name"]
                    if not n.endswith(".bin") or n in seen:
                        continue
                    seen.add(n)
                    nice = n[:-4].replace("-", " ").replace("_", " ").title()
                    apps.append({"n": nice, "a": repo.split("/")[0], "v": rel["tag_name"], "u": a["browser_download_url"],
                                 "z": a["size"], "c": 1, "d": "Cypher OS app bundle " + rel["tag_name"], "k": 999999})
        except Exception as e:
            print("bundle failed:", e)
    # M5Burner, Cardputer category
    try:
        fw = json.loads(get("https://m5burner-api.m5stack.com/api/firmware"))
        m5 = []
        for f in fw:
            if (f.get("category") or "").lower() != "cardputer":
                continue
            vers = [v for v in f.get("versions", []) if v.get("published") and v.get("file")]
            if not vers:
                continue
            v = vers[-1]
            m5.append({"n": short(f.get("name"), 40), "a": short(f.get("author"), 24), "v": short(v.get("version"), 16),
                       "u": "https://m5burner-cdn.m5stack.com/firmware/" + v["file"], "c": 0,
                       "d": short(f.get("description"), 160), "k": int(f.get("download") or 0)})
        m5.sort(key=lambda x: -x["k"])
        apps += m5[:160]
        print("m5burner cardputer entries:", len(m5))
    except Exception as e:
        print("m5burner failed:", e)
    # check the download host answers
    for a in apps[:1] + [x for x in apps if not x["c"]][:2]:
        try:
            req = urllib.request.Request(a["u"], headers={**UA, "Range": "bytes=0-15"})
            with urllib.request.urlopen(req, timeout=30) as r:
                print("download ok", r.status, a["n"], r.read(16).hex())
        except Exception as e:
            print("download check failed", a["n"], e)
    json.dump({"v": 1, "apps": apps}, open(out, "w"), separators=(",", ":"))
    print("apps:", len(apps), "bytes:", len(open(out).read()))
    # Line format for the device (no big JSON parse on a PSRAM-less ESP32):
    # name<TAB>author<TAB>version<TAB>size<TAB>cypher<TAB>downloads<TAB>url<TAB>description
    clean = lambda s: str(s).replace("\t", " ").replace("\n", " ").replace("\r", " ")
    with open(out.rsplit(".", 1)[0] + ".tsv", "w", encoding="ascii", errors="replace") as f:
        for a in apps:
            f.write("\t".join(clean(a.get(k, "")) for k in ("n", "a", "v", "z", "c", "k", "u", "d")) + "\n")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "catalog.json")
