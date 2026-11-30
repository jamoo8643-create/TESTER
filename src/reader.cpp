// Pocket Reader - the reading screen.
//
// Documents are plain text on the SD card, one paragraph per line, with
// headings written as "# Heading". Hard-wrapped text (raw Project Gutenberg
// files someone copied over) is detected and reflowed.
//
// Two ways to read:
//  * Page mode: reflowed pages, like a normal e-reader.
//  * Focus mode: one word at a time in a fixed spot, with one letter in red
//    for the eye to rest on, at a chosen words-per-minute speed.
#include "reader.h"
#include "ui.h"
#include "store.h"
#include <Preferences.h>
#include <vector>

using namespace ui;

namespace reader {

// ---------------------------------------------------------------- prefs
static Prefs P;
Prefs& prefs() { return P; }

void loadPrefs()
{
    Preferences p;
    p.begin("preader", true);
    if (p.getBytesLength("p") == sizeof(Prefs)) p.getBytes("p", &P, sizeof(Prefs));
    p.end();
    if (P.wpm < 60 || P.wpm > 1500) P.wpm = 300;
}

void savePrefs()
{
    Preferences p;
    p.begin("preader", false);
    p.putBytes("p", &P, sizeof(Prefs));
    p.end();
}

String lastPath()
{
    Preferences p;
    p.begin("preader", true);
    String s = p.getString("last", "");
    p.end();
    return s;
}

static void setLastPath(const String& s)
{
    Preferences p;
    p.begin("preader", false);
    p.putString("last", s);
    p.end();
}

struct FontDef { const char* name; const lgfx::IFont* f; uint8_t lineH; };
static const FontDef FONTS[] = {
    {"Small", &fonts::Font0, 10},
    {"Sans", &fonts::DejaVu9, 12},
    {"Sans large", &fonts::DejaVu12, 15},
    {"Serif", &fonts::FreeSerif9pt7b, 18},
    {"Huge", &fonts::DejaVu18, 21},
};
int fontCount() { return sizeof(FONTS) / sizeof(FONTS[0]); }
const char* fontName(int i) { return FONTS[i % fontCount()].name; }

// ---------------------------------------------------------------- document
struct Doc {
    File f;
    String path, title;
    uint32_t size = 0;
    bool hard = false;   // hard-wrapped source text
    uint8_t buf[4096];
    uint32_t bs = 0, bl = 0;

    bool open(const String& p)
    {
        path = p;
        f = SD.open(p);
        if (!f) return false;
        size = f.size();
        bs = bl = 0;
        sniff();
        title = store::readTitle(p);
        return true;
    }
    void close() { if (f) f.close(); }
    void fill(uint32_t p)
    {
        bs = p > 1024 ? p - 1024 : 0;
        f.seek(bs);
        bl = f.read(buf, sizeof(buf));
    }
    inline int at(uint32_t p)
    {
        if (p >= size) return -1;
        if (p < bs || p >= bs + bl) fill(p);
        if (p - bs >= bl) return -1;
        return buf[p - bs];
    }
    void sniff()
    {
        // Lines of 50-80 characters, again and again, mean the text was
        // wrapped by hand and single newlines are just spaces.
        int lines = 0, typical = 0, len = 0;
        uint32_t from = size > 12000 ? 3000 : 0, to = min(size, from + 8000);
        for (uint32_t p = from; p < to; p++) {
            int c = at(p);
            if (c == '\n') {
                if (len) { lines++; if (len >= 45 && len <= 80) typical++; }
                len = 0;
            } else if (c != '\r') {
                len++;
            }
        }
        hard = lines > 20 && typical * 10 > lines * 6;
    }
    bool isNl(uint32_t p) { int c = at(p); return c == '\n' || c == '\r'; }
    bool paraStartAt(uint32_t p)
    {
        if (p == 0) return true;
        if (!isNl(p - 1)) return false;
        if (!hard) return true;
        return p < 2 || isNl(p - 2);
    }
    // a newline at p that ends a paragraph (vs a soft wrap)
    bool paraBreakAt(uint32_t p)
    {
        if (!isNl(p)) return false;
        if (!hard) return true;
        uint32_t q = p + 1;
        if (at(p) == '\r' && at(q) == '\n') q++;
        return q >= size || isNl(q);
    }
    uint32_t skipBreaks(uint32_t p)
    {
        while (p < size && (isNl(p) || at(p) == ' ' || at(p) == '\t')) p++;
        return p;
    }
};

static Doc D;

// ---------------------------------------------------------------- layout
static uint8_t cw[128];
static int lineH = 12, paraGap = 4;
static const int TX = 5, TW = W - 10, TTOP = 3, TBOT = H - 11;

static void setupFont()
{
    const FontDef& fd = FONTS[P.font % fontCount()];
    canvas.setFont(fd.f);
    char s[2] = {0, 0};
    for (int c = 0; c < 128; c++) {
        s[0] = (c >= 32 && c < 127) ? c : '?';
        cw[c] = canvas.textWidth(s);
    }
    lineH = fd.lineH;
    paraGap = max(2, lineH / 3);
}

struct Line {
    uint32_t start = 0, textStart = 0, end = 0, next = 0;
    bool paraStart = false, paraEnd = false, heading = false;
    int h() const { return lineH + (paraEnd ? paraGap : 0); }
};

static Line layoutLine(uint32_t pos)
{
    Line l;
    l.start = pos;
    l.paraStart = D.paraStartAt(pos);
    uint32_t p = pos;
    while (p < D.size && (D.at(p) == ' ' || D.at(p) == '\t')) p++;
    if (l.paraStart && D.at(p) == '#' && D.at(p + 1) == ' ') {
        l.heading = true;
        p += 2;
    }
    l.textStart = p;
    int w = 0;
    uint32_t lastSpace = 0;
    bool haveSpace = false;
    while (true) {
        if (p >= D.size) { l.end = p; l.next = D.size; l.paraEnd = true; return l; }
        int c = D.at(p);
        if (c == '\n' || c == '\r') {
            if (D.paraBreakAt(p)) {
                l.end = p;
                l.paraEnd = true;
                l.next = D.skipBreaks(p);
                return l;
            }
            c = ' ';   // soft wrap
        }
        if (c == '\t') c = ' ';
        int cwid = cw[(c >= 32 && c < 127) ? c : '?'];
        if (w + cwid > TW || p - l.textStart > 250) {
            if (c == ' ') { l.end = p; l.next = p + 1; }
            else if (haveSpace) { l.end = lastSpace; l.next = lastSpace + 1; }
            else { l.end = max(p, l.textStart + 1); l.next = l.end; }
            while (l.next < D.size && D.at(l.next) == ' ') l.next++;
            // a line that ends right before a paragraph break owns the break
            if (l.next < D.size && D.isNl(l.next) && D.paraBreakAt(l.next)) {
                l.paraEnd = true;
                l.next = D.skipBreaks(l.next);
            }
            return l;
        }
        if (c == ' ') { lastSpace = p; haveSpace = true; }
        w += cwid;
        p++;
    }
}

static void drawLine(const Line& l, int y)
{
    char s[260];
    int n = 0;
    for (uint32_t p = l.textStart; p < l.end && n < 258; p++) {
        int c = D.at(p);
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c < 32 || c > 126) c = '?';
        s[n++] = c;
    }
    s[n] = 0;
    canvas.setTextColor(l.heading ? T.accent : T.fg);
    canvas.drawString(s, TX, y);
}

// Lays out (and optionally draws) the page starting at `start`.
static uint32_t page(uint32_t start, bool draw, uint32_t* words = nullptr)
{
    int y = TTOP;
    uint32_t p = start;
    bool first = true;
    if (draw) {
        canvas.setFont(FONTS[P.font % fontCount()].f);
        canvas.setTextDatum(top_left);
    }
    while (p < D.size) {
        Line l = layoutLine(p);
        if (!first && l.heading && l.paraStart) break;      // chapters start a page
        if (!first && y + lineH > TBOT) break;
        if (draw) drawLine(l, y);
        if (words) for (uint32_t q = l.textStart; q < l.end; q++) if (D.at(q) == ' ') (*words)++;
        if (words) (*words)++;
        y += l.h();
        p = l.next;
        first = false;
        if (l.next <= l.start) break;   // safety
    }
    return p;
}

// Start of the line that contains `x`.
static uint32_t lineStartFor(uint32_t x)
{
    if (x == 0) return 0;
    // back up to a paragraph start
    uint32_t a = x;
    int guard = 6000;
    while (a > 0 && !D.paraStartAt(a) && guard--) a--;
    uint32_t p = a;
    while (p < D.size) {
        Line l = layoutLine(p);
        if (l.next > x || l.next <= p) return p;
        p = l.next;
    }
    return p;
}

// The page that ends where the page at `x` begins.
static uint32_t prevPage(uint32_t x)
{
    if (x == 0) return 0;
    uint32_t back = 2500;
    for (int attempt = 0; attempt < 4; attempt++, back *= 2) {
        uint32_t a = x > back ? x - back : 0;
        while (a > 0 && a < x && !D.paraStartAt(a)) a++;
        if (a >= x) a = x > back ? x - back : 0;
        std::vector<Line> lines;
        uint32_t p = a;
        while (p < x && p < D.size) {
            Line l = layoutLine(p);
            lines.push_back(l);
            if (l.next <= p) break;
            p = l.next;
        }
        if (lines.empty()) return 0;
        int total = 0;
        int i = lines.size() - 1;
        uint32_t startAt = lines[i].start;
        for (; i >= 0; i--) {
            int need = total + lineH;   // this line must fit
            if (need > TBOT - TTOP && total > 0) break;
            total += lines[i].h();
            startAt = lines[i].start;
            if (lines[i].heading && lines[i].paraStart) return startAt;
        }
        if (i >= 0 || a == 0) return startAt;   // filled a page (or hit the top)
    }
    return x > 2000 ? lineStartFor(x - 2000) : 0;
}

// ---------------------------------------------------------------- chapters
struct Chap { uint32_t off; String title; };
static std::vector<Chap> toc;

static void loadToc()
{
    toc.clear();
    String tp = store::stateBase(D.path) + ".toc";
    File f = SD.open(tp);
    if (f && f.size() > 0) {
        String head = f.readStringUntil('\n');
        if (head.toInt() == (long)D.size) {
            while (f.available() && toc.size() < 800) {
                String l = f.readStringUntil('\n');
                int tab = l.indexOf('\t');
                if (tab > 0) toc.push_back({(uint32_t)l.substring(0, tab).toInt(), l.substring(tab + 1)});
            }
            f.close();
            return;
        }
    }
    if (f) f.close();
    if (D.size > 200000) busy("Finding chapters...", D.title);
    for (uint32_t p = 0; p + 2 < D.size && toc.size() < 800; p++) {
        if (D.at(p) == '#' && D.at(p + 1) == ' ' && (p == 0 || D.isNl(p - 1))) {
            String t;
            uint32_t q = p + 2;
            while (q < D.size && !D.isNl(q) && t.length() < 60) t += (char)D.at(q++);
            toc.push_back({p, t});
            p = q;
        }
        if ((p & 0x3FFFF) == 0) idle();
    }
    f = SD.open(tp, FILE_WRITE);
    if (f) {
        f.printf("%lu\n", (unsigned long)D.size);
        for (auto& c : toc) f.printf("%lu\t%s\n", (unsigned long)c.off, c.title.c_str());
        f.close();
    }
}

static int chapterAt(uint32_t pos)
{
    int lo = 0, hi = (int)toc.size() - 1, ans = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (toc[mid].off <= pos) { ans = mid; lo = mid + 1; } else hi = mid - 1;
    }
    return ans;
}

static uint32_t chapterEnd(uint32_t pos)
{
    int c = chapterAt(pos);
    if (c + 1 < (int)toc.size()) return toc[c + 1].off;
    return D.size;
}

// returns new offset, or -1 if cancelled
static int32_t pickChapter(uint32_t pos)
{
    if (toc.empty()) { toast("No chapters in this text"); return -1; }
    std::vector<Item> items;
    for (auto& c : toc) {
        Item it;
        it.label = c.title;
        it.sub = String((uint32_t)((uint64_t)c.off * 100 / max<uint32_t>(1, D.size))) + "%";
        items.push_back(it);
    }
    int i = list("Chapters", items, max(0, chapterAt(pos)), "Enter = jump    ` = back");
    return i < 0 ? -1 : (int32_t)toc[i].off;
}

// ---------------------------------------------------------------- common UI
static void statusBar(uint32_t pos, const String& right)
{
    canvas.fillRect(0, H - 10, W, 10, T.bg);
    canvas.setFont(FONT_SMALL);
    canvas.setTextDatum(bottom_left);
    canvas.setTextColor(T.dim);
    int c = chapterAt(pos);
    String left = c >= 0 ? toc[c].title : D.title;
    int maxChars = (W - 8 - right.length() * 6) / 6 - 1;
    if ((int)left.length() > maxChars) left = left.substring(0, max(0, maxChars - 2)) + "..";
    canvas.drawString(left, 4, H - 2);
    canvas.setTextDatum(bottom_right);
    canvas.drawString(right, W - 4, H - 2);
    canvas.setTextDatum(top_left);
    int pw = (int)((uint64_t)W * pos / max<uint32_t>(1, D.size));
    canvas.drawFastHLine(0, H - 1, W, T.panel);
    canvas.drawFastHLine(0, H - 1, pw, T.accent);
}

static String pct(uint32_t pos)
{
    return String((uint32_t)((uint64_t)pos * 100 / max<uint32_t>(1, D.size))) + "%";
}

static String minutesLeft(uint32_t from, uint32_t to)
{
    uint32_t words = (to > from ? to - from : 0) / 6;
    uint32_t mins = words / max<uint16_t>(60, P.wpm);
    if (mins < 1) return "<1 min";
    if (mins < 60) return String(mins) + " min";
    return String(mins / 60) + "h " + String(mins % 60) + "m";
}

static int32_t askGoto()
{
    String s;
    if (!input("Go to % of the text", s, false, 3)) return -1;
    int v = constrain(s.toInt(), 0, 100);
    uint32_t off = (uint32_t)((uint64_t)D.size * v / 100);
    while (off < D.size && off > 0 && !D.paraStartAt(off)) off++;
    return off >= D.size ? (D.size ? D.size - 1 : 0) : off;
}

static void showKeys(bool focus)
{
    if (focus)
        message("Focus mode keys",
                "Space/Enter  play / pause\n"
                "; .  (up/down)  slower / faster\n"
                ", /  (left/right)  back / ahead a sentence\n"
                "Tab  page mode    c  chapters    g  go to %\n"
                "m  highlight sentence   z  word size   t  theme\n"
                "s  stats    `  back to menu");
    else
        message("Page mode keys",
                "Space / Enter / . /  next page\n"
                "Del / ; ,  previous page\n"
                "Tab  focus mode (one word at a time)\n"
                "c  chapters   g  go to %   m  highlight page\n"
                "f  font size   t  theme   s  stats\n"
                "`  back to menu");
}

void showStats();   // in main.cpp

// ---------------------------------------------------------------- focus mode
struct Word {
    uint32_t start = 0, end = 0;
    bool heading = false, paraEnd = false;
};

static Word wordAt(uint32_t p)
{
    Word w;
    p = D.skipBreaks(p);
    w.start = p;
    if (D.paraStartAt(p) && D.at(p) == '#' && D.at(p + 1) == ' ') {
        w.heading = true;
        uint32_t q = p + 2;
        while (q < D.size && !D.isNl(q) && q - p < 120) q++;
        w.end = q;
        w.paraEnd = true;
        return w;
    }
    uint32_t q = p;
    while (q < D.size && q - p < 28) {
        int c = D.at(q);
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') break;
        // split very long hyphenated words at the hyphen
        if (c == '-' && q - p >= 8 && q + 1 < D.size && D.at(q + 1) != ' ') { q++; break; }
        q++;
    }
    w.end = q;
    uint32_t r = q;
    while (r < D.size && (D.at(r) == ' ' || D.at(r) == '\t')) r++;
    w.paraEnd = r >= D.size || (D.isNl(r) && D.paraBreakAt(r));
    return w;
}

static String wordText(const Word& w)
{
    String s;
    uint32_t from = w.heading ? w.start + 2 : w.start;
    for (uint32_t p = from; p < w.end; p++) {
        int c = D.at(p);
        s += (c >= 32 && c < 127) ? (char)c : ' ';
    }
    return s;
}

static uint32_t sentenceStart(uint32_t p)
{
    uint32_t q = p;
    int lim = 3000;
    while (q > 0 && lim--) {
        int c = D.at(q - 1);
        if (c == '\n' && D.paraBreakAt(q - 1)) break;
        if ((c == '.' || c == '!' || c == '?') && (D.at(q) == ' ' || D.isNl(q))) break;
        q--;
    }
    return D.skipBreaks(q);
}

static uint32_t sentenceBack(uint32_t p)
{
    uint32_t s = sentenceStart(p);
    if (p > s + 2) return s;                   // restart the current sentence
    return s >= 3 ? sentenceStart(s - 3) : 0;   // or go to the previous one
}

static uint32_t sentenceAhead(uint32_t p)
{
    uint32_t q = p;
    int lim = 3000;
    while (q < D.size && lim--) {
        int c = D.at(q);
        if (c == '\n' && D.paraBreakAt(q)) break;
        if ((c == '.' || c == '!' || c == '?') && (D.at(q + 1) == ' ' || D.isNl(q + 1))) { q++; break; }
        q++;
    }
    return D.skipBreaks(q);
}

static int pivotIndex(const String& w)
{
    int a = 0, b = w.length();
    while (a < b && !isalnum((unsigned char)w[a])) a++;
    while (b > a && !isalnum((unsigned char)w[b - 1])) b--;
    int n = b - a;
    int k = n <= 1 ? 0 : n <= 5 ? 1 : n <= 9 ? 2 : n <= 13 ? 3 : 4;
    return min((int)w.length() - 1, a + k);
}

static const lgfx::IFont* FOCUS_FONTS[3][3] = {
    {&fonts::FreeSans12pt7b, &fonts::DejaVu12, &fonts::DejaVu9},
    {&fonts::FreeSans18pt7b, &fonts::FreeSans12pt7b, &fonts::DejaVu12},
    {&fonts::FreeSansBold24pt7b, &fonts::FreeSans18pt7b, &fonts::FreeSans12pt7b},
};

static const int PIVOT_X = 98, WORD_Y = 60;

static void drawFocusWord(const String& w, bool heading)
{
    canvas.setTextDatum(middle_left);
    if (heading) {
        canvas.setFont(&fonts::FreeSans12pt7b);
        String t = w;
        if (canvas.textWidth(t) > W - 10) canvas.setFont(&fonts::DejaVu12);
        canvas.setTextDatum(middle_center);
        canvas.setTextColor(T.accent);
        // wrap long headings into two lines
        if (canvas.textWidth(t) > W - 10) drawWrapped(t, 6, WORD_Y - 16, W - 12, WORD_Y + 24, &fonts::DejaVu9, T.accent);
        else canvas.drawString(t, W / 2, WORD_Y);
        canvas.setTextDatum(top_left);
        return;
    }
    int pi = pivotIndex(w);
    String left = w.substring(0, pi), mid = w.substring(pi, pi + 1), right = w.substring(pi + 1);
    for (int i = 0; i < 3; i++) {
        canvas.setFont(FOCUS_FONTS[P.focusSize % 3][i]);
        int lw = canvas.textWidth(left), mw = canvas.textWidth(mid), rw = canvas.textWidth(right);
        int x0 = PIVOT_X - mw / 2 - lw;
        if ((x0 >= 3 && PIVOT_X + mw / 2 + rw <= W - 3) || i == 2) {
            if (x0 < 3) x0 = 3;
            canvas.setTextColor(T.fg);
            canvas.drawString(left, x0, WORD_Y);
            canvas.setTextColor(T.focus);
            canvas.drawString(mid, x0 + lw, WORD_Y);
            canvas.setTextColor(T.fg);
            canvas.drawString(right, x0 + lw + mw, WORD_Y);
            break;
        }
    }
    canvas.setTextDatum(top_left);
}

static void drawReticle()
{
    int top = WORD_Y - 26, bot = WORD_Y + 24;
    canvas.drawFastHLine(14, top, W - 28, T.panel);
    canvas.drawFastHLine(14, bot, W - 28, T.panel);
    canvas.drawFastVLine(PIVOT_X, top, 6, T.dim);
    canvas.drawFastVLine(PIVOT_X, bot - 5, 6, T.dim);
}

static void drawContext(uint32_t pos)
{
    // the text around the current word, shown while paused
    uint32_t a = pos > 70 ? pos - 70 : 0, b = min(D.size, pos + 110);
    while (a > 0 && a < pos && D.at(a) != ' ' && !D.isNl(a)) a++;
    String s;
    for (uint32_t p = a; p < b; p++) {
        int c = D.at(p);
        if (c == '\n' || c == '\r') c = ' ';
        if (c == '#' && p + 1 < D.size && D.at(p + 1) == ' ' && D.paraStartAt(p)) { p++; continue; }
        if (c < 32 || c > 126) continue;
        s += (char)c;
    }
    s.trim();
    drawWrapped(s, 8, WORD_Y + 30, W - 16, H - 13, &fonts::Font0, T.dim, 10);
}

static uint32_t focusLoop(uint32_t pos, bool& toPage, bool& quit)
{
    toPage = quit = false;
    bool playing = false;
    bool dirty = true;
    uint32_t nextAt = 0;
    uint32_t wordsSinceFlush = 0, playStartMs = 0, rampWords = 0;
    uint32_t lastSave = millis();
    Word cur = wordAt(pos);
    pos = cur.start;

    auto flushStats = [&]() {
        if (wordsSinceFlush) {
            store::addWords(wordsSinceFlush, playing ? millis() - playStartMs : 0);
            wordsSinceFlush = 0;
            playStartMs = millis();
        }
    };
    auto pause = [&]() {
        if (!playing) return;
        flushStats();
        playing = false;
        store::saveStats();
        store::savePos(D.path, {pos, 1});
        dirty = true;
    };

    while (true) {
        uint32_t now = millis();
        if (playing && now >= nextAt) {
            // advance
            Word nw = wordAt(cur.end);
            if (nw.start >= D.size) {
                pause();
                toast("The end", 1200);
            } else {
                cur = nw;
                pos = cur.start;
                if (!cur.heading) wordsSinceFlush++;
                if (wordsSinceFlush >= 40) flushStats();
                dirty = true;
            }
            String wt = wordText(cur);
            float mult = 1.0f;
            char last = wt.length() ? wt[wt.length() - 1] : ' ';
            if (last == '"' || last == '\'' || last == ')') last = wt.length() > 1 ? wt[wt.length() - 2] : last;
            if (cur.heading) mult = 4.0f;
            else if (cur.paraEnd) mult = 2.6f;
            else if (last == '.' || last == '!' || last == '?') mult = 2.2f;
            else if (last == ',' || last == ';' || last == ':' || last == '-') mult = 1.5f;
            if (wt.length() > 8) mult += 0.15f * min(6, (int)wt.length() - 8);
            if (rampWords < 6) { mult *= 1.0f + 0.15f * (6 - rampWords); rampWords++; }
            nextAt = now + (uint32_t)(60000.0f / P.wpm * mult);
            if (now - lastSave > 30000) { store::savePos(D.path, {pos, 1}); lastSave = now; }
        }
        if (dirty) {
            dirty = false;
            clear();
            // top line: chapter and time left in it
            canvas.setFont(FONT_SMALL);
            canvas.setTextDatum(top_left);
            canvas.setTextColor(T.dim);
            int c = chapterAt(pos);
            String chap = c >= 0 ? toc[c].title : D.title;
            if (chap.length() > 26) chap = chap.substring(0, 25) + "..";
            canvas.drawString(chap, 4, 3);
            canvas.setTextDatum(top_right);
            canvas.drawString(minutesLeft(pos, chapterEnd(pos)) + " left", W - 4, 3);
            drawReticle();
            drawFocusWord(wordText(cur), cur.heading);
            if (!playing) drawContext(pos);
            // bottom: speed and progress
            canvas.setFont(FONT_SMALL);
            canvas.setTextColor(playing ? T.dim : T.accent);
            canvas.setTextDatum(bottom_left);
            canvas.drawString(playing ? String(P.wpm) + " wpm" : String(P.wpm) + " wpm  PAUSED  space=play  i=keys", 4, H - 2);
            canvas.setTextDatum(bottom_right);
            canvas.setTextColor(T.dim);
            canvas.drawString(pct(pos), W - 4, H - 2);
            int pw = (int)((uint64_t)W * pos / max<uint32_t>(1, D.size));
            canvas.drawFastHLine(0, H - 1, W, T.panel);
            canvas.drawFastHLine(0, H - 1, pw, T.accent);
            canvas.setTextDatum(top_left);
            push();
        }
        Key k = getKey();
        if (!k.any) { delay(playing ? 1 : 10); continue; }
        if (k.esc) { pause(); quit = true; return pos; }
        if (k.enter || k.ch == ' ') {
            if (playing) pause();
            else { playing = true; rampWords = 0; playStartMs = millis(); nextAt = millis() + 250; dirty = true; }
        } else if (k.up || k.down) {
            int step = P.wpm >= 600 ? 50 : 25;
            P.wpm = constrain((int)P.wpm + (k.down ? step : -step), 100, 1200);
            savePrefs();
            dirty = true;
        } else if (k.left || k.del) {
            pos = sentenceBack(pos);
            cur = wordAt(pos);
            rampWords = 0;
            nextAt = millis() + 300;
            dirty = true;
        } else if (k.right) {
            pos = sentenceAhead(pos);
            cur = wordAt(pos);
            pos = cur.start;
            dirty = true;
        } else if (k.tab || k.ch == 'p') {
            pause();
            toPage = true;
            return pos;
        } else if (k.ch == 'c') {
            pause();
            int32_t o = pickChapter(pos);
            if (o >= 0) { cur = wordAt(o); pos = cur.start; }
            dirty = true;
        } else if (k.ch == 'g') {
            pause();
            int32_t o = askGoto();
            if (o >= 0) { cur = wordAt(o); pos = cur.start; }
            dirty = true;
        } else if (k.ch == 'm' || k.ch == 'h') {
            uint32_t a = sentenceStart(pos), b = sentenceAhead(pos);
            String s;
            for (uint32_t p = a; p < b && s.length() < 500; p++) {
                int ch = D.at(p);
                s += (ch >= 32 && ch < 127) ? (char)ch : ' ';
            }
            s.trim();
            store::addHighlight(D.title, D.path, a, s);
            bool was = playing;
            pause();
            toast("Highlight saved");
            if (was) { playing = true; playStartMs = millis(); nextAt = millis() + 300; }
            dirty = true;
        } else if (k.ch == 'z') {
            P.focusSize = (P.focusSize + 1) % 3;
            savePrefs();
            dirty = true;
        } else if (k.ch == 't') {
            P.theme = (P.theme + 1) % themeCount();
            setTheme(P.theme);
            savePrefs();
            dirty = true;
        } else if (k.ch == 'i' || k.ch == '?') {
            pause();
            showKeys(true);
            dirty = true;
        } else if (k.ch == 's') {
            pause();
            showStats();
            dirty = true;
        }
    }
}

// ---------------------------------------------------------------- page mode
static uint32_t pageLoop(uint32_t pos, bool& toFocus, bool& quit)
{
    toFocus = quit = false;
    std::vector<uint32_t> history;
    setupFont();
    pos = lineStartFor(pos);
    uint32_t end = 0;
    bool dirty = true;
    while (true) {
        if (dirty) {
            dirty = false;
            clear();
            end = page(pos, true);
            statusBar(pos, pct(pos) + "  " + minutesLeft(pos, chapterEnd(pos)));
            push();
        }
        Key k = getKey();
        if (!k.any) { delay(10); continue; }
        if (k.esc) { store::savePos(D.path, {pos, 0}); quit = true; return pos; }
        if (k.ch == ' ' || k.enter || k.down || k.right) {
            if (end < D.size) {
                uint32_t words = 0;
                page(pos, false, &words);
                store::addWords(words);
                history.push_back(pos);
                if (history.size() > 200) history.erase(history.begin());
                pos = end;
                store::savePos(D.path, {pos, 0});
                dirty = true;
            } else {
                toast("The end");
                dirty = true;
            }
        } else if (k.del || k.up || k.left) {
            if (pos == 0) continue;
            if (!history.empty()) { pos = history.back(); history.pop_back(); }
            else pos = prevPage(pos);
            store::savePos(D.path, {pos, 0});
            dirty = true;
        } else if (k.tab || k.ch == 'p') {
            store::savePos(D.path, {pos, 1});
            toFocus = true;
            return pos;
        } else if (k.ch == 'c') {
            int32_t o = pickChapter(pos);
            if (o >= 0) { pos = o; history.clear(); }
            setupFont();
            dirty = true;
        } else if (k.ch == 'g') {
            int32_t o = askGoto();
            if (o >= 0) { pos = lineStartFor(o); history.clear(); }
            dirty = true;
        } else if (k.ch == 'f') {
            P.font = (P.font + 1) % fontCount();
            savePrefs();
            setupFont();
            pos = lineStartFor(pos);
            history.clear();
            toast(String("Font: ") + fontName(P.font), 600);
            setupFont();
            dirty = true;
        } else if (k.ch == 't') {
            P.theme = (P.theme + 1) % themeCount();
            setTheme(P.theme);
            savePrefs();
            dirty = true;
        } else if (k.ch == 'm' || k.ch == 'h') {
            String s;
            for (uint32_t p = pos; p < end && s.length() < 600; p++) {
                int ch = D.at(p);
                if (ch == '\n' || ch == '\r') ch = ' ';
                s += (ch >= 32 && ch < 127) ? (char)ch : ' ';
            }
            s.trim();
            store::addHighlight(D.title, D.path, pos, s);
            toast("Page highlighted");
            dirty = true;
        } else if (k.ch == 'i' || k.ch == '?') {
            showKeys(false);
            setupFont();
            dirty = true;
        } else if (k.ch == 's') {
            showStats();
            setupFont();
            dirty = true;
        }
    }
}

// ---------------------------------------------------------------- entry
void open(const String& path, int32_t startOffset)
{
    if (!D.open(path)) {
        message("Can't open", path);
        return;
    }
    setLastPath(path);
    loadToc();
    store::Pos sp = store::loadPos(path);
    uint32_t pos = startOffset >= 0 ? (uint32_t)startOffset : sp.offset;
    if (pos >= D.size) pos = 0;
    bool focus = sp.mode == 255 ? P.startFocus : sp.mode == 1;
    if (D.size == 0) { message(D.title, "This file is empty."); D.close(); return; }
    while (true) {
        bool sw = false, quit = false;
        if (focus) pos = focusLoop(pos, sw, quit);
        else pos = pageLoop(pos, sw, quit);
        if (quit) break;
        if (sw) focus = !focus;
        store::savePos(path, {pos, (uint8_t)(focus ? 1 : 0)});
    }
    store::savePos(path, {pos, (uint8_t)(focus ? 1 : 0)});
    store::saveStats();
    D.close();
}

}  // namespace reader
