// Pocket Reader - WiFi and HTTP(S) helpers.
#include "net.h"
#include "ui.h"
#include "store.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <memory>
#include <time.h>

using namespace ui;

namespace net {

static const char* UA = "PocketReader/1.0 (ESP32 Cardputer e-reader)";

bool connected() { return WiFi.status() == WL_CONNECTED; }
String ip() { return connected() ? WiFi.localIP().toString() : String(""); }
String ssid() { return connected() ? WiFi.SSID() : String(""); }

static bool roamingPaused = false;
static uint32_t lastScan = 0, joinStarted = 0;
static bool scanning = false;

static void syncTime()
{
    configTzTime(store::cfg("tz", "CST6CDT,M3.2.0,M11.1.0").c_str(), "pool.ntp.org", "time.google.com");
}

static bool join(const String& s, const String& pass, uint32_t timeoutMs = 14000)
{
    WiFi.disconnect(false, false);
    delay(50);
    WiFi.begin(s.c_str(), pass.length() ? pass.c_str() : nullptr);
    uint32_t t = millis();
    while (millis() - t < timeoutMs) {
        if (WiFi.status() == WL_CONNECTED) { syncTime(); return true; }
        busy("Joining WiFi", s);
        Key k = getKey();
        if (k.esc) break;
        delay(250);
    }
    return false;
}

static void split(const String& entry, String& s, String& p)
{
    int bar = entry.indexOf('|');
    s = bar < 0 ? entry : entry.substring(0, bar);
    p = bar < 0 ? String() : entry.substring(bar + 1);
}

bool ensure(bool interactive)
{
    if (connected()) return true;
    if (scanning) { WiFi.scanDelete(); scanning = false; }
    WiFi.mode(WIFI_STA);
    WiFi.setHostname("pocket-reader");
    auto saved = store::cfgAll("wifi");
    if (!saved.empty()) {
        busy("Looking for WiFi...");
        int n = WiFi.scanNetworks();
        for (auto& e : saved) {
            String s, p;
            split(e, s, p);
            bool seen = n <= 0;
            for (int i = 0; i < n && !seen; i++) if (WiFi.SSID(i) == s) seen = true;
            if (seen && join(s, p)) { WiFi.scanDelete(); return true; }
        }
        WiFi.scanDelete();
    }
    if (!interactive) return false;
    if (!confirm(saved.empty() ? "No WiFi set up yet. Pick a network now?"
                               : "Couldn't join a saved network. Pick one now?")) return false;
    wifiMenu();
    return connected();
}

void wifiMenu()
{
    WiFi.mode(WIFI_STA);
    while (true) {
        busy("Scanning for WiFi...");
        int n = WiFi.scanNetworks();
        std::vector<Item> items;
        std::vector<String> names;
        std::vector<bool> open;
        for (int i = 0; i < n && items.size() < 30; i++) {
            String s = WiFi.SSID(i);
            if (!s.length()) continue;
            bool dup = false;
            for (auto& x : names) if (x == s) dup = true;
            if (dup) continue;
            Item it;
            it.label = s;
            int q = constrain(2 * (WiFi.RSSI(i) + 100), 0, 100);
            bool isOpen = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
            it.sub = String(q) + "% signal" + (isOpen ? "  open" : "  locked");
            if (connected() && s == WiFi.SSID()) { it.sub += "  (connected)"; it.color = T.accent; }
            items.push_back(it);
            names.push_back(s);
            open.push_back(isOpen);
        }
        WiFi.scanDelete();
        char key = 0;
        int i = list(connected() ? "WiFi: " + WiFi.SSID() : String("WiFi"), items, 0,
                     "Enter=join  r=rescan  x=disconnect  `=back", "rx", &key);
        if (key == 'r') continue;
        if (key == 'x') { WiFi.disconnect(); toast("Disconnected"); continue; }
        if (i < 0) return;
        String pass;
        for (auto& e : store::cfgAll("wifi")) {
            String s, p;
            split(e, s, p);
            if (s == names[i]) pass = p;
        }
        if (!open[i] && !input("Password for " + names[i], pass, true, 64)) continue;
        if (join(names[i], pass)) {
            store::saveWifi(names[i], pass);
            toast("Connected  " + WiFi.localIP().toString(), 1200);
            return;
        }
        message("WiFi", "Couldn't join " + names[i] + ". Check the password and try again.");
    }
}


void pauseRoaming(bool p) { roamingPaused = p; }

void tick()
{
    if (roamingPaused || !store::ok()) return;
    uint32_t now = millis();
    if (connected()) {
        static bool synced = false;
        if (!synced) { syncTime(); synced = true; }
        joinStarted = 0;
        return;
    }
    if (joinStarted && now - joinStarted < 15000) return;   // a join is in progress
    joinStarted = 0;
    if (scanning) {
        int n = WiFi.scanComplete();
        if (n == WIFI_SCAN_RUNNING) return;
        scanning = false;
        if (n <= 0) { WiFi.scanDelete(); return; }
        bool allowOpen = store::cfg("open_wifi", "no") == "yes";
        auto saved = store::cfgAll("wifi");
        int best = -1, bestRssi = -1000;
        String bestPass;
        for (int i = 0; i < n; i++) {
            String s = WiFi.SSID(i);
            String pass;
            bool known = false;
            for (auto& e : saved) {
                String es, ep;
                split(e, es, ep);
                if (es == s) { known = true; pass = ep; }
            }
            bool open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
            // saved networks always win over open ones
            int score = WiFi.RSSI(i) + (known ? 1000 : 0);
            if ((known || (allowOpen && open)) && score > bestRssi) { best = i; bestRssi = score; bestPass = pass; }
        }
        if (best >= 0) {
            String s = WiFi.SSID(best);
            WiFi.begin(s.c_str(), bestPass.length() ? bestPass.c_str() : nullptr);
            joinStarted = now;
        }
        WiFi.scanDelete();
        return;
    }
    if (lastScan == 0 || now - lastScan > 60000) {
        if (store::cfgAll("wifi").empty() && store::cfg("open_wifi", "no") != "yes") return;
        lastScan = now;
        WiFi.mode(WIFI_STA);
        WiFi.setHostname("pocket-reader");
        WiFi.scanNetworks(true);
        scanning = true;
    }
}

// ---------------------------------------------------------------- HTTP
class FnStream : public Stream {
public:
    Consumer* fn = nullptr;
    bool stopped = false;
    size_t total = 0;
    size_t write(const uint8_t* b, size_t n) override
    {
        if (stopped) return 0;
        total += n;
        if (!(*fn)(b, n)) { stopped = true; return 0; }
        if ((total & 0x3FFF) < n) M5Cardputer.update();
        return n;
    }
    size_t write(uint8_t c) override { return write(&c, 1); }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    void flush() override {}
};

static String resolve(const String& base, const String& loc)
{
    if (loc.startsWith("http://") || loc.startsWith("https://")) return loc;
    int schemeEnd = base.indexOf("://");
    String scheme = base.substring(0, schemeEnd);
    if (loc.startsWith("//")) return scheme + ":" + loc;
    int hostEnd = base.indexOf('/', schemeEnd + 3);
    String origin = hostEnd < 0 ? base : base.substring(0, hostEnd);
    if (loc.startsWith("/")) return origin + loc;
    int lastSlash = base.lastIndexOf('/');
    return (lastSlash > schemeEnd + 2 ? base.substring(0, lastSlash + 1) : origin + "/") + loc;
}

Resp request(const String& url, const char* method, const String& body, const Headers& headers,
             Consumer onData, uint16_t timeoutMs)
{
    Resp r;
    String u = url, m = method, b = body;
    for (int hop = 0; hop < 6; hop++) {
        std::unique_ptr<WiFiClient> client;
        if (u.startsWith("https://")) {
            auto* s = new WiFiClientSecure();
            s->setInsecure();   // no certificate store on the device
            client.reset(s);
        } else {
            client.reset(new WiFiClient());
        }
        HTTPClient http;
        http.setReuse(false);
        http.setTimeout(timeoutMs);
        http.setConnectTimeout(12000);
        http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
        if (!http.begin(*client, u)) { r.error = "bad address"; return r; }
        http.setUserAgent(UA);
        for (auto& h : headers) http.addHeader(h.first, h.second);
        const char* keys[] = {"Location", "Content-Type"};
        http.collectHeaders(keys, 2);
        int code = m == "POST" ? http.POST(b) : http.GET();
        if (code <= 0) {
            r.error = HTTPClient::errorToString(code);
            http.end();
            return r;
        }
        if (code >= 300 && code < 400 && http.hasHeader("Location")) {
            String loc = http.header("Location");
            http.end();
            u = resolve(u, loc);
            if (code != 307 && code != 308) { m = "GET"; b = ""; }
            continue;
        }
        r.code = code;
        r.type = http.header("Content-Type");
        r.length = http.getSize();
        r.url = u;
        FnStream s;
        s.fn = &onData;
        int w = http.writeToStream(&s);
        if (w < 0 && !s.stopped && s.total == 0) r.error = HTTPClient::errorToString(w);
        http.end();
        return r;
    }
    r.error = "too many redirects";
    return r;
}

Resp getString(const String& url, String& out, size_t cap, const Headers& headers)
{
    out = "";
    return request(url, "GET", "", headers, [&](const uint8_t* b, size_t n) {
        if (out.length() + n > cap) return false;
        out.concat((const char*)b, n);
        return true;
    });
}

Resp getBuffer(const String& url, uint8_t*& buf, size_t& len, size_t cap)
{
    buf = nullptr;
    len = 0;
    size_t alloc = 0;
    bool tooBig = false;
    Resp r = request(url, "GET", "", {{"Accept", "image/jpeg,image/png;q=0.9,*/*;q=0.1"}},
                     [&](const uint8_t* b, size_t n) {
        if (len + n > cap) { tooBig = true; return false; }
        if (len + n > alloc) {
            size_t na = max(alloc * 2, len + n + 8192);
            if (na > cap) na = cap;
            uint8_t* nb = (uint8_t*)realloc(buf, na);
            if (!nb) { tooBig = true; return false; }
            buf = nb;
            alloc = na;
        }
        memcpy(buf + len, b, n);
        len += n;
        return true;
    });
    if (tooBig) {
        free(buf);
        buf = nullptr;
        len = 0;
        r.error = "image too large for memory";
        r.code = 0;
    }
    return r;
}

String errorText(const Resp& r)
{
    if (r.error.length()) return r.error;
    if (r.code == 0) return "no response";
    return "server said " + String(r.code);
}

}  // namespace net
