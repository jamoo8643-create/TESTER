// Pocket Reader - a reading-only "mini phone" for the M5Stack Cardputer ADV.
//
// Library of public-domain classics, page reading and one-word-at-a-time
// focus reading, Wikipedia with photos, web search, Ask AI, and a phone
// transfer page. Runs under the Cypher OS launcher (Fn+` returns to it).
#include <M5Cardputer.h>
#include <WiFi.h>
#include <algorithm>
#include "ui.h"
#include "store.h"
#include "net.h"
#include "reader.h"
#include "online.h"
#include "phone.h"
#include "clockapp.h"
#include "apps.h"

using namespace ui;

static const char* VERSION = "1.1.0";

// ---------------------------------------------------------------- stats
static uint32_t todayWords()
{
    auto& s = store::stats();
    return s.today == store::dayNumber() ? s.todayWords : 0;
}

static uint32_t currentStreak()
{
    auto& s = store::stats();
    uint32_t d = store::dayNumber();
    return (s.lastGoalDay && s.lastGoalDay + 1 >= d) ? s.streak : 0;
}

namespace reader {
void showStats()
{
    while (true) {
        auto& s = store::stats();
        clear();
        header("Reading stats");
        uint32_t t = todayWords();
        canvas.setFont(FONT_UI);
        canvas.setTextColor(T.fg);
        canvas.drawString("Today", 8, 24);
        canvas.setTextDatum(top_right);
        canvas.drawString(String(t) + " / " + String(s.goal) + " words", W - 8, 24);
        canvas.setTextDatum(top_left);
        int bw = W - 16;
        canvas.fillRoundRect(8, 42, bw, 8, 4, T.panel);
        canvas.fillRoundRect(8, 42, max(8, (int)min<uint32_t>(bw, (uint64_t)bw * t / max<uint32_t>(1, s.goal))), 8, 4,
                             t >= s.goal ? (uint16_t)0x4E8A : T.accent);
        uint32_t wpm = s.focusMs > 60000 ? (uint32_t)((uint64_t)s.focusWords * 60000 / s.focusMs) : 0;
        struct { const char* k; String v; } rows[] = {
            {"Streak", String(currentStreak()) + (currentStreak() == 1 ? " day" : " days") + "  (best " + String(s.bestStreak) + ")"},
            {"All time", String(s.totalWords) + " words"},
            {"Focus speed", wpm ? String(wpm) + " wpm average" : String("not enough data yet")},
            {"Set speed", String(reader::prefs().wpm) + " wpm"},
        };
        int y = 58;
        for (auto& r : rows) {
            canvas.setFont(&fonts::DejaVu9);
            canvas.setTextColor(T.dim);
            canvas.drawString(r.k, 8, y);
            canvas.setTextColor(T.fg);
            canvas.drawString(r.v, 80, y);
            y += 14;
        }
        if (!s.today) {
            canvas.setFont(&fonts::Font0);
            canvas.setTextColor(T.dim);
            canvas.drawString("Streaks start once WiFi sets the clock.", 8, y + 1);
        }
        footer("g = set daily goal    ` = back");
        push();
        Key k = waitKey();
        if (k.esc || k.enter) return;
        if (k.ch == 'g') {
            String v = String(s.goal);
            if (input("Daily goal (words)", v, false, 6)) {
                int g = v.toInt();
                if (g >= 100) { s.goal = g; store::saveStats(); }
            }
        }
    }
}
}  // namespace reader

// ---------------------------------------------------------------- library
struct Entry { String path, title, author; uint32_t size = 0; };

static std::vector<Entry> scanDir(const char* dir)
{
    std::vector<Entry> out;
    // bundled books carry a manifest with nice titles and authors
    File man = SD.open(String(dir) + "/library.txt");
    std::vector<String> listed;
    if (man) {
        while (man.available()) {
            String l = man.readStringUntil('\n');
            int a = l.indexOf('\t'), b = l.indexOf('\t', a + 1);
            if (a < 0) continue;
            Entry e;
            e.path = String(dir) + "/" + l.substring(0, a);
            e.title = b > 0 ? l.substring(a + 1, b) : l.substring(a + 1);
            e.author = b > 0 ? l.substring(b + 1) : String();
            e.author.trim();
            if (!SD.exists(e.path)) continue;
            listed.push_back(e.path);
            out.push_back(e);
        }
        man.close();
    }
    std::vector<Entry> extra;
    File d = SD.open(dir);
    if (d) {
        while (true) {
            File f = d.openNextFile();
            if (!f) break;
            String name = f.name();
            name = name.substring(name.lastIndexOf('/') + 1);
            bool isDir = f.isDirectory();
            uint32_t size = f.size();
            f.close();
            if (isDir || !name.endsWith(".txt") || name == "library.txt" || name.startsWith("_") || name.startsWith("."))
                continue;
            String path = String(dir) + "/" + name;
            if (std::find(listed.begin(), listed.end(), path) != listed.end()) continue;
            Entry e;
            e.path = path;
            e.title = store::readTitle(path);
            e.size = size;
            extra.push_back(e);
            if (extra.size() > 300) break;
        }
        d.close();
    }
    std::sort(extra.begin(), extra.end(), [](const Entry& a, const Entry& b) { return a.title < b.title; });
    out.insert(out.end(), extra.begin(), extra.end());
    return out;
}

static String progressText(const String& path)
{
    store::Pos p = store::loadPos(path);
    if (!p.offset) return "";
    File f = SD.open(path);
    if (!f) return "";
    uint32_t size = f.size();
    f.close();
    if (!size) return "";
    int pct = (int)((uint64_t)p.offset * 100 / size);
    return pct >= 99 ? String("finished") : String(pct) + "% read";
}

static void browseDir(const char* dir, const String& name)
{
    int sel = 0;
    while (true) {
        busy("Loading " + name + "...");
        std::vector<Entry> es = scanDir(dir);
        std::vector<Item> items;
        for (auto& e : es) {
            String sub = e.author;
            String pr = progressText(e.path);
            if (pr.length()) sub += (sub.length() ? "  -  " : "") + pr;
            items.push_back({e.title, sub});
        }
        char key = 0;
        sel = list(name, items, sel, "Enter=read  d=delete  `=back", "d", &key);
        if (sel < 0) return;
        if (key == 'd') {
            if (confirm("Delete \"" + es[sel].title + "\" from the SD card?")) {
                SD.remove(es[sel].path);
                store::forgetDoc(es[sel].path);
            }
            continue;
        }
        reader::open(es[sel].path);
    }
}

static int countTxt(const char* dir)
{
    int n = 0;
    File d = SD.open(dir);
    if (!d) return 0;
    while (true) {
        File f = d.openNextFile();
        if (!f) break;
        String name = f.name();
        name = name.substring(name.lastIndexOf('/') + 1);
        if (!f.isDirectory() && name.endsWith(".txt") && name != "library.txt" && !name.startsWith("_") && !name.startsWith(".")) n++;
        f.close();
    }
    d.close();
    return n;
}

static void library()
{
    struct Cat { const char* dir; const char* name; };
    static const Cat cats[] = {
        {store::BOOKS, "Books"}, {store::SHORT, "Short reads"}, {store::WIKI, "Wikipedia"},
        {store::WEB, "Web pages"}, {store::PHONE, "From your phone"}, {store::AI, "AI answers"},
    };
    int sel = 0;
    while (true) {
        std::vector<Item> items;
        for (auto& c : cats) {
            int n = countTxt(c.dir);
            items.push_back({c.name, String(n) + (n == 1 ? " item" : " items")});
        }
        sel = list("Library", items, sel);
        if (sel < 0) return;
        browseDir(cats[sel].dir, cats[sel].name);
    }
}

// ---------------------------------------------------------------- highlights
struct Hl { String title, path, text; uint32_t off; };

static void highlights()
{
    while (true) {
        std::vector<Hl> hs;
        File f = SD.open(store::HIGHLIGHTS);
        if (f) {
            while (f.available() && hs.size() < 400) {
                String l = f.readStringUntil('\n');
                int a = l.indexOf('\t'), b = l.indexOf('\t', a + 1), c = l.indexOf('\t', b + 1);
                if (a < 0 || b < 0 || c < 0) continue;
                hs.push_back({l.substring(0, a), l.substring(a + 1, b), l.substring(c + 1), (uint32_t)l.substring(b + 1, c).toInt()});
            }
            f.close();
        }
        std::reverse(hs.begin(), hs.end());
        std::vector<Item> items;
        for (auto& h : hs) items.push_back({h.text, h.title});
        int sel = list("Highlights", items, 0, "Enter=open  ` =back   (m saves one while reading)");
        if (sel < 0) return;
        clear();
        header(hs[sel].title);
        drawWrapped("\"" + hs[sel].text + "\"", 6, 22, W - 12, H - 14, &fonts::DejaVu9, T.fg, 11);
        footer("Enter = go there in the text    ` = back");
        push();
        Key k = waitKey();
        if (k.enter && SD.exists(hs[sel].path)) reader::open(hs[sel].path, hs[sel].off);
    }
}

// ---------------------------------------------------------------- settings
static void settings()
{
    auto& P = reader::prefs();
    int sel = 0;
    while (true) {
        String openWifi = store::cfg("open_wifi", "no");
        std::vector<Item> items = {
            {"Page font", reader::fontName(P.font)},
            {"Theme", themeName(P.theme)},
            {"Focus speed", String(P.wpm) + " words per minute"},
            {"Open books in", P.startFocus ? "Focus mode (one word at a time)" : "Page mode"},
            {"Focus word size", P.focusSize == 0 ? "Small" : P.focusSize == 1 ? "Normal" : "Large"},
            {"Brightness", String(P.bright * 100 / 255) + "%"},
            {"Rotate screen", "turn it 180 degrees"},
            {"Daily goal", String(store::stats().goal) + " words"},
            {"Join open WiFi", openWifi == "yes" ? "Yes (may hit sign-in pages)" : "No, only saved networks"},
            {"Wikipedia language", store::cfg("wiki_lang", "en")},
            {"About", String("Pocket Reader ") + VERSION},
        };
        sel = list("Settings", items, sel, "Enter = change    ` = back");
        if (sel < 0) { reader::savePrefs(); return; }
        switch (sel) {
        case 0: P.font = (P.font + 1) % reader::fontCount(); break;
        case 1: P.theme = (P.theme + 1) % themeCount(); setTheme(P.theme); break;
        case 2: P.wpm = P.wpm >= 900 ? 150 : P.wpm + 50; break;
        case 3: P.startFocus = !P.startFocus; break;
        case 4: P.focusSize = (P.focusSize + 1) % 3; break;
        case 5: P.bright = P.bright >= 240 ? 30 : min(255, P.bright + 45); setBrightness(P.bright); break;
        case 6: setRotation(rotation() ^ 2); P.rot = rotation(); break;
        case 7: {
            String v = String(store::stats().goal);
            if (input("Daily goal (words)", v, false, 6) && v.toInt() >= 100) {
                store::stats().goal = v.toInt();
                store::saveStats();
            }
            break;
        }
        case 8: store::setCfg("open_wifi", openWifi == "yes" ? "no" : "yes"); break;
        case 9: {
            String v = store::cfg("wiki_lang", "en");
            if (input("Wikipedia language code (en, es, fr...)", v, false, 8)) { v.trim(); v.toLowerCase(); if (v.length()) store::setCfg("wiki_lang", v); }
            break;
        }
        case 10:
            message("About",
                    String("Pocket Reader ") + VERSION + "\nFree memory: " + String(ESP.getFreeHeap() / 1024) + " KB\n" +
                    "WiFi: " + (net::connected() ? net::ssid() + " " + net::ip() : String("offline")) + "\n" +
                    "Classic books: public domain, from Project Gutenberg.\nFn+` returns to Cypher OS.");
            break;
        }
        reader::savePrefs();
    }
}

// ---------------------------------------------------------------- home
static void home()
{
    int sel = 0;
    while (true) {
        String last = reader::lastPath();
        bool hasLast = last.length() && SD.exists(last);
        auto& st = store::stats();
        std::vector<Item> items;
        std::vector<int> ids;
        auto add = [&](int id, const String& l, const String& s) { items.push_back({l, s}); ids.push_back(id); };
        if (hasLast) {
            String pr = progressText(last);
            add(0, "Continue reading", store::readTitle(last) + (pr.length() ? "  -  " + pr : String("")));
        }
        add(1, "Library", "books, short reads, saved articles");
        add(2, "Wikipedia", "search and read, with photos");
        add(3, "Web search", "read any page as text");
        add(4, "Ask AI", "your PC or Claude, over WiFi");
        add(5, "Highlights", "passages you saved");
        add(6, "Today: " + String(todayWords()) + " / " + String(st.goal) + " words", String(currentStreak()) + " day streak");
        add(11, "Clock & alarms", clockapp::nowText() + "  -  " + clockapp::nextAlarmText());
        add(7, "Phone transfer", "send books and links from your phone");
        add(12, "Get apps", "download apps for Cypher OS");
        add(13, "My apps", "launch or remove Cypher OS apps");
        add(8, "WiFi", net::connected() ? "on " + net::ssid() : String("offline - looking for saved networks"));
        add(9, "Settings", "fonts, theme, speed, goal");
        add(10, "Return to Cypher OS", "or Fn+` anywhere");
        sel = list("Pocket Reader", items, min(sel, (int)items.size() - 1), "Enter = open    ; . = move");
        if (sel < 0) continue;
        switch (ids[sel]) {
        case 0: reader::open(last); break;
        case 1: library(); break;
        case 2: online::wikipedia(); break;
        case 3: online::webSearch(); break;
        case 4: online::askAI(); break;
        case 5: highlights(); break;
        case 6: reader::showStats(); break;
        case 7: phone::run(); break;
        case 8: net::wifiMenu(); break;
        case 9: settings(); break;
        case 12: apps::store(); break;
        case 13: apps::installed(); break;
        case 11: clockapp::screen(); setBrightness(reader::prefs().bright); break;
        case 10:
            if (!returnToCypher()) message("Cypher OS", "This copy wasn't started from Cypher OS, so there is nothing to return to.");
            break;
        }
        store::saveStats();
    }
}

void setup()
{
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);
    reader::loadPrefs();
    auto& P = reader::prefs();
    ui::begin(P.rot);
    P.rot = rotation();
    setTheme(P.theme);
    setBrightness(P.bright);

    clear();
    canvas.setFont(&fonts::FreeSans12pt7b);
    canvas.setTextDatum(middle_center);
    canvas.setTextColor(T.fg);
    canvas.drawString("Pocket", W / 2 - 34, H / 2 - 8);
    canvas.setTextColor(T.focus);
    canvas.drawString("R", W / 2 + 14, H / 2 - 8);
    canvas.setTextColor(T.fg);
    canvas.drawString("eader", W / 2 + 46, H / 2 - 8);
    canvas.setFont(&fonts::Font0);
    canvas.setTextColor(T.dim);
    canvas.drawString("loading library...", W / 2, H / 2 + 18);
    canvas.setTextDatum(top_left);
    push();

    if (!store::begin()) {
        message("No SD card", "Pocket Reader keeps its books on the SD card. Insert the card with the /reader folder and restart.");
    }
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.setHostname("pocket-reader");
    clockapp::begin();
    ui::backgroundTick = [] {
        net::tick();
        clockapp::tick();
    };
}

void loop()
{
    home();
}
