// Pocket Reader - "Get apps".
//
// The catalog (catalog.tsv, built daily in CI from the Cypher OS app bundle
// and M5Burner's Cardputer list) is one app per line:
//   name \t author \t version \t size \t cypher(1/0) \t downloads \t url \t description
// Apps are saved to /cypher-puter/apps/<slug>.bin and listed in apps.json, so
// Cypher OS (which stays the boot launcher) can start them. Merged images
// (bootloader + partitions + app) are cut down to just the app, because Cypher
// OS only accepts the app image.
#include "apps.h"
#include "ui.h"
#include "net.h"
#include "store.h"
#include <ArduinoJson.h>
#include <algorithm>
#include <vector>

using namespace ui;

namespace apps {

static const char* APPS_DIR = "/cypher-puter/apps";
static const char* APPS_JSON = "/cypher-puter/apps/apps.json";
static const char* REMOVED_DIR = "/cypher-puter/apps/_removed";
static const char* CATALOG = "/reader/state/catalog.tsv";
static const char* CATALOG_URL = "https://raw.githubusercontent.com/jamoo8643-create/TESTER/pocket-reader-catalog/catalog.tsv";
static constexpr uint32_t MAX_APP = 0x4f0000;   // Cypher OS app slot (ota_1)

struct Entry {
    String name, author, version, url, desc;
    uint32_t size = 0, downloads = 0;
    bool cypher = false;
};

struct Row {   // kept small: 168+ apps on a PSRAM-less ESP32
    String name, sub;
    uint32_t offset;   // line start in catalog.tsv
    uint32_t downloads;
    bool cypher;
};

static std::vector<String> splitTabs(const String& line)
{
    std::vector<String> f;
    int start = 0;
    while (true) {
        int t = line.indexOf('\t', start);
        if (t < 0) { f.push_back(line.substring(start)); break; }
        f.push_back(line.substring(start, t));
        start = t + 1;
    }
    return f;
}

static bool parseLine(const String& line, Entry& e)
{
    auto f = splitTabs(line);
    if (f.size() < 7) return false;
    e.name = f[0]; e.author = f[1]; e.version = f[2];
    e.size = f[3].toInt(); e.cypher = f[4] == "1"; e.downloads = f[5].toInt();
    e.url = f[6]; e.desc = f.size() > 7 ? f[7] : "";
    e.url.trim(); e.desc.trim();
    return e.name.length() && e.url.startsWith("http");
}

static String sizeText(uint32_t b)
{
    if (b >= 1024 * 1024) return String(b / 1048576.0, 1) + " MB";
    return String((b + 1023) / 1024) + " KB";
}

static String slugFor(const String& name)
{
    String s = store::slugify(name, 28);
    return s.length() ? s : String("app");
}

static void progress(const String& title, uint32_t done, uint32_t total, const String& note)
{
    clear();
    header(title);
    canvas.setFont(FONT_UI);
    canvas.setTextColor(T.fg);
    canvas.setTextDatum(top_left);
    canvas.drawString(note, 8, 34);
    int w = W - 16;
    canvas.drawRect(8, 60, w, 14, T.dim);
    if (total) canvas.fillRect(10, 62, (int)((uint64_t)(w - 4) * std::min(done, total) / total), 10, T.accent);
    canvas.setFont(FONT_SMALL);
    canvas.setTextColor(T.dim);
    canvas.drawString(sizeText(done) + (total ? " of " + sizeText(total) : String("")), 8, 82);
    footer("` = cancel");
    push();
}

// ------------------------------------------------------------ catalog file
static bool refreshCatalog(String& err)
{
    if (!net::connected() && !net::ensure(true)) { err = "No WiFi"; return false; }
    busy("Getting app list...", "Cypher OS bundle + M5Burner");
    String url = store::cfg("app_catalog", CATALOG_URL);
    String tmp = String(CATALOG) + ".part";
    SD.remove(tmp);
    File f = SD.open(tmp, FILE_WRITE);
    if (!f) { err = "Can't write to the SD card"; return false; }
    size_t total = 0;
    net::Resp r = net::request(url, "GET", "", {}, [&](const uint8_t* b, size_t n) {
        f.write(b, n);
        total += n;
        return total < 512 * 1024;
    });
    f.close();
    if (!r.ok() || total < 50) {
        SD.remove(tmp);
        err = net::errorText(r);
        return false;
    }
    SD.remove(CATALOG);
    SD.rename(tmp, CATALOG);
    return true;
}

static bool loadRows(std::vector<Row>& rows, const String& filter)
{
    rows.clear();
    File f = SD.open(CATALOG);
    if (!f) return false;
    String lf = filter;
    lf.toLowerCase();
    while (f.available()) {
        uint32_t off = f.position();
        String line = f.readStringUntil('\n');
        Entry e;
        if (!parseLine(line, e)) continue;
        if (lf.length()) {
            String hay = e.name + " " + e.author + " " + e.desc;
            hay.toLowerCase();
            if (hay.indexOf(lf) < 0) continue;
        }
        Row r;
        r.name = e.name;
        r.sub = (e.cypher ? String("Cypher app  ") : String("")) + e.version + "  " + sizeText(e.size) +
                (e.cypher ? String("") : "  " + e.author);
        r.offset = off;
        r.downloads = e.cypher ? 0xFFFFFFFF : e.downloads;
        r.cypher = e.cypher;
        rows.push_back(r);
    }
    f.close();
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        if (a.cypher != b.cypher) return a.cypher;
        return a.downloads > b.downloads;
    });
    return true;
}

static bool readEntry(uint32_t offset, Entry& e)
{
    File f = SD.open(CATALOG);
    if (!f) return false;
    f.seek(offset);
    String line = f.readStringUntil('\n');
    f.close();
    return parseLine(line, e);
}

// ------------------------------------------------------------ apps.json
static bool loadAppsJson(JsonDocument& doc)
{
    File f = SD.open(APPS_JSON);
    if (!f) {
        doc["generated_by"] = "Pocket Reader";
        doc["apps"].to<JsonArray>();
        return true;
    }
    DeserializationError e = deserializeJson(doc, f);
    f.close();
    if (e) return false;
    if (!doc["apps"].is<JsonArray>()) doc["apps"].to<JsonArray>();
    return true;
}

static bool saveAppsJson(JsonDocument& doc)
{
    String tmp = String(APPS_JSON) + ".tmp";
    SD.remove(tmp);
    File f = SD.open(tmp, FILE_WRITE);
    if (!f) return false;
    size_t n = serializeJsonPretty(doc, f);
    f.close();
    if (n < 10) { SD.remove(tmp); return false; }
    String bak = String(APPS_JSON) + ".bak";
    if (SD.exists(APPS_JSON)) {
        SD.remove(bak);
        SD.rename(APPS_JSON, bak);
    }
    if (!SD.rename(tmp, APPS_JSON)) {
        if (SD.exists(bak)) SD.rename(bak, APPS_JSON);
        return false;
    }
    return true;
}

// ------------------------------------------------------------ image checks
// Length of the ESP32 app image at `base` in `f`, or 0 if it isn't one.
static uint32_t imageLength(File& f, uint32_t base, uint32_t fileSize)
{
    uint8_t h[24];
    f.seek(base);
    if (f.read(h, 24) != 24 || h[0] != 0xE9 || h[1] == 0 || h[1] > 16) return 0;
    uint32_t pos = base + 24;
    for (int i = 0; i < h[1]; i++) {
        uint8_t s[8];
        f.seek(pos);
        if (f.read(s, 8) != 8) return 0;
        uint32_t len = s[4] | (s[5] << 8) | (s[6] << 16) | ((uint32_t)s[7] << 24);
        if (len > fileSize) return 0;
        pos += 8 + len;
        if (pos > fileSize) return 0;
    }
    uint32_t len = pos - base;
    len = (len + 16) & ~15u;   // checksum byte, padded to 16
    if (h[23] == 1) len += 32; // appended SHA-256
    if (base + len > fileSize) return 0;
    return len;
}

// Finds the app inside a merged flash image (partition table at 0x8000).
static uint32_t mergedAppOffset(File& f, uint32_t fileSize)
{
    if (fileSize < 0x9000) return 0;
    for (uint32_t off = 0x8000; off < 0x8000 + 0xC00; off += 32) {
        uint8_t p[32];
        f.seek(off);
        if (f.read(p, 32) != 32) return 0;
        if (p[0] != 0xAA || p[1] != 0x50) return 0;
        if (p[2] == 0) {   // type app
            uint32_t o = p[4] | (p[5] << 8) | (p[6] << 16) | ((uint32_t)p[7] << 24);
            return o < fileSize ? o : 0;
        }
    }
    return 0;
}

static bool copyRange(File& src, uint32_t from, uint32_t len, const String& dst)
{
    SD.remove(dst);
    File o = SD.open(dst, FILE_WRITE);
    if (!o) return false;
    static uint8_t buf[2048];
    src.seek(from);
    uint32_t left = len;
    while (left) {
        size_t n = src.read(buf, std::min<uint32_t>(left, sizeof(buf)));
        if (!n) break;
        o.write(buf, n);
        left -= n;
        idle();
    }
    o.close();
    return left == 0;
}

// Turns the downloaded file into a plain app image at `dst`.
static bool prepareImage(const String& part, const String& dst, String& err)
{
    File f = SD.open(part);
    if (!f) { err = "download vanished"; return false; }
    uint32_t size = f.size();
    uint32_t base = mergedAppOffset(f, size);
    uint32_t len = imageLength(f, base, size);
    if (!len && base == 0) {
        // Not merged and not a valid image at 0: maybe a bootloader-only check failed.
        f.close();
        err = "That download isn't a Cardputer app image.";
        return false;
    }
    if (!len) { f.close(); err = "Couldn't find the app inside that firmware file."; return false; }
    if (len > MAX_APP) { f.close(); err = "That app is " + sizeText(len) + ", too big for Cypher OS's app slot (" + sizeText(MAX_APP) + ")."; return false; }
    bool ok;
    if (base == 0 && len == size) {
        f.close();
        SD.remove(dst);
        ok = SD.rename(part, dst);
    } else {
        busy("Unpacking app...", base ? "taking the app out of a full flash image" : "");
        ok = copyRange(f, base, len, dst);
        f.close();
        SD.remove(part);
    }
    if (!ok) err = "Couldn't write the app to the SD card.";
    return ok;
}

// ------------------------------------------------------------ install
static bool download(const Entry& e, const String& part, String& err)
{
    SD.remove(part);
    File f = SD.open(part, FILE_WRITE);
    if (!f) { err = "Can't write to the SD card"; return false; }
    uint32_t got = 0, lastDraw = 0;
    bool cancelled = false;
    progress("Downloading", 0, e.size, e.name);
    net::Resp r = net::request(e.url, "GET", "", {}, [&](const uint8_t* b, size_t n) {
        if (f.write(b, n) != n) return false;
        got += n;
        if (millis() - lastDraw > 250) {
            lastDraw = millis();
            progress("Downloading", got, e.size, e.name);
            Key k = getKey();
            if (k.esc) { cancelled = true; return false; }
        }
        return got <= 8u * 1024 * 1024;
    }, 30000);
    f.close();
    if (cancelled) { SD.remove(part); err = "Cancelled"; return false; }
    if (!r.ok() || got < 1024) { SD.remove(part); err = net::errorText(r); return false; }
    if (r.length > 0 && got != (uint32_t)r.length) { SD.remove(part); err = "Download was cut short. Try again."; return false; }
    return true;
}

static bool install(const Entry& e)
{
    uint64_t freeB = SD.totalBytes() - SD.usedBytes();
    if (freeB < (uint64_t)e.size * 2 + 1024 * 1024) {
        message("Not enough space", "The SD card needs about " + sizeText(e.size * 2) + " free.");
        return false;
    }
    if (!net::connected() && !net::ensure(true)) return false;
    SD.mkdir("/cypher-puter");
    SD.mkdir(APPS_DIR);
    String slug = slugFor(e.name);
    String bin = slug + ".bin";
    String dst = String(APPS_DIR) + "/" + bin;
    String part = dst + ".part";
    String err;
    if (!download(e, part, err) || !prepareImage(part, dst, err)) {
        SD.remove(part);
        message("Didn't install", err);
        return false;
    }
    JsonDocument doc;
    if (!loadAppsJson(doc)) {
        message("Saved, not listed", "The app is on the card as " + bin +
                ", but apps.json couldn't be read, so Cypher OS won't list it yet.");
        return false;
    }
    JsonArray arr = doc["apps"].as<JsonArray>();
    for (size_t i = 0; i < arr.size();) {
        if (arr[i]["slug"] == slug || arr[i]["binary"] == bin) arr.remove(i);
        else i++;
    }
    JsonObject a = arr.add<JsonObject>();
    a["name"] = e.name;
    a["slug"] = slug;
    a["binary"] = bin;
    a["version"] = e.version;
    a["notes"] = e.desc.length() ? e.desc : String("Installed from Pocket Reader");
    a["status"] = "ready";
    a["source"] = e.cypher ? "Cypher OS app bundle" : "M5Burner (via Pocket Reader)";
    a["return_to_launcher"] = e.cypher ? "Use the app's Return to Launcher option."
                                       : "Not built for Cypher OS: it may not return to the launcher.";
    File bf = SD.open(dst);
    if (bf) { a["binary_size"] = (uint32_t)bf.size(); bf.close(); }
    if (!saveAppsJson(doc)) {
        message("Saved, not listed", "The app is on the card as " + bin + ", but apps.json couldn't be updated.");
        return false;
    }
    return true;
}

static void details(const Entry& e)
{
    while (true) {
        clear();
        header(e.name, e.version);
        canvas.setFont(FONT_SMALL);
        canvas.setTextColor(T.dim);
        canvas.setTextDatum(top_left);
        String meta = "by " + e.author + "   " + sizeText(e.size);
        if (!e.cypher && e.downloads) meta += "   " + String(e.downloads) + " downloads";
        canvas.drawString(meta, 6, 20);
        int y = drawWrapped(e.desc.length() ? e.desc : String("No description."), 6, 32, W - 12, 92, &fonts::DejaVu9, T.fg, 11);
        if (e.cypher) {
            canvas.setTextColor(T.accent);
            canvas.drawString("Made for Cypher OS: returns to the launcher.", 6, std::min(y + 2, 98));
        } else {
            drawWrapped("Not made for Cypher OS. It runs, but may not get back to the launcher (see i).",
                        6, std::min(y + 2, 92), W - 12, 122, FONT_SMALL, T.focus, 9);
        }
        footer("Enter = install    i = about this    ` = back");
        push();
        Key k = waitKey();
        if (k.esc) return;
        if (k.ch == 'i') {
            message("Non-Cypher apps",
                    "Apps from M5Burner were made for M5Launcher. Cypher OS can start them, but most have no "
                    "\"return to launcher\", so the Cardputer keeps booting that app. To get back: re-flash "
                    "Cypher OS, or erase otadata from a PC (esptool erase_region 0xe000 0x2000).");
            continue;
        }
        if (k.enter) {
            if (!e.cypher && !confirm("This app isn't made for Cypher OS and may not return to it. Install anyway?")) continue;
            if (install(e)) {
                if (confirm(e.name + " is installed. Go to Cypher OS now to launch it?")) {
                    if (!returnToCypher()) message("Cypher OS", "This copy wasn't started from Cypher OS. Restart into Cypher OS and pick it from the app list.");
                }
                return;
            }
        }
    }
}

void store()
{
    std::vector<Row> rows;
    String filter, err;
    bool fresh = false;
    if (!SD.exists(CATALOG) || net::connected()) fresh = refreshCatalog(err);
    if (!fresh && !SD.exists(CATALOG)) {
        message("Get apps", "Couldn't get the app list: " + err);
        return;
    }
    int sel = 0;
    while (true) {
        if (!loadRows(rows, filter)) { message("Get apps", "The app list is unreadable. Try again online."); SD.remove(CATALOG); return; }
        std::vector<Item> items;
        items.reserve(rows.size());
        for (auto& r : rows) items.push_back(Item(r.name, r.sub, r.cypher ? T.accent : 0));
        if (items.empty()) items.push_back(Item("No matches", "f = search again"));
        String title = filter.length() ? "Apps: " + filter : "Get apps (" + String(rows.size()) + ")";
        char pressed = 0;
        sel = list(title, items, std::min(sel, (int)items.size() - 1),
                   String(fresh ? "" : "offline list  ") + "Enter=info f=find r=refresh", "fr", &pressed);
        if (pressed == 'f') {
            String q = filter;
            if (input("Find an app", q, false, 40, "name, author or words")) { filter = q; filter.trim(); sel = 0; }
            continue;
        }
        if (pressed == 'r') {
            fresh = refreshCatalog(err);
            if (!fresh) message("Get apps", "Couldn't refresh: " + err);
            continue;
        }
        if (sel < 0) {
            if (filter.length()) { filter = ""; sel = 0; continue; }
            return;
        }
        if (rows.empty()) continue;
        Entry e;
        if (readEntry(rows[sel].offset, e)) details(e);
    }
}

void installed()
{
    int sel = 0;
    while (true) {
        JsonDocument doc;
        if (!loadAppsJson(doc)) { message("Apps", "Couldn't read " + String(APPS_JSON)); return; }
        JsonArray arr = doc["apps"].as<JsonArray>();
        std::vector<Item> items;
        for (JsonObject a : arr) {
            String bin = a["binary"] | "";
            bool there = bin.length() && SD.exists(String(APPS_DIR) + "/" + bin);
            String sub = String((const char*)(a["version"] | "")) + (there ? "" : "  (file missing)");
            items.push_back(Item(a["name"] | bin.c_str(), sub, there ? 0 : T.dim));
        }
        if (items.empty()) { message("Apps", "No apps in Cypher OS's list yet. Use Get apps."); return; }
        char pressed = 0;
        sel = list("Cypher OS apps (" + String(items.size()) + ")", items, std::min(sel, (int)items.size() - 1),
                   "Enter=launch  d=remove", "d", &pressed);
        if (sel < 0) return;
        String name = arr[sel]["name"] | "";
        String bin = arr[sel]["binary"] | "";
        if (pressed == 'd') {
            if (bin == "PocketReader.bin") { message("Apps", "That's this app. Remove it from Cypher OS instead."); continue; }
            if (!confirm("Remove " + name + "? The file moves to /cypher-puter/apps/_removed, so you can put it back.")) continue;
            SD.mkdir(REMOVED_DIR);
            String src = String(APPS_DIR) + "/" + bin;
            if (bin.length() && SD.exists(src)) {
                String to = String(REMOVED_DIR) + "/" + bin;
                SD.remove(to);
                SD.rename(src, to);
            }
            arr.remove(sel);
            if (!saveAppsJson(doc)) message("Apps", "Couldn't update apps.json.");
            else toast("Removed " + name);
            continue;
        }
        if (confirm("Open Cypher OS to launch " + name + "? (Cypher OS starts apps; Pocket Reader can't run another app itself.)")) {
            if (!returnToCypher()) message("Cypher OS", "This copy wasn't started from Cypher OS, so there is nothing to return to.");
        }
    }
}

}  // namespace apps
