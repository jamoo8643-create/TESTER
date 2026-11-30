// Pocket Reader - Wikipedia (with photos), web search, saving web pages and Ask AI.
#include "online.h"
#include "ui.h"
#include "net.h"
#include "store.h"
#include "reader.h"
#include "textproc.h"
#include <ArduinoJson.h>
#include <vector>
#include <algorithm>

using namespace ui;

namespace online {

// ---------------------------------------------------------------- helpers
struct FileSink : tp::Sink {
    File& f;
    uint8_t buf[1024];
    size_t n = 0, total = 0;
    explicit FileSink(File& file) : f(file) {}
    void put(char c) override
    {
        buf[n++] = (uint8_t)c;
        total++;
        if (n == sizeof(buf)) flush();
    }
    void flush() { if (n) f.write(buf, n); n = 0; }
};

static String S(const std::string& s) { return String(s.c_str()); }

static String lang(const String& l = "")
{
    if (l.length()) return l;
    return store::cfg("wiki_lang", "en");
}

static String wikiBase(const String& l) { return "https://" + lang(l) + ".wikipedia.org"; }

static String titleForUrl(const String& t)
{
    String u = t;
    u.replace(' ', '_');
    String e = S(tp::urlEncode(u.c_str()));
    e.replace("%5F", "_");
    return e;
}

static bool needWifi()
{
    if (net::ensure(true)) return true;
    toast("No WiFi connection", 1200);
    return false;
}

// Copies `src` into `dst` after a header, then deletes `src`.
static bool finishWithHeader(const String& src, const String& dst, const String& header)
{
    File in = SD.open(src);
    if (!in) return false;
    SD.remove(dst);
    File out = SD.open(dst, FILE_WRITE);
    if (!out) { in.close(); return false; }
    out.print(header);
    uint8_t buf[1024];
    while (true) {
        int n = in.read(buf, sizeof(buf));
        if (n <= 0) break;
        out.write(buf, n);
    }
    in.close();
    out.close();
    SD.remove(src);
    return true;
}

// ---------------------------------------------------------------- images
struct ImgInfo { int w = 0, h = 0; bool png = false, jpg = false, progressive = false; };

static ImgInfo probe(const uint8_t* b, size_t n)
{
    ImgInfo im;
    if (n > 24 && b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G') {
        im.png = true;
        im.w = (b[16] << 24) | (b[17] << 16) | (b[18] << 8) | b[19];
        im.h = (b[20] << 24) | (b[21] << 16) | (b[22] << 8) | b[23];
        return im;
    }
    if (n > 4 && b[0] == 0xFF && b[1] == 0xD8) {
        im.jpg = true;
        size_t i = 2;
        while (i + 9 < n) {
            if (b[i] != 0xFF) { i++; continue; }
            uint8_t m = b[i + 1];
            if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7) || m == 0xFF) { i += (m == 0xFF) ? 1 : 2; continue; }
            int len = (b[i + 2] << 8) | b[i + 3];
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
                im.h = (b[i + 5] << 8) | b[i + 6];
                im.w = (b[i + 7] << 8) | b[i + 8];
                im.progressive = (m == 0xC2 || m == 0xC6 || m == 0xCA || m == 0xCE);
                break;
            }
            i += 2 + len;
        }
    }
    return im;
}

// Draws an image straight to the display (full colour), fitted into the box.
// zoom > 1 enlarges past "fit"; offX/offY pan inside the enlarged image.
static bool drawImage(const uint8_t* b, size_t n, int x, int y, int w, int h, float zoom, int offX, int offY,
                      String& why)
{
    ImgInfo im = probe(b, n);
    if (!im.png && !im.jpg) { why = "not a JPEG or PNG"; return false; }
    if (im.progressive) { why = "progressive JPEG (can't decode)"; return false; }
    if (im.w <= 0 || im.h <= 0) { why = "unreadable image"; return false; }
    float fit = min((float)w / im.w, (float)h / im.h);
    if (fit > 2.0f) fit = 2.0f;
    float sc = fit * zoom;
    int dw = im.w * sc, dh = im.h * sc;
    int dx = x + (dw < w ? (w - dw) / 2 : 0), dy = y + (dh < h ? (h - dh) / 2 : 0);
    auto& d = M5Cardputer.Display;
    d.startWrite();
    bool ok = im.png ? d.drawPng(b, n, dx, dy, w - (dx - x), h - (dy - y), offX, offY, sc, sc)
                     : d.drawJpg(b, n, dx, dy, w - (dx - x), h - (dy - y), offX, offY, sc, sc);
    d.endWrite();
    if (!ok) why = "decoder ran out of memory";
    return ok;
}

struct Pic { String url, caption; };

static String captionFromFile(String t)
{
    if (t.startsWith("File:")) t = t.substring(5);
    int dot = t.lastIndexOf('.');
    if (dot > 0) t = t.substring(0, dot);
    t.replace('_', ' ');
    return S(tp::decodeHtml(t.c_str()));
}

static void viewImages(std::vector<Pic>& pics, int start)
{
    int i = start;
    float zoom = 1.0f;
    int ox = 0, oy = 0;
    uint8_t* buf = nullptr;
    size_t len = 0;
    int loaded = -1;
    bool dirty = true;
    while (true) {
        if (loaded != i) {
            free(buf);
            buf = nullptr;
            busy("Loading photo " + String(i + 1) + "/" + String(pics.size()), pics[i].caption);
            net::Resp r = net::getBuffer(pics[i].url, buf, len, 160 * 1024);
            if (!r.ok() || !buf) {
                free(buf);
                buf = nullptr;
                message("Photo", "Couldn't load it: " + net::errorText(r));
                return;
            }
            loaded = i;
            zoom = 1.0f;
            ox = oy = 0;
            dirty = true;
        }
        if (dirty) {
            dirty = false;
            M5Cardputer.Display.fillScreen(TFT_BLACK);
            String why;
            if (!drawImage(buf, len, 0, 0, W, H - 11, zoom, ox, oy, why)) {
                M5Cardputer.Display.setTextColor(TFT_WHITE, TFT_BLACK);
                M5Cardputer.Display.setFont(&fonts::DejaVu9);
                M5Cardputer.Display.drawString("Can't show this one:", 8, 40);
                M5Cardputer.Display.drawString(why, 8, 56);
            }
            auto& d = M5Cardputer.Display;
            d.fillRect(0, H - 11, W, 11, TFT_BLACK);
            d.setFont(&fonts::Font0);
            d.setTextColor(0xBDF7, TFT_BLACK);
            String cap = String(i + 1) + "/" + String(pics.size()) + " " + pics[i].caption;
            if (cap.length() > 39) cap = cap.substring(0, 38) + "~";
            d.drawString(cap, 2, H - 9);
        }
        Key k = waitKey();
        if (k.esc) break;
        if (k.enter || k.ch == 'z') {
            zoom = zoom > 1.0f ? 1.0f : 2.0f;
            ox = oy = 0;
            dirty = true;
        } else if (zoom > 1.0f && (k.up || k.down || k.left || k.right)) {
            if (k.up) oy = max(0, oy - 40);
            if (k.down) oy += 40;
            if (k.left) ox = max(0, ox - 50);
            if (k.right) ox += 50;
            dirty = true;
        } else if (k.left || k.up || k.del) {
            i = (i - 1 + pics.size()) % pics.size();
        } else if (k.right || k.down || k.ch == ' ') {
            i = (i + 1) % pics.size();
        }
    }
    free(buf);
}

static bool junkImage(String t)
{
    t.toLowerCase();
    static const char* J[] = {"icon", "logo", "symbol", "commons-", "wiki", "edit-", "ambox", "question_book",
                              "question book", "padlock", "disambig", "folder", "nuvola", "crystal", "oojs",
                              "pog", "increase", "decrease", "steady", "portal", "stub", "red x", "check mark",
                              "blue pencil", "sound-icon", "speakerlink", "lock-", "magnify-clip", "p vip"};
    for (auto j : J) if (t.indexOf(j) >= 0) return true;
    return false;
}

static void gallery(const String& title, const String& l, const String& leadUrl)
{
    if (!needWifi()) return;
    busy("Finding photos...", title);
    String url = wikiBase(l) + "/w/api.php?action=query&format=json&formatversion=2&redirects=1&generator=images"
                 "&gimlimit=40&prop=imageinfo&iiprop=url%7Cmime&iiurlwidth=250&titles=" + titleForUrl(title);
    String body;
    net::Resp r = net::getString(url, body, 96 * 1024);
    std::vector<Pic> pics;
    if (leadUrl.length()) pics.push_back({leadUrl, "Lead image"});
    if (r.ok()) {
        JsonDocument filter;
        filter["query"]["pages"][0]["title"] = true;
        filter["query"]["pages"][0]["imageinfo"][0]["thumburl"] = true;
        filter["query"]["pages"][0]["imageinfo"][0]["mime"] = true;
        JsonDocument doc;
        if (!deserializeJson(doc, body, DeserializationOption::Filter(filter))) {
            for (JsonObject p : doc["query"]["pages"].as<JsonArray>()) {
                String t = p["title"] | "";
                String mime = p["imageinfo"][0]["mime"] | "";
                String thumb = p["imageinfo"][0]["thumburl"] | "";
                if (!thumb.length() || junkImage(t)) continue;
                if (mime != "image/jpeg" && mime != "image/png" && mime != "image/svg+xml" && mime != "image/tiff") continue;
                if (thumb.startsWith("//")) thumb = "https:" + thumb;
                pics.push_back({thumb, captionFromFile(t)});
                if (pics.size() >= 30) break;
            }
        }
    }
    body = "";
    if (pics.empty()) { message("Photos", "This article has no photos I can show."); return; }
    std::vector<Item> items;
    for (auto& p : pics) items.push_back({p.caption, ""});
    int sel = 0;
    while (true) {
        sel = list("Photos: " + title, items, sel, "Enter = view   ` = back");
        if (sel < 0) return;
        viewImages(pics, sel);
    }
}

// ---------------------------------------------------------------- Wikipedia
struct WikiRouter : tp::JsonExtractor::Router {
    tp::Sink* extract = nullptr;
    tp::Sink* sinkFor(const std::string& k) override { return k == "extract" ? extract : nullptr; }
};

bool saveWikiArticle(const String& title, const String& l, String& outPath, String& err)
{
    String url = wikiBase(l) + "/w/api.php?action=query&format=json&formatversion=2&redirects=1&prop=extracts%7Cdescription"
                 "&explaintext=1&exsectionformat=wiki&titles=" + titleForUrl(title);
    String tmp = String(store::WIKI) + "/_download.tmp";
    SD.remove(tmp);
    File f = SD.open(tmp, FILE_WRITE);
    if (!f) { err = "can't write to SD card"; return false; }
    FileSink fs(f);
    tp::WikiWriter ww(&fs);
    WikiRouter router;
    router.extract = &ww;
    tp::JsonExtractor jx(&router);
    // small JSON values (description) are read by a second tiny extractor
    struct DescRouter : tp::JsonExtractor::Router {
        tp::StringSink desc{300};
        tp::Sink* sinkFor(const std::string& k) override { return k == "description" ? &desc : nullptr; }
    } dr;
    tp::JsonExtractor jd(&dr);
    net::Resp r = net::request(url, "GET", "", {}, [&](const uint8_t* b, size_t n) {
        for (size_t i = 0; i < n; i++) { jx.feed(b[i]); jd.feed(b[i]); }
        return fs.total < 900 * 1024;
    });
    ww.finish();
    fs.flush();
    f.close();
    if (!r.ok() || fs.total < 20) {
        SD.remove(tmp);
        err = r.ok() ? String("article not found") : net::errorText(r);
        return false;
    }
    outPath = String(store::WIKI) + "/" + store::slugify(title) + ".txt";
    String header = "# " + title + "\n";
    if (dr.desc.s.size()) header += "Wikipedia: " + S(dr.desc.s) + "\n";
    else header += "From Wikipedia\n";
    if (!finishWithHeader(tmp, outPath, header)) { err = "can't write to SD card"; return false; }
    store::forgetDoc(outPath);
    return true;
}

static void readArticle(const String& title, const String& l, bool refresh)
{
    String path = String(store::WIKI) + "/" + store::slugify(title) + ".txt";
    if (refresh || !SD.exists(path)) {
        if (!needWifi()) return;
        busy("Downloading article...", title);
        String err;
        if (!saveWikiArticle(title, l, path, err)) { message("Wikipedia", "Couldn't get the article: " + err); return; }
    }
    reader::open(path);
}

void openWikiTitle(const String& title, const String& l)
{
    if (!needWifi()) return;
    busy("Opening...", title);
    String body;
    net::Resp r = net::getString(wikiBase(l) + "/api/rest_v1/page/summary/" + titleForUrl(title) + "?redirect=true", body, 48 * 1024);
    if (!r.ok()) { message("Wikipedia", "Couldn't open \"" + title + "\": " + net::errorText(r)); return; }
    JsonDocument doc;
    if (deserializeJson(doc, body)) { message("Wikipedia", "Got a reply I couldn't read."); return; }
    body = "";
    String t = doc["title"] | title.c_str();
    String desc = doc["description"] | "";
    String extract = doc["extract"] | "";
    String thumb = doc["thumbnail"]["source"] | "";
    String type = doc["type"] | "";
    doc.clear();
    t = S(tp::decodeHtml(t.c_str()));
    desc = S(tp::decodeHtml(desc.c_str()));
    extract = S(tp::decodeHtml(extract.c_str()));
    if (type == "disambiguation") desc = "Several meanings - read it to pick one";

    uint8_t* img = nullptr;
    size_t imgLen = 0;
    if (thumb.length()) {
        busy("Loading photo...", t);
        net::getBuffer(thumb, img, imgLen, 120 * 1024);
    }
    bool saved = SD.exists(String(store::WIKI) + "/" + store::slugify(t) + ".txt");
    bool dirty = true;
    while (true) {
        if (dirty) {
            dirty = false;
            clear();
            int textW = img ? 124 : W - 10;
            canvas.setFont(FONT_UI);
            int y = drawWrapped(t, 5, 3, textW, 40, FONT_UI, T.accent, 14);
            if (desc.length()) y = drawWrapped(desc, 5, y, textW, y + 20, &fonts::Font0, T.dim, 10);
            drawWrapped(extract, 5, y + 2, textW, H - 13, &fonts::DejaVu9, T.fg, 11);
            footer(String("Enter=") + (saved ? "read (saved)" : "read+save") + "  i=photos  u=update  `=back");
            push();
            if (img) {
                String why;
                if (!drawImage(img, imgLen, 132, 2, W - 134, H - 15, 1.0f, 0, 0, why)) {
                    free(img);
                    img = nullptr;
                    dirty = true;
                }
            }
        }
        Key k = waitKey();
        if (k.esc) break;
        if (k.enter || k.ch == 'r') { readArticle(t, l, false); saved = true; dirty = true; }
        else if (k.ch == 'u') { readArticle(t, l, true); saved = true; dirty = true; }
        else if (k.ch == 'i' || k.ch == 'p') {
            free(img);   // make room for the gallery
            img = nullptr;
            gallery(t, l, thumb);
            if (thumb.length()) net::getBuffer(thumb, img, imgLen, 120 * 1024);
            dirty = true;
        }
    }
    free(img);
}

static void wikiSearch(const String& q)
{
    busy("Searching Wikipedia...", q);
    String body;
    String url = wikiBase("") + "/w/api.php?action=query&format=json&formatversion=2&generator=search&gsrlimit=15"
                 "&prop=description&gsrsearch=" + S(tp::urlEncode(q.c_str()));
    net::Resp r = net::getString(url, body, 64 * 1024);
    if (!r.ok()) { message("Wikipedia", "Search failed: " + net::errorText(r)); return; }
    JsonDocument doc;
    if (deserializeJson(doc, body)) { message("Wikipedia", "Got a reply I couldn't read."); return; }
    body = "";
    struct Hit { int idx; String title, desc; };
    std::vector<Hit> hits;
    for (JsonObject p : doc["query"]["pages"].as<JsonArray>())
        hits.push_back({p["index"] | 99, String(p["title"] | ""), String(p["description"] | "")});
    doc.clear();
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.idx < b.idx; });
    if (hits.empty()) { message("Wikipedia", "Nothing found for \"" + q + "\"."); return; }
    std::vector<Item> items;
    for (auto& h : hits) items.push_back({S(tp::decodeHtml(h.title.c_str())), S(tp::decodeHtml(h.desc.c_str()))});
    int sel = 0;
    while (true) {
        sel = list("Wikipedia: " + q, items, sel, "Enter = open   ` = back");
        if (sel < 0) return;
        openWikiTitle(hits[sel].title);
    }
}

void wikipedia()
{
    if (!needWifi()) return;
    static String q;
    while (true) {
        if (!input("Search Wikipedia", q, false, 120)) return;
        q.trim();
        if (q.length()) wikiSearch(q);
    }
}

// ---------------------------------------------------------------- web pages
bool saveWebPage(const String& url, String& outPath, String& title, String& err)
{
    String tmp = String(store::WEB) + "/_download.tmp";
    SD.remove(tmp);
    File f = SD.open(tmp, FILE_WRITE);
    if (!f) { err = "can't write to SD card"; return false; }
    FileSink fs(f);
    tp::HtmlToText html(&fs, 500 * 1024);
    tp::ParagraphWriter plainPara(&fs);
    tp::Utf8Folder plain(&plainPara);
    int kind = 0;   // 0 unknown, 1 html, 2 plain text, 3 refuse
    size_t raw = 0;
    net::Resp r = net::request(url, "GET", "", {{"Accept", "text/html,text/plain;q=0.9,*/*;q=0.1"}},
                               [&](const uint8_t* b, size_t n) {
        if (!kind) {
            // decide from the first bytes if the header was missing
            kind = 1;
        }
        raw += n;
        for (size_t i = 0; i < n; i++) {
            if (kind == 2) plain.feed(b[i]);
            else html.feed(b[i]);
        }
        return raw < 3 * 1024 * 1024 && !html.full();
    });
    (void)kind;
    fs.flush();
    f.close();
    String type = r.type;
    type.toLowerCase();
    if (!r.ok()) { SD.remove(tmp); err = net::errorText(r); return false; }
    if (type.length() && type.indexOf("html") < 0 && type.indexOf("text") < 0) {
        SD.remove(tmp);
        err = "that link is not a web page (" + r.type + ")";
        return false;
    }
    if (fs.total < 120) {
        SD.remove(tmp);
        err = "the page had no readable text (it may need JavaScript)";
        return false;
    }
    title = S(tp::decodeHtml(html.title));
    if (!title.length()) {
        int a = r.url.indexOf("://");
        title = r.url.substring(a < 0 ? 0 : a + 3);
    }
    if (title.length() > 90) title = title.substring(0, 90);
    outPath = String(store::WEB) + "/" + store::slugify(title) + ".txt";
    if (!finishWithHeader(tmp, outPath, "# " + title + "\nSaved from " + r.url + "\n")) { err = "can't write to SD card"; return false; }
    store::forgetDoc(outPath);
    return true;
}

static void openResult(const String& url)
{
    int w = url.indexOf(".wikipedia.org/wiki/");
    if (w > 0) {
        int s = url.indexOf("://");
        String l = url.substring(s + 3, w);
        if (l.indexOf('.') >= 0 || l.length() > 12) l = "";   // e.g. en.m
        String t = url.substring(w + 20);
        int hash = t.indexOf('#');
        if (hash >= 0) t = t.substring(0, hash);
        t = S(tp::urlDecode(t.c_str()));
        t.replace('_', ' ');
        openWikiTitle(t, l);
        return;
    }
    busy("Saving page...", url);
    String path, title, err;
    if (!saveWebPage(url, path, title, err)) { message("Web", "Couldn't open it: " + err); return; }
    reader::open(path, 0);
}

static String stripTags(const String& s)
{
    String o;
    bool in = false;
    for (size_t i = 0; i < s.length(); i++) {
        if (s[i] == '<') in = true;
        else if (s[i] == '>') in = false;
        else if (!in) o += s[i];
    }
    return S(tp::decodeHtml(o.c_str()));
}

void webSearch()
{
    if (!needWifi()) return;
    static String q;
    while (true) {
        if (!input("Search the web", q, false, 150)) return;
        q.trim();
        if (!q.length()) continue;
        busy("Searching...", q);
        std::vector<tp::SearchResult> res;
        String brave = store::cfg("brave_key");
        String err;
        if (brave.length()) {
            String body;
            net::Resp r = net::getString("https://api.search.brave.com/res/v1/web/search?count=12&q=" + S(tp::urlEncode(q.c_str())),
                                         body, 96 * 1024, {{"Accept", "application/json"}, {"X-Subscription-Token", brave}});
            JsonDocument filter;
            filter["web"]["results"][0]["title"] = true;
            filter["web"]["results"][0]["url"] = true;
            filter["web"]["results"][0]["description"] = true;
            JsonDocument doc;
            if (r.ok() && !deserializeJson(doc, body, DeserializationOption::Filter(filter))) {
                for (JsonObject o : doc["web"]["results"].as<JsonArray>())
                    res.push_back({stripTags(o["title"] | "").c_str(), String(o["url"] | "").c_str(), stripTags(o["description"] | "").c_str()});
            } else {
                err = net::errorText(r);
            }
        } else {
            tp::DdgLiteParser ddg;
            net::Resp r = net::request("https://lite.duckduckgo.com/lite/", "POST", "q=" + S(tp::urlEncode(q.c_str())) + "&kl=us-en",
                                       {{"Content-Type", "application/x-www-form-urlencoded"}, {"Accept", "text/html"}},
                                       [&](const uint8_t* b, size_t n) {
                for (size_t i = 0; i < n; i++) ddg.feed(b[i]);
                return true;
            });
            res = ddg.results;
            if (!r.ok()) err = net::errorText(r);
        }
        if (res.empty()) {
            if (confirm("No web results" + (err.length() ? " (" + err + ")" : String("")) +
                        ". DuckDuckGo sometimes blocks small devices. Search Wikipedia instead?"))
                wikiSearch(q);
            continue;
        }
        std::vector<Item> items;
        for (auto& x : res) {
            String host = S(x.url);
            int a = host.indexOf("://");
            if (a >= 0) host = host.substring(a + 3);
            int sl = host.indexOf('/');
            if (sl > 0) host = host.substring(0, sl);
            items.push_back({S(x.title).length() ? S(x.title) : host, host + "  " + S(x.snippet)});
        }
        int sel = 0;
        while (true) {
            char key = 0;
            sel = list("Web: " + q, items, sel, "Enter=read  i=info  w=Wikipedia  `=back", "iw", &key);
            if (sel < 0) break;
            if (key == 'w') { wikiSearch(q); continue; }
            if (key == 'i') { message(S(res[sel].title), S(res[sel].url) + "\n\n" + S(res[sel].snippet)); continue; }
            openResult(S(res[sel].url));
        }
    }
}

// ---------------------------------------------------------------- Ask AI
static std::vector<std::pair<String, String>> chat;   // role, text

static String jsonEsc(const String& s)
{
    String o;
    o.reserve(s.length() + 16);
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\r': break;
        case '\t': o += "\\t"; break;
        default:
            if ((uint8_t)c < 0x20) break;
            o += c;
        }
    }
    return o;
}

static const char* SYSTEM_PROMPT =
    "You are a helpful assistant on a tiny handheld reader with a 240x135 pixel screen and no images. "
    "Answer in plain text: no Markdown, no tables, no code fences, no emoji. "
    "Keep answers short and clear (a few short paragraphs at most) unless the user asks for more.";

static String cleanAnswer(const String& in)
{
    String out;
    int i = 0, n = in.length();
    while (i < n) {
        int nl = in.indexOf('\n', i);
        if (nl < 0) nl = n;
        String line = in.substring(i, nl);
        i = nl + 1;
        line.replace("**", "");
        line.replace("__", "");
        line.trim();
        if (line.startsWith("```")) continue;
        while (line.startsWith("#")) line = line.substring(1);
        line.trim();
        if (!line.length()) continue;
        out += line + "\n";
    }
    return out;
}

struct AiRouter : tp::JsonExtractor::Router {
    String textKey;
    tp::StringSink answer{24 * 1024}, stop{40}, err{600};
    tp::Sink* sinkFor(const std::string& k) override
    {
        if (k == textKey.c_str()) return &answer;
        if (k == "stop_reason" || k == "finish_reason") return &stop;
        if (k == "message" || k == "error") return &err;
        return nullptr;
    }
    void endValue(const std::string& k) override
    {
        if (k == textKey.c_str()) answer.put('\n');
    }
};

static bool aiAsk(const String& question, String& answer, String& err)
{
    String provider = store::cfg("ai_provider", "anthropic");
    provider.toLowerCase();
    String key = store::cfg("ai_key");
    String model = store::cfg("ai_model", provider == "anthropic" ? "claude-opus-5-5" : "llama3.2");
    String url;
    net::Headers h = {{"Content-Type", "application/json"}};
    String body;
    String msgs;
    for (auto& m : chat) {
        if (msgs.length()) msgs += ",";
        msgs += "{\"role\":\"" + m.first + "\",\"content\":\"" + jsonEsc(m.second) + "\"}";
    }
    if (msgs.length()) msgs += ",";
    msgs += "{\"role\":\"user\",\"content\":\"" + jsonEsc(question) + "\"}";
    AiRouter router;
    if (provider == "anthropic") {
        url = store::cfg("ai_url", "https://api.anthropic.com/v1/messages");
        h.push_back({"x-api-key", key});
        h.push_back({"anthropic-version", "2026-10-21"});
        body = "{\"model\":\"" + jsonEsc(model) + "\",\"max_tokens\":4096,\"system\":\"" + jsonEsc(SYSTEM_PROMPT) +
               "\",\"messages\":[" + msgs + "]";
        if (model.indexOf("haiku-4") < 0) body += ",\"output_config\":{\"effort\":\"low\"}";
        if (model.startsWith("claude-opus-5") || model.startsWith("claude-fable-5") || model == "claude-sonnet-5-5") {
            h.push_back({"anthropic-beta", "server-side-fallback-2026-07-01"});
            body += ",\"fallbacks\":\"default\"";
        }
        body += "}";
        router.textKey = "text";
    } else {
        url = store::cfg("ai_url");
        if (key.length()) h.push_back({"Authorization", "Bearer " + key});
        body = "{\"model\":\"" + jsonEsc(model) + "\",\"stream\":false,\"messages\":[{\"role\":\"system\",\"content\":\"" +
               jsonEsc(SYSTEM_PROMPT) + "\"}," + msgs + "]}";
        router.textKey = "content";
    }
    tp::JsonExtractor jx(&router);
    net::Resp r = net::request(url, "POST", body, h, [&](const uint8_t* b, size_t n) {
        for (size_t i = 0; i < n; i++) jx.feed(b[i]);
        return true;
    }, 65000);
    body = "";
    if (!r.ok()) {
        err = router.err.s.size() ? S(router.err.s) : net::errorText(r);
        if (r.code == 401) err = "the API key was refused (" + err + ")";
        return false;
    }
    if (router.stop.s == "refusal") { err = "the model declined to answer that"; return false; }
    answer = cleanAnswer(S(router.answer.s));
    if (!answer.length()) { err = "empty answer"; return false; }
    chat.push_back({"user", question});
    chat.push_back({"assistant", answer});
    // keep the conversation small enough for the device
    size_t total = 0;
    for (auto& m : chat) total += m.second.length();
    while (chat.size() > 2 && (chat.size() > 12 || total > 9000)) {
        total -= chat[0].second.length() + chat[1].second.length();
        chat.erase(chat.begin(), chat.begin() + 2);
    }
    return true;
}

static const char* AI_HELP =
    "Ask AI needs a model to talk to. Set it in /reader/config.txt on the SD card (or from the phone page).\n\n"
    "Free and private, on your PC: install Ollama, run 'ollama pull llama3.2', set OLLAMA_HOST=0.0.0.0, then:\n"
    "ai_provider=openai\nai_url=http://YOUR-PC-IP:11434/v1/chat/completions\nai_model=llama3.2\n\n"
    "Claude (cloud): ai_provider=anthropic and ai_key=your API key.";

void askAI()
{
    String provider = store::cfg("ai_provider", "anthropic");
    bool configured = provider == "anthropic" ? store::cfg("ai_key").length() > 0 : store::cfg("ai_url").length() > 0;
    if (!configured) {
        message("Ask AI setup", AI_HELP);
        return;
    }
    String log = String(store::AI) + "/answers.txt";
    while (true) {
        std::vector<Item> items = {
            {"Ask a question", chat.empty() ? String("starts a new conversation") : String("continues this conversation")},
            {"New conversation", "forget what was said so far"},
            {"Read past answers", "every answer is saved"},
            {"Setup help", provider + " / " + store::cfg("ai_model", provider == "anthropic" ? "claude-opus-5-5" : "")},
        };
        int c = list("Ask AI", items, 0);
        if (c < 0) return;
        if (c == 1) { chat.clear(); toast("Started fresh"); continue; }
        if (c == 2) { if (SD.exists(log)) reader::open(log); else toast("No answers yet"); continue; }
        if (c == 3) { message("Ask AI setup", AI_HELP); continue; }
        String q;
        while (input(chat.empty() ? "Ask AI" : "Follow-up", q, false, 600, "Enter = send    ` = back")) {
            q.trim();
            if (!q.length()) continue;
            if (!needWifi()) break;
            busy("Thinking...", q);
            String answer, err;
            if (!aiAsk(q, answer, err)) {
                message("Ask AI", "No answer: " + err);
                continue;
            }
            File f = SD.open(log, FILE_APPEND);
            uint32_t at = 0;
            if (f) {
                at = f.size();
                String qq = q;
                qq.replace("\n", " ");
                f.print("# " + qq + "\n" + answer);
                f.close();
            }
            reader::open(log, at);
            q = "";
        }
    }
}

}  // namespace online
