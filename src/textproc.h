// Pocket Reader - streaming text processing (no Arduino dependencies, so it
// can be unit tested on a PC). Everything here works one byte at a time so a
// large download never has to fit in RAM.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>

namespace tp {

// Receives plain ASCII text.
struct Sink {
    virtual ~Sink() {}
    virtual void put(char c) = 0;
    void puts(const char* s) { while (*s) put(*s++); }
};

struct StringSink : Sink {
    std::string s;
    size_t cap;
    explicit StringSink(size_t cap_ = 4096) : cap(cap_) {}
    void put(char c) override { if (s.size() < cap) s += c; }
};

// Writes a Unicode code point as the closest plain ASCII (the device fonts
// only cover ASCII). Unknown symbols are dropped.
void foldCodepoint(uint32_t cp, Sink& out);

// Decodes UTF-8 bytes and folds them to ASCII.
struct Utf8Folder {
    Sink* out;
    uint32_t cp = 0;
    int need = 0;
    explicit Utf8Folder(Sink* o = nullptr) : out(o) {}
    void feed(uint8_t b);
    void feedCp(uint32_t c) { foldCodepoint(c, *out); }
};

// Collapses runs of spaces, and turns text with newlines into "one paragraph
// per line" with at most one empty line removed. Used by HTML and JSON paths.
struct ParagraphWriter : Sink {
    Sink* out;
    bool atLineStart = true;
    bool pendingSpace = false;
    int newlines = 0;
    size_t written = 0;
    explicit ParagraphWriter(Sink* o) : out(o) {}
    void put(char c) override;
    void breakParagraph() { if (!atLineStart) { emit('\n'); atLineStart = true; } pendingSpace = false; }
private:
    void emit(char c) { out->put(c); written++; }
};

// Streams through a JSON document and calls `onString` with each string value
// whose key is in `keys`. The string is delivered decoded and ASCII-folded to
// the sink returned by `sinkFor(key)` (nullptr = skip).
struct JsonExtractor {
    struct Router {
        virtual ~Router() {}
        virtual Sink* sinkFor(const std::string& key) = 0;
        virtual void endValue(const std::string& key) {}
    };
    Router* router;
    explicit JsonExtractor(Router* r) : router(r) {}
    void feed(uint8_t b);
    void feed(const char* s, size_t n) { for (size_t i = 0; i < n; i++) feed((uint8_t)s[i]); }

private:
    std::vector<char> stack;      // '{' or '['
    bool inString = false, esc = false, isKey = false, expectKey = false;
    int uniLeft = 0;
    uint32_t uni = 0, hiSurrogate = 0;
    std::string curKey, lastKey;
    Sink* target = nullptr;
    struct FoldSink : Sink { Sink* to = nullptr; void put(char c) override { if (to) to->put(c); } } fold;
    Utf8Folder utf;
    void strByte(uint8_t b);
    void strCp(uint32_t cp);
};

// Minimal HTML tokenizer. Calls onTag(name, attrs, closing) and onText(byte).
struct HtmlTokenizer {
    virtual ~HtmlTokenizer() {}
    virtual void onTag(const std::string& name, const std::string& attrs, bool closing) = 0;
    virtual void onText(char c) = 0;   // raw bytes (entities not decoded)
    void feed(uint8_t b);
    // Pulls `name="value"` (or single quotes / bare) out of an attribute string.
    static std::string attr(const std::string& attrs, const char* name);
private:
    enum { TEXT, TAG, COMMENT, RAWSKIP } st = TEXT;
    std::string tag;
    std::string rawEnd;   // for <script>/<style>: closing tag we wait for
    std::string rawBuf;
    int dashes = 0;
};

// Decodes HTML entities (&amp; &#8217; ...) into code points for a sink.
struct EntityDecoder {
    Utf8Folder* utf;
    bool inEnt = false;
    std::string ent;
    explicit EntityDecoder(Utf8Folder* u) : utf(u) {}
    void feed(char c);
    void flush();
};

// Turns an HTML page into readable paragraphs, dropping scripts, menus, etc.
// Headings come out as "# Heading" lines.
struct HtmlToText : HtmlTokenizer {
    ParagraphWriter para;
    Utf8Folder utf;
    EntityDecoder ent;
    std::string title;
    bool inTitle = false;
    int skipDepth = 0;
    size_t limit;
    explicit HtmlToText(Sink* out, size_t limit_ = 400000)
        : para(out), utf(&para), ent(&utf), limit(limit_) {}
    void onTag(const std::string& name, const std::string& attrs, bool closing) override;
    void onText(char c) override;
    bool full() const { return para.written >= limit; }
};

// Pulls result links and snippets out of a DuckDuckGo "lite" results page.
struct SearchResult { std::string title, url, snippet; };
struct DdgLiteParser : HtmlTokenizer {
    std::vector<SearchResult> results;
    size_t maxResults = 12;
    void onTag(const std::string& name, const std::string& attrs, bool closing) override;
    void onText(char c) override;
private:
    enum { NONE, TITLE, SNIPPET } grab = NONE;
    StringSink buf{600};
    Utf8Folder utf{&buf};
    EntityDecoder ent{&utf};
    void finish();
};

// Undo %XX escapes (for DuckDuckGo redirect links).
std::string urlDecode(const std::string& s);
std::string urlEncode(const std::string& s);
std::string trim(const std::string& s);
std::string decodeHtml(const std::string& s);   // entities + UTF-8 -> ASCII

// Takes Wikipedia's plain-text extract (paragraphs separated by newlines,
// headings written as "== Name ==") and writes reader format: one paragraph
// per line, headings as "# Name", and stops at the reference sections.
// Records the byte offset of every heading for the chapter list.
struct WikiWriter : Sink {
    Sink* out;
    std::vector<std::pair<size_t, std::string>> toc;
    size_t written = 0;
    bool stopped = false;
    std::string line;
    explicit WikiWriter(Sink* o) : out(o) {}
    void put(char c) override;
    void finish();
private:
    void emitLine();
};

}  // namespace tp
