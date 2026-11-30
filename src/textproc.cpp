// Pocket Reader - streaming text processing. See textproc.h.
#include "textproc.h"
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

namespace tp {

// ------------------------------------------------------------- ASCII folding
static const char LATIN1_C0[] =   // U+00C0..U+00FF, special cases handled below
    "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTs"
    "aaaaaaaceeeeiiiidnooooo/ouuuuyty";
static_assert(sizeof(LATIN1_C0) == 65, "latin1 table");

static const char LATIN_EXT_A[] =  // U+0100..U+017F
    "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGg"
    "GgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlL"
    "lLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSs"
    "SsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
static_assert(sizeof(LATIN_EXT_A) == 129, "latin ext-a table");

void foldCodepoint(uint32_t cp, Sink& o)
{
    if (cp == '\n') { o.put('\n'); return; }
    if (cp == '\t') { o.put(' '); return; }
    if (cp < 0x20 || cp == 0x7F) return;
    if (cp < 0x7F) { o.put((char)cp); return; }
    if (cp >= 0xC0 && cp <= 0xFF) {
        switch (cp) {
        case 0xC6: o.puts("AE"); return;
        case 0xE6: o.puts("ae"); return;
        case 0xDF: o.puts("ss"); return;
        case 0xDE: o.puts("Th"); return;
        case 0xFE: o.puts("th"); return;
        }
        o.put(LATIN1_C0[cp - 0xC0]);
        return;
    }
    if (cp >= 0x100 && cp <= 0x17F) {
        if (cp == 0x152) { o.puts("OE"); return; }
        if (cp == 0x153) { o.puts("oe"); return; }
        if (cp == 0x132) { o.puts("IJ"); return; }
        if (cp == 0x133) { o.puts("ij"); return; }
        o.put(LATIN_EXT_A[cp - 0x100]);
        return;
    }
    const char* s = nullptr;
    switch (cp) {
    case 0xA0: s = " "; break;
    case 0xA1: s = "!"; break;
    case 0xA2: s = "c"; break;
    case 0xA3: s = "GBP "; break;
    case 0xA5: s = "JPY "; break;
    case 0xA7: s = "S"; break;
    case 0xA9: s = "(c)"; break;
    case 0xAA: s = "a"; break;
    case 0xAB: case 0xBB: s = "\""; break;
    case 0xAE: s = "(R)"; break;
    case 0xB0: s = " deg"; break;
    case 0xB1: s = "+/-"; break;
    case 0xB2: s = "2"; break;
    case 0xB3: s = "3"; break;
    case 0xB4: s = "'"; break;
    case 0xB5: s = "u"; break;
    case 0xB6: s = "P"; break;
    case 0xB7: s = "."; break;
    case 0xB9: s = "1"; break;
    case 0xBA: s = "o"; break;
    case 0xBC: s = "1/4"; break;
    case 0xBD: s = "1/2"; break;
    case 0xBE: s = "3/4"; break;
    case 0xBF: s = "?"; break;
    case 0x2002: case 0x2003: case 0x2004: case 0x2005: case 0x2006:
    case 0x2007: case 0x2008: case 0x2009: case 0x200A: case 0x202F: s = " "; break;
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2212: s = "-"; break;
    case 0x2014: case 0x2015: s = "--"; break;
    case 0x2018: case 0x2019: case 0x201A: case 0x201B: case 0x2032: s = "'"; break;
    case 0x201C: case 0x201D: case 0x201E: case 0x2033: s = "\""; break;
    case 0x2022: case 0x25CF: s = "*"; break;
    case 0x2026: s = "..."; break;
    case 0x2039: s = "<"; break;
    case 0x203A: s = ">"; break;
    case 0x20AC: s = "EUR "; break;
    case 0x2122: s = "(TM)"; break;
    case 0x2190: s = "<-"; break;
    case 0x2192: s = "->"; break;
    case 0x2248: s = "~"; break;
    case 0x2260: s = "!="; break;
    case 0x2264: s = "<="; break;
    case 0x2265: s = ">="; break;
    case 0x00D7: s = "x"; break;
    case 0x2044: s = "/"; break;
    case 0x2153: s = "1/3"; break;
    case 0x2154: s = "2/3"; break;
    }
    if (s) o.puts(s);
    // everything else (combining marks, non-Latin scripts, emoji) is dropped
}

void Utf8Folder::feed(uint8_t b)
{
    if (need > 0) {
        if ((b & 0xC0) == 0x80) {
            cp = (cp << 6) | (b & 0x3F);
            if (--need == 0) foldCodepoint(cp, *out);
            return;
        }
        need = 0;  // broken sequence: fall through and treat b fresh
    }
    if (b < 0x80) { foldCodepoint(b, *out); return; }
    if ((b & 0xE0) == 0xC0) { cp = b & 0x1F; need = 1; return; }
    if ((b & 0xF0) == 0xE0) { cp = b & 0x0F; need = 2; return; }
    if ((b & 0xF8) == 0xF0) { cp = b & 0x07; need = 3; return; }
    foldCodepoint(b, *out);  // stray byte: assume Latin-1 / Windows-1252
}

// --------------------------------------------------------- paragraph writer
void ParagraphWriter::put(char c)
{
    if (c == '\n') {
        newlines++;
        if (!atLineStart) { emit('\n'); atLineStart = true; }
        pendingSpace = false;
        return;
    }
    if (c == ' ' || c == '\t' || c == '\r') {
        if (!atLineStart) pendingSpace = true;
        return;
    }
    if (pendingSpace) { emit(' '); pendingSpace = false; }
    emit(c);
    atLineStart = false;
}

// ----------------------------------------------------------------- JSON
void JsonExtractor::strByte(uint8_t b)
{
    if (isKey) { if (curKey.size() < 64) curKey += (char)b; return; }
    if (target) utf.feed(b);
}

void JsonExtractor::strCp(uint32_t cp)
{
    if (isKey) { if (cp < 128 && curKey.size() < 64) curKey += (char)cp; return; }
    if (target) foldCodepoint(cp, fold);
}

void JsonExtractor::feed(uint8_t b)
{
    if (inString) {
        if (uniLeft > 0) {
            int v = (b >= '0' && b <= '9') ? b - '0'
                  : (b >= 'a' && b <= 'f') ? b - 'a' + 10
                  : (b >= 'A' && b <= 'F') ? b - 'A' + 10 : 0;
            uni = (uni << 4) | v;
            if (--uniLeft == 0) {
                if (uni >= 0xD800 && uni <= 0xDBFF) {
                    hiSurrogate = uni;
                } else if (uni >= 0xDC00 && uni <= 0xDFFF) {
                    if (hiSurrogate) strCp(0x10000 + ((hiSurrogate - 0xD800) << 10) + (uni - 0xDC00));
                    hiSurrogate = 0;
                } else {
                    hiSurrogate = 0;
                    strCp(uni);
                }
            }
            return;
        }
        if (esc) {
            esc = false;
            switch (b) {
            case 'n': strCp('\n'); break;
            case 't': strCp(' '); break;
            case 'r': case 'b': case 'f': break;
            case 'u': uniLeft = 4; uni = 0; break;
            default: strCp(b); break;
            }
            return;
        }
        if (b == '\\') { esc = true; return; }
        if (b == '"') {
            inString = false;
            if (isKey) {
                lastKey = curKey;
            } else if (target) {
                target = nullptr;
                fold.to = nullptr;
                router->endValue(lastKey);
            }
            return;
        }
        strByte(b);
        return;
    }
    char top = stack.empty() ? 0 : stack.back();
    switch (b) {
    case '"':
        inString = true;
        esc = false;
        uniLeft = 0;
        isKey = expectKey;
        expectKey = false;
        if (isKey) {
            curKey.clear();
        } else {
            target = router->sinkFor(top == '{' ? lastKey : std::string("[]") + lastKey);
            fold.to = target;
            utf.out = &fold;
            utf.need = 0;
        }
        break;
    case '{': stack.push_back('{'); expectKey = true; break;
    case '[': stack.push_back('['); expectKey = false; break;
    case '}': case ']':
        if (!stack.empty()) stack.pop_back();
        expectKey = false;
        break;
    case ',': expectKey = (top == '{'); break;
    case ':': expectKey = false; break;
    default: break;
    }
}

// ----------------------------------------------------------------- HTML
static std::string lower(std::string s)
{
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

void HtmlTokenizer::feed(uint8_t b)
{
    switch (st) {
    case TEXT:
        if (b == '<') { st = TAG; tag.clear(); }
        else onText((char)b);
        return;
    case TAG:
        if (tag.empty() && !(isalpha(b) || b == '/' || b == '!' || b == '?')) {
            onText('<');
            onText((char)b);
            st = TEXT;
            return;
        }
        if (b == '>') {
            st = TEXT;
            bool closing = !tag.empty() && tag[0] == '/';
            size_t i = closing ? 1 : 0, j = i;
            while (j < tag.size() && (isalnum((unsigned char)tag[j]) || tag[j] == '-' || tag[j] == ':')) j++;
            std::string name = lower(tag.substr(i, j - i));
            std::string attrs = j < tag.size() ? tag.substr(j) : std::string();
            if (name.empty()) return;  // <!doctype>, <?xml?>
            onTag(name, attrs, closing);
            if (!closing && (name == "script" || name == "style" || name == "noscript" ||
                             name == "svg" || name == "template" || name == "math")) {
                bool selfClose = !attrs.empty() && attrs.back() == '/';
                if (!selfClose) {
                    st = RAWSKIP;
                    rawEnd = "</" + name;
                    rawBuf.clear();
                }
            }
            return;
        }
        if (tag.size() < 2048) tag += (char)b;
        if (tag == "!--") { st = COMMENT; dashes = 0; }
        return;
    case COMMENT:
        if (b == '-') dashes++;
        else if (b == '>' && dashes >= 2) st = TEXT;
        else dashes = 0;
        return;
    case RAWSKIP:
        rawBuf += (char)tolower(b);
        if (rawBuf.size() > rawEnd.size()) rawBuf.erase(0, rawBuf.size() - rawEnd.size());
        if (rawBuf == rawEnd) {
            st = TAG;
            tag = rawEnd.substr(1);
        }
        return;
    }
}

std::string HtmlTokenizer::attr(const std::string& attrs, const char* name)
{
    std::string a = lower(attrs);
    std::string n = name;
    size_t pos = 0;
    while ((pos = a.find(n, pos)) != std::string::npos) {
        bool startOk = pos == 0 || isspace((unsigned char)a[pos - 1]);
        size_t k = pos + n.size();
        while (k < a.size() && isspace((unsigned char)a[k])) k++;
        if (startOk && k < a.size() && a[k] == '=') {
            k++;
            while (k < a.size() && isspace((unsigned char)a[k])) k++;
            if (k >= a.size()) return "";
            char q = attrs[k];
            if (q == '"' || q == '\'') {
                size_t e = attrs.find(q, k + 1);
                return attrs.substr(k + 1, e == std::string::npos ? std::string::npos : e - k - 1);
            }
            size_t e = k;
            while (e < attrs.size() && !isspace((unsigned char)attrs[e]) && attrs[e] != '>') e++;
            return attrs.substr(k, e - k);
        }
        pos = k;
    }
    return "";
}

struct NamedEnt { const char* n; uint32_t cp; };
static const NamedEnt ENTS[] = {
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", 0xA0},
    {"mdash", 0x2014}, {"ndash", 0x2013}, {"rsquo", 0x2019}, {"lsquo", 0x2018},
    {"rdquo", 0x201D}, {"ldquo", 0x201C}, {"hellip", 0x2026}, {"copy", 0xA9},
    {"reg", 0xAE}, {"trade", 0x2122}, {"deg", 0xB0}, {"times", 0xD7}, {"middot", 0xB7},
    {"bull", 0x2022}, {"laquo", 0xAB}, {"raquo", 0xBB}, {"eacute", 0xE9}, {"egrave", 0xE8},
    {"aacute", 0xE1}, {"agrave", 0xE0}, {"iacute", 0xED}, {"oacute", 0xF3}, {"uacute", 0xFA},
    {"ntilde", 0xF1}, {"ouml", 0xF6}, {"uuml", 0xFC}, {"auml", 0xE4}, {"ccedil", 0xE7},
    {"szlig", 0xDF}, {"pound", 0xA3}, {"euro", 0x20AC}, {"cent", 0xA2}, {"thinsp", 0x2009},
    {"ensp", 0x2002}, {"emsp", 0x2003}, {"minus", 0x2212}, {"frac12", 0xBD}, {"shy", 0},
    {"zwj", 0}, {"zwnj", 0}, {"lrm", 0}, {"rlm", 0}, {"sbquo", 0x201A}, {"bdquo", 0x201E},
};

void EntityDecoder::flush()
{
    if (!inEnt) return;
    inEnt = false;
    utf->feed('&');
    for (char c : ent) utf->feed((uint8_t)c);
    ent.clear();
}

void EntityDecoder::feed(char c)
{
    if (!inEnt) {
        if (c == '&') { inEnt = true; ent.clear(); }
        else utf->feed((uint8_t)c);
        return;
    }
    if (c == ';') {
        inEnt = false;
        uint32_t cp = 0xFFFFFFFF;
        if (!ent.empty() && ent[0] == '#') {
            if (ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X')) cp = strtoul(ent.c_str() + 2, nullptr, 16);
            else cp = strtoul(ent.c_str() + 1, nullptr, 10);
            if (cp >= 0x80 && cp < 0xA0) {   // Windows-1252 quirks in numeric entities
                static const uint16_t W[32] = {0x20AC,0,0x201A,0x192,0x201E,0x2026,0x2020,0x2021,0x2C6,0x2030,0x160,0x2039,0x152,0,0x17D,0,
                                               0,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x2DC,0x2122,0x161,0x203A,0x153,0,0x17E,0x178};
                cp = W[cp - 0x80];
            }
        } else {
            for (auto& e : ENTS) if (ent == e.n) { cp = e.cp; break; }
        }
        if (cp != 0xFFFFFFFF && cp != 0) utf->feedCp(cp);
        ent.clear();
        return;
    }
    if ((isalnum((unsigned char)c) || c == '#') && ent.size() < 10) { ent += c; return; }
    flush();
    feed(c);
}

std::string decodeHtml(const std::string& in)
{
    StringSink out(in.size() + 8);
    Utf8Folder u(&out);
    EntityDecoder d(&u);
    for (char c : in) d.feed(c);
    d.flush();
    return trim(out.s);
}

static bool isBlock(const std::string& n)
{
    static const char* B[] = {"p", "div", "br", "li", "tr", "h1", "h2", "h3", "h4", "h5", "h6",
                              "section", "article", "blockquote", "pre", "ul", "ol", "table",
                              "dd", "dt", "dl", "hr", "main", "header", "figcaption", "caption", "td"};
    for (auto b : B) if (n == b) return true;
    return false;
}

static bool isVoid(const std::string& n)
{
    static const char* V[] = {"br", "img", "hr", "meta", "link", "input", "source", "wbr", "area", "col", "embed"};
    for (auto v : V) if (n == v) return true;
    return false;
}

static bool junkAttrs(const std::string& attrs)
{
    std::string a = lower(HtmlTokenizer::attr(attrs, "class") + " " + HtmlTokenizer::attr(attrs, "id") + " " +
                          HtmlTokenizer::attr(attrs, "role"));
    static const char* J[] = {"navigation", "navbar", "navbox", "sidebar", "cookie", "menu", "footer",
                              "breadcrumb", "share", "social", "advert", "promo", "newsletter", "related",
                              "comments", "skip-link", "banner", "modal", "popup", "subscribe"};
    for (auto j : J) if (a.find(j) != std::string::npos) return true;
    return false;
}

static std::string skipName;

void HtmlToText::onTag(const std::string& name, const std::string& attrs, bool closing)
{
    if (skipDepth > 0) {
        if (name == skipName && !isVoid(name)) {
            if (closing) skipDepth--;
            else if (attrs.empty() || attrs.back() != '/') skipDepth++;
        }
        return;
    }
    if (name == "title") { inTitle = !closing; return; }
    if (!closing && !isVoid(name)) {
        bool skip = name == "nav" || name == "footer" || name == "aside" || name == "form" ||
                    name == "button" || name == "select" || name == "iframe" || name == "dialog";
        if (!skip && (name == "div" || name == "ul" || name == "section" || name == "header" || name == "table"))
            skip = junkAttrs(attrs);
        if (skip) { skipName = name; skipDepth = 1; return; }
    }
    if (isBlock(name)) {
        ent.flush();
        if (name == "td" && !closing) { para.put(' '); return; }
        para.breakParagraph();
        if (!closing && (name == "h1" || name == "h2" || name == "h3")) para.puts("# ");
        if (!closing && name == "li") para.puts("- ");
    }
}

void HtmlToText::onText(char c)
{
    if (inTitle) { if (title.size() < 120) title += (c == '\n' || c == '\r') ? ' ' : c; return; }
    if (skipDepth > 0 || full()) return;
    if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    ent.feed(c);
}

// ----------------------------------------------------------- DuckDuckGo
std::string urlDecode(const std::string& s)
{
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else if (s[i] == '+') {
            o += ' ';
        } else {
            o += s[i];
        }
    }
    return o;
}

std::string urlEncode(const std::string& s)
{
    static const char* H = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
        else { o += '%'; o += H[c >> 4]; o += H[c & 15]; }
    }
    return o;
}

std::string trim(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

static std::string cleanUrl(std::string u)
{
    for (size_t p = 0; (p = u.find("&amp;", p)) != std::string::npos;) u.replace(p, 5, "&");
    size_t q = u.find("uddg=");
    if (q != std::string::npos) {
        size_t e = u.find('&', q);
        u = urlDecode(u.substr(q + 5, e == std::string::npos ? std::string::npos : e - q - 5));
    }
    if (u.compare(0, 2, "//") == 0) u = "https:" + u;
    return u;
}

static std::string grabTag;

void DdgLiteParser::finish()
{
    ent.flush();
    std::string t = trim(buf.s);
    std::string collapsed;
    for (char c : t) {
        if (c == '\n' || c == '\t' || c == '\r') c = ' ';
        if (c == ' ' && !collapsed.empty() && collapsed.back() == ' ') continue;
        collapsed += c;
    }
    if (grab == TITLE && !results.empty()) results.back().title = collapsed;
    if (grab == SNIPPET && !results.empty()) results.back().snippet = collapsed;
    grab = NONE;
    buf.s.clear();
}

void DdgLiteParser::onTag(const std::string& name, const std::string& attrs, bool closing)
{
    if (grab != NONE) {
        if (closing && name == grabTag) finish();
        return;
    }
    if (closing) return;
    std::string cls = attr(attrs, "class");
    bool isTitle = name == "a" && (cls.find("result-link") != std::string::npos || cls.find("result__a") != std::string::npos);
    bool isSnip = cls.find("result-snippet") != std::string::npos || cls.find("result__snippet") != std::string::npos;
    if (isTitle) {
        std::string url = cleanUrl(attr(attrs, "href"));
        if (url.find("duckduckgo.com/y.js") != std::string::npos || url.find("ad_domain") != std::string::npos) return;
        if (results.size() >= maxResults) return;
        results.push_back({"", url, ""});
        grab = TITLE;
        grabTag = name;
        buf.s.clear();
    } else if (isSnip && !results.empty() && results.back().snippet.empty()) {
        grab = SNIPPET;
        grabTag = name;
        buf.s.clear();
    }
}

void DdgLiteParser::onText(char c)
{
    if (grab != NONE) ent.feed(c);
}

// ----------------------------------------------------------- Wikipedia
void WikiWriter::put(char c)
{
    if (stopped) return;
    if (c == '\n') { emitLine(); return; }
    line += c;
    if (line.size() > 16000) emitLine();
}

void WikiWriter::emitLine()
{
    std::string t = trim(line);
    line.clear();
    if (t.empty() || stopped) return;
    if (t.size() > 4 && t.compare(0, 2, "==") == 0 && t.compare(t.size() - 2, 2, "==") == 0) {
        int level = 0;
        while (level < (int)t.size() && t[level] == '=') level++;
        std::string h = trim(t.substr(level, t.size() - 2 * level));
        static const char* STOP[] = {"References", "See also", "External links", "Notes", "Further reading",
                                     "Bibliography", "Sources", "Citations", "Footnotes", "Notes and references",
                                     "Works cited", "Explanatory notes", "Citations and notes"};
        for (auto s : STOP) if (h == s) { stopped = true; return; }
        if (level <= 3) toc.push_back({written, (level == 3 ? "  " : "") + h});
        std::string o = "# " + h + "\n";
        for (char c : o) out->put(c);
        written += o.size();
        return;
    }
    for (char c : t) out->put(c);
    out->put('\n');
    written += t.size() + 1;
}

void WikiWriter::finish() { emitLine(); }

}  // namespace tp
