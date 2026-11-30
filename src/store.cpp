// Pocket Reader - SD card layout, config file and reading stats.
#include "store.h"
#include <SPI.h>
#include <Preferences.h>
#include <time.h>

namespace store {

static bool sdOk = false;
static SPIClass sdSpi(HSPI);
static std::vector<std::pair<String, String>> conf;

bool begin()
{
    sdSpi.begin(40, 39, 14, 12);   // SCK, MISO, MOSI, CS on Cardputer / ADV
    sdOk = SD.begin(12, sdSpi, 25000000);
    if (!sdOk) return false;
    for (const char* d : {ROOT, BOOKS, SHORT, WIKI, WEB, AI, PHONE, STATE})
        if (!SD.exists(d)) SD.mkdir(d);
    loadConfig();
    loadStats();
    return true;
}

bool ok() { return sdOk; }

// ---------------------------------------------------------------- config
void loadConfig()
{
    conf.clear();
    File f = SD.open(CONFIG);
    if (!f) return;
    while (f.available()) {
        String l = f.readStringUntil('\n');
        l.trim();
        if (!l.length() || l[0] == '#') continue;
        int eq = l.indexOf('=');
        if (eq <= 0) continue;
        String k = l.substring(0, eq), v = l.substring(eq + 1);
        k.trim();
        v.trim();
        conf.push_back({k, v});
    }
    f.close();
}

String cfg(const char* key, const char* def)
{
    for (auto& kv : conf) if (kv.first == key && kv.second.length()) return kv.second;
    return def;
}

std::vector<String> cfgAll(const char* key)
{
    std::vector<String> out;
    for (auto& kv : conf) if (kv.first == key && kv.second.length()) out.push_back(kv.second);
    return out;
}

bool saveWifi(const String& ssid, const String& pass)
{
    // rewrite config.txt, replacing any line for the same network
    std::vector<String> lines;
    File f = SD.open(CONFIG);
    if (f) {
        while (f.available()) {
            String l = f.readStringUntil('\n');
            l.replace("\r", "");
            String t = l;
            t.trim();
            if (t.startsWith("wifi=") && t.substring(5, 5 + ssid.length() + 1) == ssid + "|") continue;
            lines.push_back(l);
        }
        f.close();
    }
    // put it right after the comment header so it is tried first
    size_t at = 0;
    while (at < lines.size() && lines[at].startsWith("#")) at++;
    lines.insert(lines.begin() + at, "wifi=" + ssid + "|" + pass);
    SD.remove(CONFIG);
    f = SD.open(CONFIG, FILE_WRITE);
    if (!f) return false;
    for (auto& l : lines) { f.print(l); f.print('\n'); }
    f.close();
    loadConfig();
    return true;
}

bool setCfg(const String& key, const String& value)
{
    std::vector<String> lines;
    bool done = false;
    File f = SD.open(CONFIG);
    if (f) {
        while (f.available()) {
            String l = f.readStringUntil('\n');
            l.replace("\r", "");
            String t = l;
            t.trim();
            if (t.startsWith(key + "=")) {
                if (done) continue;
                l = key + "=" + value;
                done = true;
            }
            lines.push_back(l);
        }
        f.close();
    }
    if (!done) lines.push_back(key + "=" + value);
    SD.remove(CONFIG);
    f = SD.open(CONFIG, FILE_WRITE);
    if (!f) return false;
    for (auto& l : lines) { f.print(l); f.print('\n'); }
    f.close();
    loadConfig();
    return true;
}

// ---------------------------------------------------------------- paths
String slugify(const String& s, size_t max)
{
    String o;
    bool dash = false;
    for (size_t i = 0; i < s.length() && o.length() < max; i++) {
        char c = s[i];
        if (isalnum((unsigned char)c)) {
            o += (char)tolower(c);
            dash = false;
        } else if (!dash && o.length()) {
            o += '-';
            dash = true;
        }
    }
    while (o.endsWith("-")) o.remove(o.length() - 1);
    if (!o.length()) o = "untitled";
    return o;
}

String stateBase(const String& docPath)
{
    uint32_t h = 2166136261u;   // FNV-1a
    for (size_t i = 0; i < docPath.length(); i++) { h ^= (uint8_t)docPath[i]; h *= 16777619u; }
    char buf[40];
    snprintf(buf, sizeof(buf), "%s/%08lx", STATE, (unsigned long)h);
    return buf;
}

String readTitle(const String& path)
{
    File f = SD.open(path);
    String t;
    if (f) {
        t = f.readStringUntil('\n');
        f.close();
        t.trim();
    }
    if (t.startsWith("# ")) return t.substring(2);
    String n = path.substring(path.lastIndexOf('/') + 1);
    if (n.endsWith(".txt")) n.remove(n.length() - 4);
    n.replace("-", " ");
    n.replace("_", " ");
    if (n.length()) n.setCharAt(0, toupper(n[0]));
    return n;
}

bool writeText(const String& path, const String& text)
{
    SD.remove(path);
    File f = SD.open(path, FILE_WRITE);
    if (!f) return false;
    f.print(text);
    f.close();
    return true;
}

Pos loadPos(const String& docPath)
{
    Pos p;
    File f = SD.open(stateBase(docPath) + ".pos");
    if (f) {
        String s = f.readStringUntil('\n');
        f.close();
        int sp = s.indexOf(' ');
        p.offset = s.toInt();
        if (sp > 0) p.mode = s.substring(sp + 1).toInt();
    }
    return p;
}

void savePos(const String& docPath, const Pos& p)
{
    String path = stateBase(docPath) + ".pos";
    File f = SD.open(path, FILE_WRITE);   // FILE_WRITE appends on ESP32 SD; recreate instead
    if (f) f.close();
    SD.remove(path);
    f = SD.open(path, FILE_WRITE);
    if (!f) return;
    f.printf("%lu %u\n", (unsigned long)p.offset, p.mode);
    f.close();
}

void forgetDoc(const String& docPath)
{
    String b = stateBase(docPath);
    SD.remove(b + ".pos");
    SD.remove(b + ".toc");
}

// ---------------------------------------------------------------- stats
static Stats st;
static uint32_t lastSave = 0;
static bool statsDirty = false;

Stats& stats() { return st; }

static uint32_t daysFromCivil(int y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (uint32_t)(era * 146097 + (int)doe - 719468);
}

uint32_t dayNumber()
{
    time_t now = time(nullptr);
    if (now > 1700000000) {
        struct tm lt;
        localtime_r(&now, &lt);
        return daysFromCivil(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
    }
    return st.today;   // clock not set yet: keep counting on the last known day
}

void loadStats()
{
    Preferences p;
    p.begin("prstats", true);
    if (p.getBytesLength("s") == sizeof(Stats)) p.getBytes("s", &st, sizeof(Stats));
    p.end();
    if (st.goal < 100) st.goal = 1500;
}

void saveStats()
{
    Preferences p;
    p.begin("prstats", false);
    p.putBytes("s", &st, sizeof(Stats));
    p.end();
    statsDirty = false;
    lastSave = millis();
}

void addWords(uint32_t n, uint32_t focusMs)
{
    uint32_t d = dayNumber();
    if (d != st.today) {
        st.today = d;
        st.todayWords = 0;
    }
    st.todayWords += n;
    st.totalWords += n;
    if (focusMs) {
        st.focusMs += focusMs;
        st.focusWords += n;
    }
    if (st.today && st.todayWords >= st.goal && st.lastGoalDay != st.today) {
        st.streak = (st.lastGoalDay + 1 == st.today) ? st.streak + 1 : 1;
        st.lastGoalDay = st.today;
        if (st.streak > st.bestStreak) st.bestStreak = st.streak;
    }
    statsDirty = true;
    if (millis() - lastSave > 20000) saveStats();
}

void addHighlight(const String& title, const String& docPath, uint32_t offset, const String& text)
{
    File f = SD.open(HIGHLIGHTS, FILE_APPEND);
    if (!f) return;
    String t = text;
    t.replace("\n", " ");
    f.printf("%s\t%s\t%lu\t%s\n", title.c_str(), docPath.c_str(), (unsigned long)offset, t.c_str());
    f.close();
}

}  // namespace store
