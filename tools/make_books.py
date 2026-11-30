#!/usr/bin/env python3
"""Fetch public-domain classics from Project Gutenberg and turn them into
Pocket Reader's format: plain ASCII, one paragraph per line, chapter headings
marked with "# ". Writes <out>/reader/books/*.txt and library.txt.

All titles below were first published before 1929 (translations included), so
they are public domain in the United States. The Project Gutenberg header and
license footer are removed, as their license allows when the trademark is not
used; see README for credit.
"""
import os, re, sys, time, urllib.request
from unidecode import unidecode

BOOKS = [
    # (gutenberg id, slug, title, author)
    (1342, "pride-and-prejudice", "Pride and Prejudice", "Jane Austen"),
    (158, "emma", "Emma", "Jane Austen"),
    (161, "sense-and-sensibility", "Sense and Sensibility", "Jane Austen"),
    (11, "alice-in-wonderland", "Alice's Adventures in Wonderland", "Lewis Carroll"),
    (1661, "adventures-of-sherlock-holmes", "The Adventures of Sherlock Holmes", "Arthur Conan Doyle"),
    (2852, "hound-of-the-baskervilles", "The Hound of the Baskervilles", "Arthur Conan Doyle"),
    (84, "frankenstein", "Frankenstein", "Mary Shelley"),
    (345, "dracula", "Dracula", "Bram Stoker"),
    (2701, "moby-dick", "Moby Dick", "Herman Melville"),
    (98, "a-tale-of-two-cities", "A Tale of Two Cities", "Charles Dickens"),
    (1400, "great-expectations", "Great Expectations", "Charles Dickens"),
    (46, "a-christmas-carol", "A Christmas Carol", "Charles Dickens"),
    (120, "treasure-island", "Treasure Island", "Robert Louis Stevenson"),
    (35, "the-time-machine", "The Time Machine", "H. G. Wells"),
    (36, "the-war-of-the-worlds", "The War of the Worlds", "H. G. Wells"),
    (76, "huckleberry-finn", "Adventures of Huckleberry Finn", "Mark Twain"),
    (74, "tom-sawyer", "The Adventures of Tom Sawyer", "Mark Twain"),
    (174, "picture-of-dorian-gray", "The Picture of Dorian Gray", "Oscar Wilde"),
    (16, "peter-pan", "Peter Pan", "J. M. Barrie"),
    (55, "wizard-of-oz", "The Wonderful Wizard of Oz", "L. Frank Baum"),
    (236, "the-jungle-book", "The Jungle Book", "Rudyard Kipling"),
    (1727, "the-odyssey", "The Odyssey", "Homer (tr. Samuel Butler)"),
    (1184, "count-of-monte-cristo", "The Count of Monte Cristo", "Alexandre Dumas"),
    (514, "little-women", "Little Women", "Louisa May Alcott"),
    (1260, "jane-eyre", "Jane Eyre", "Charlotte Bronte"),
    (768, "wuthering-heights", "Wuthering Heights", "Emily Bronte"),
    (215, "the-call-of-the-wild", "The Call of the Wild", "Jack London"),
    (103, "around-the-world-in-80-days", "Around the World in Eighty Days", "Jules Verne"),
    (164, "twenty-thousand-leagues", "Twenty Thousand Leagues Under the Sea", "Jules Verne"),
    (219, "heart-of-darkness", "Heart of Darkness", "Joseph Conrad"),
    (33, "the-scarlet-letter", "The Scarlet Letter", "Nathaniel Hawthorne"),
    (2554, "crime-and-punishment", "Crime and Punishment", "Fyodor Dostoevsky (tr. Constance Garnett)"),
    (2600, "war-and-peace", "War and Peace", "Leo Tolstoy (tr. Louise and Aylmer Maude)"),
    (1232, "the-prince", "The Prince", "Niccolo Machiavelli (tr. W. K. Marriott)"),
    (1497, "the-republic", "The Republic", "Plato (tr. Benjamin Jowett)"),
    (45, "anne-of-green-gables", "Anne of Green Gables", "L. M. Montgomery"),
    (244, "a-study-in-scarlet", "A Study in Scarlet", "Arthur Conan Doyle"),
]

SHORT_READS = [
    # 10-60 minute reads
    (1952, "the-yellow-wallpaper", "The Yellow Wallpaper", "Charlotte Perkins Gilman"),
    (7256, "the-gift-of-the-magi", "The Gift of the Magi", "O. Henry"),
    (11231, "bartleby-the-scrivener", "Bartleby, the Scrivener", "Herman Melville"),
    (41, "the-legend-of-sleepy-hollow", "The Legend of Sleepy Hollow", "Washington Irving"),
    (1080, "a-modest-proposal", "A Modest Proposal", "Jonathan Swift"),
    (71, "civil-disobedience", "Civil Disobedience", "Henry David Thoreau"),
    (902, "the-happy-prince", "The Happy Prince and Other Tales", "Oscar Wilde"),
    (132, "the-art-of-war", "The Art of War", "Sun Tzu (tr. Lionel Giles)"),
    (43, "jekyll-and-hyde", "Strange Case of Dr Jekyll and Mr Hyde", "Robert Louis Stevenson"),
    (1, "declaration-of-independence", "The Declaration of Independence", "Thomas Jefferson et al."),
]

HEAD_WORD = re.compile(r"^(CHAPTER|Chapter|BOOK|Book|PART|Part|VOLUME|Volume|LETTER|Letter|STAVE|Stave|"
                       r"ACT|SCENE|CANTO|EPILOGUE|Epilogue|PROLOGUE|Prologue|PREFACE|Preface|INTRODUCTION|"
                       r"Introduction|CONCLUSION|APPENDIX)\b")
ROMAN_TITLE = re.compile(r"^[IVXLC]+\.\s+[A-Z][A-Z0-9 ,'\-.:;!?\"()]+$")
BARE_NUM = re.compile(r"^([IVXLC]+|\d{1,3})\.?$")


def mirror_urls(gid):
    d = str(gid)
    sub = "/".join(d[:-1]) if len(d) > 1 else "0"
    yield f"https://www.gutenberg.org/cache/epub/{gid}/pg{gid}.txt"
    for host in ("https://gutenberg.pglaf.org", "https://aleph.gutenberg.org", "http://mirrors.xmission.com/gutenberg",
                 "https://gutenberg.readingroo.ms", "http://www.mirrorservice.org/sites/ftp.ibiblio.org/pub/docs/books/gutenberg"):
        yield f"{host}/cache/epub/{gid}/pg{gid}.txt"
        yield f"{host}/{sub}/{gid}/{gid}-0.txt"
        yield f"{host}/{sub}/{gid}/{gid}.txt"


def fetch(gid, cache, report=None):
    path = os.path.join(cache, f"pg{gid}.txt")
    if not os.path.exists(path) or os.path.getsize(path) < 1000:
        last = None
        for url in mirror_urls(gid):
            try:
                req = urllib.request.Request(url, headers={"User-Agent": "pocket-reader-build/1.0"})
                with urllib.request.urlopen(req, timeout=40) as r:
                    data = r.read()
                if len(data) < 1000:
                    continue
                with open(path, "wb") as f:
                    f.write(data)
                if report is not None:
                    report.append(f"   fetched {gid} from {url}")
                time.sleep(1)  # be polite
                break
            except Exception as e:
                last = e
        else:
            raise RuntimeError(f"no mirror worked ({last})")
    with open(path, "rb") as f:
        return f.read().decode("utf-8", errors="replace")


def title_ok(text, title):
    m = re.search(r"^Title:\s*(.+)$", text[:6000], re.M)
    if not m:
        return True
    got = re.sub(r"[^a-z ]", "", unidecode(m.group(1)).lower())
    words = [w for w in re.sub(r"[^a-z ]", "", title.lower()).split() if len(w) > 3 and w not in ("with", "from", "other", "tales")]
    return not words or any(w in got for w in words)


def body(text):
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    lines = text.split("\n")
    start, end = 0, len(lines)
    for i, l in enumerate(lines):
        if re.match(r"^\*\*\* ?START OF (THE|THIS) PROJECT GUTENBERG", l, re.I):
            start = i + 1
            break
    for i in range(len(lines) - 1, start, -1):
        if re.match(r"^\*\*\* ?END OF (THE|THIS) PROJECT GUTENBERG", lines[i], re.I):
            end = i
            break
    return lines[start:end]


def paragraphs(lines):
    paras, cur = [], []

    def flush():
        if not cur:
            return
        if any(l.startswith((" ", "\t")) for l in cur) and len(cur) > 1:
            paras.extend(l.strip() for l in cur if l.strip())   # verse, tables, letters
        else:
            paras.append(" ".join(l.strip() for l in cur))
        cur.clear()

    for l in lines:
        if l.strip() == "":
            flush()
        else:
            cur.append(l.rstrip())
    flush()
    return paras


def clean(p):
    p = re.sub(r"_([^_]+)_", r"\1", p)          # _italics_
    p = unidecode(p)
    p = re.sub(r"[ \t]+", " ", p).strip()
    return p


def is_heading(p):
    if len(p) > 80 or not p:
        return False
    return bool(HEAD_WORD.match(p) or ROMAN_TITLE.match(p) or BARE_NUM.match(p))


def convert(text, title, author):
    paras = [clean(p) for p in paragraphs(body(text))]
    paras = [p for p in paras if p and not re.fullmatch(r"[*. ]+", p)]
    out, i = [], 0
    while i < len(paras):
        p = paras[i]
        if is_heading(p):
            nxt = paras[i + 1] if i + 1 < len(paras) else ""
            # "CHAPTER I." followed by a short title line -> merge them
            if nxt and len(nxt) < 70 and not is_heading(nxt) and not re.search(r"[.!?\"']$", nxt) \
                    and not nxt.islower():
                p = p.rstrip(".") + ". " + nxt
                i += 1
            out.append(("H", p))
        else:
            out.append(("P", p))
        i += 1
    # contents lists: headings with almost no text before the next heading
    keep = []
    for k, (kind, p) in enumerate(out):
        if kind == "H":
            n, j = 0, k + 1
            while j < len(out) and out[j][0] == "P" and n < 400:
                n += len(out[j][1])
                j += 1
            if n < 400 and j < len(out) and out[j][0] == "H":
                continue
        keep.append((kind, p))
    lines = [f"# {title}", f"by {author}"]
    lines += [("# " + p) if kind == "H" else p for kind, p in keep]
    heads = sum(1 for kind, _ in keep if kind == "H")
    return "\n".join(lines) + "\n", heads


def build(entries, bdir, cache, report):
    os.makedirs(bdir, exist_ok=True)
    lib = []
    for gid, slug, title, author in entries:
        try:
            raw = fetch(gid, cache, report)
            if not title_ok(raw, title):
                report.append(f"SKIP {gid} {slug}: Gutenberg title does not match")
                continue
            txt, heads = convert(raw, title, author)
        except Exception as e:  # keep going; report it
            report.append(f"FAIL {gid} {slug}: {e}")
            continue
        with open(os.path.join(bdir, slug + ".txt"), "w", encoding="ascii", errors="replace") as f:
            f.write(txt)
        lib.append(f"{slug}.txt\t{title}\t{author}")
        report.append(f"ok {gid:5d} {slug:32s} {len(txt)//1024:5d} KB {heads:4d} chapters")
    with open(os.path.join(bdir, "library.txt"), "w") as f:
        f.write("\n".join(lib) + "\n")


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "sd"
    cache = sys.argv[2] if len(sys.argv) > 2 else "book-cache"
    os.makedirs(cache, exist_ok=True)
    report = []
    build(BOOKS, os.path.join(out, "reader", "books"), cache, report)
    build(SHORT_READS, os.path.join(out, "reader", "short"), cache, report)
    print("\n".join(report))


if __name__ == "__main__":
    main()
