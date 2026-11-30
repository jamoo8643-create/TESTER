// Pocket Reader - "Phone transfer": a small web server your phone's browser
// opens to send books, web links and pasted text to the Cardputer.
#include "phone.h"
#include "ui.h"
#include "net.h"
#include "store.h"
#include "online.h"
#include "web_page.h"
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>

using namespace ui;

namespace phone {

static WebServer* srv = nullptr;
static File upFile;
static String upPath, lastEvent;
static int received = 0;

static bool safePath(const String& p)
{
    return p.startsWith("/reader/") && p.indexOf("..") < 0 && p.endsWith(".txt");
}

static const char* DIRS[][2] = {
    {"books", store::BOOKS}, {"short", store::SHORT}, {"phone", store::PHONE},
    {"wiki", store::WIKI}, {"web", store::WEB}, {"ai", store::AI},
};

static void sendErr(int code, const String& msg) { srv->send(code, "text/plain", msg); }

static void handleList()
{
    String out = "[";
    bool first = true;
    for (auto& d : DIRS) {
        File dir = SD.open(d[1]);
        if (!dir) continue;
        while (true) {
            File f = dir.openNextFile();
            if (!f) break;
            String name = f.name();
            name = name.substring(name.lastIndexOf('/') + 1);
            size_t size = f.size();
            bool isDir = f.isDirectory();
            f.close();
            if (isDir || !name.endsWith(".txt") || name == "library.txt" || name.startsWith("_") || name.startsWith("."))
                continue;
            String path = String(d[1]) + "/" + name;
            store::Pos p = store::loadPos(path);
            int pct = size ? (int)((uint64_t)p.offset * 100 / size) : 0;
            JsonDocument doc;
            doc["path"] = path;
            doc["title"] = store::readTitle(path);
            doc["size"] = size;
            doc["pct"] = pct;
            doc["cat"] = d[0];
            if (!first) out += ",";
            first = false;
            serializeJson(doc, out);
        }
        dir.close();
    }
    out += "]";
    srv->send(200, "application/json", out);
}

static void handleFile()
{
    String p = srv->arg("path");
    if (!safePath(p) && p != store::HIGHLIGHTS) return sendErr(400, "bad path");
    File f = SD.open(p);
    if (!f) return sendErr(404, "not found");
    String name = p.substring(p.lastIndexOf('/') + 1);
    srv->sendHeader("Content-Disposition", "attachment; filename=\"" + name + "\"");
    srv->streamFile(f, "text/plain");
    f.close();
}

static void handleHighlights()
{
    File f = SD.open(store::HIGHLIGHTS);
    if (!f) return srv->send(200, "text/plain", "");
    srv->streamFile(f, "text/plain");
    f.close();
}

static void handleDelete()
{
    String p = srv->arg("path");
    if (!safePath(p)) return sendErr(400, "bad path");
    SD.remove(p);
    store::forgetDoc(p);
    lastEvent = "Deleted " + p.substring(p.lastIndexOf('/') + 1);
    srv->send(200, "application/json", "{}");
}

static void uploadDone()
{
    if (!upPath.length()) return sendErr(500, "upload failed");
    srv->send(200, "application/json", "{}");
}

static void uploadChunk()
{
    HTTPUpload& up = srv->upload();
    if (up.status == UPLOAD_FILE_START) {
        String dir = store::PHONE;
        String want = srv->arg("dir");
        for (auto& d : DIRS) if (want == d[0]) dir = d[1];
        String name = up.filename;
        name = name.substring(name.lastIndexOf('/') + 1);
        if (name.endsWith(".txt")) name.remove(name.length() - 4);
        upPath = dir + "/" + store::slugify(name) + ".txt";
        SD.remove(upPath);
        upFile = SD.open(upPath, FILE_WRITE);
        if (!upFile) upPath = "";
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (upFile) upFile.write(up.buf, up.currentSize);
    } else if (up.status == UPLOAD_FILE_END) {
        if (upFile) {
            upFile.close();
            store::forgetDoc(upPath);
            received++;
            lastEvent = "Got " + store::readTitle(upPath);
        }
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (upFile) upFile.close();
        SD.remove(upPath);
        upPath = "";
    }
}

static void handleUrl()
{
    String url = srv->arg("url");
    url.trim();
    if (!url.startsWith("http")) return sendErr(400, "that doesn't look like a link");
    if (!net::connected()) return sendErr(503, "the Cardputer is not on the internet");
    lastEvent = "Saving a web page...";
    String path, title, err;
    bool ok;
    int w = url.indexOf(".wikipedia.org/wiki/");
    if (w > 0) {
        String t = url.substring(w + 20);
        int h = t.indexOf('#');
        if (h >= 0) t = t.substring(0, h);
        String dec;
        for (size_t i = 0; i < t.length(); i++) {
            if (t[i] == '%' && i + 2 < t.length()) { dec += (char)strtol(t.substring(i + 1, i + 3).c_str(), nullptr, 16); i += 2; }
            else dec += t[i] == '_' ? ' ' : t[i];
        }
        String l = url.substring(url.indexOf("://") + 3, w);
        if (l.indexOf('.') >= 0) l = "";
        title = dec;
        ok = online::saveWikiArticle(dec, l, path, err);
    } else {
        ok = online::saveWebPage(url, path, title, err);
    }
    if (!ok) { lastEvent = "Couldn't save that page"; return sendErr(502, err); }
    received++;
    lastEvent = "Saved " + title;
    JsonDocument doc;
    doc["title"] = title;
    doc["path"] = path;
    String out;
    serializeJson(doc, out);
    srv->send(200, "application/json", out);
}

static void handleStats()
{
    auto& s = store::stats();
    uint32_t today = s.today == store::dayNumber() ? s.todayWords : 0;
    uint32_t streak = (s.lastGoalDay + 1 >= store::dayNumber()) ? s.streak : 0;
    JsonDocument doc;
    doc["today"] = today;
    doc["goal"] = s.goal;
    doc["streak"] = streak;
    doc["total"] = s.totalWords;
    doc["wpm"] = s.focusMs > 60000 ? (uint32_t)((uint64_t)s.focusWords * 60000 / s.focusMs) : 0;
    doc["ai_provider"] = store::cfg("ai_provider", "anthropic");
    doc["ai_url"] = store::cfg("ai_url");
    doc["ai_model"] = store::cfg("ai_model");
    String out;
    serializeJson(doc, out);
    srv->send(200, "application/json", out);
}

static void handleGoal()
{
    int g = srv->arg("words").toInt();
    if (g >= 100) {
        store::stats().goal = g;
        store::saveStats();
    }
    srv->send(200, "application/json", "{}");
}

static void handleAi()
{
    String prov = srv->arg("provider");
    if (prov != "anthropic" && prov != "openai") return sendErr(400, "unknown provider");
    store::setCfg("ai_provider", prov);
    store::setCfg("ai_url", srv->arg("url"));
    store::setCfg("ai_model", srv->arg("model"));
    if (srv->arg("key").length()) store::setCfg("ai_key", srv->arg("key"));
    lastEvent = "AI settings saved";
    srv->send(200, "application/json", "{}");
}

static void draw(const String& url, bool ownAp)
{
    clear();
    header("Phone transfer", ownAp ? "own hotspot" : net::ssid());
    // QR code on the right
    canvas.fillRect(W - 92, 20, 88, 88, TFT_WHITE);
    canvas.qrcode(url.c_str(), W - 90, 22, 84, 3);
    canvas.setFont(&fonts::DejaVu9);
    canvas.setTextColor(T.fg);
    int y = 22;
    if (ownAp) {
        y = drawWrapped("On your phone, join WiFi \"PocketReader\" (password: readmore), then open:", 5, y, 140, 80, &fonts::DejaVu9, T.fg, 11);
    } else {
        y = drawWrapped("Phone on the same WiFi? Scan the code or open:", 5, y, 140, 70, &fonts::DejaVu9, T.fg, 11);
    }
    canvas.setFont(FONT_UI);
    canvas.setTextColor(T.accent);
    canvas.drawString(url.substring(7), 5, y + 2);
    if (!ownAp) {
        canvas.setFont(&fonts::Font0);
        canvas.setTextColor(T.dim);
        canvas.drawString("or http://reader.local", 5, y + 19);
    }
    canvas.setFont(&fonts::Font0);
    canvas.setTextColor(T.dim);
    canvas.drawString("Received: " + String(received), 5, 100);
    if (lastEvent.length()) {
        canvas.setTextColor(T.fg);
        String e = lastEvent;
        if (e.length() > 38) e = e.substring(0, 37) + "~";
        canvas.drawString(e, 5, 111);
    }
    footer("Keep this screen open    ` = stop");
    push();
}

void run()
{
    bool ownAp = false;
    if (!net::connected()) {
        net::ensure(false);
    }
    if (!net::connected()) {
        if (!confirm("No WiFi. Start the Cardputer's own hotspot so your phone can connect to it directly?")) return;
        net::pauseRoaming(true);
        WiFi.mode(WIFI_AP);
        WiFi.softAP("PocketReader", "readmore");
        ownAp = true;
    }
    String ip = ownAp ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
    String url = "http://" + ip + "/";
    MDNS.begin("reader");
    MDNS.addService("http", "tcp", 80);
    srv = new WebServer(80);
    srv->on("/", HTTP_GET, [] { srv->send_P(200, "text/html", INDEX_HTML); });
    srv->on("/api/list", HTTP_GET, handleList);
    srv->on("/api/file", HTTP_GET, handleFile);
    srv->on("/api/highlights", HTTP_GET, handleHighlights);
    srv->on("/api/delete", HTTP_POST, handleDelete);
    srv->on("/api/upload", HTTP_POST, uploadDone, uploadChunk);
    srv->on("/api/url", HTTP_POST, handleUrl);
    srv->on("/api/stats", HTTP_GET, handleStats);
    srv->on("/api/goal", HTTP_POST, handleGoal);
    srv->on("/api/ai", HTTP_POST, handleAi);
    srv->onNotFound([] { sendErr(404, "not found"); });
    srv->begin();
    received = 0;
    lastEvent = "";
    String shown;
    uint32_t lastDraw = 0;
    while (true) {
        srv->handleClient();
        String sig = String(received) + lastEvent;
        if (sig != shown || millis() - lastDraw > 5000) {
            shown = sig;
            lastDraw = millis();
            draw(url, ownAp);
        }
        Key k = getKey();
        if (k.esc) break;
        delay(2);
    }
    srv->stop();
    delete srv;
    srv = nullptr;
    MDNS.end();
    if (ownAp) {
        WiFi.softAPdisconnect(true);
        WiFi.mode(WIFI_STA);
        net::pauseRoaming(false);
    }
}

}  // namespace phone
