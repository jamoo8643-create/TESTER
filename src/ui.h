// Pocket Reader - screen, keyboard and small reusable widgets.
#pragma once
#include <M5Cardputer.h>
#include <vector>

namespace ui {

constexpr int W = 240, H = 135;

extern M5Canvas canvas;

struct Theme {
    const char* name;
    uint16_t bg, fg, dim, accent, panel, sel, focus;
};
extern Theme T;
int themeCount();
const char* themeName(int i);
void setTheme(int i);

extern const lgfx::IFont* FONT_UI;     // menus
extern const lgfx::IFont* FONT_SMALL;  // status bars, hints

void begin(int rotation);
void setRotation(int r);
int rotation();
void setBrightness(int b);
void push();

struct Key {
    char ch = 0;
    bool any = false, enter = false, del = false, esc = false, tab = false, fn = false;
    bool up = false, down = false, left = false, right = false;
};
// Non-blocking. In text mode the ; . , / keys stay letters instead of arrows.
Key getKey(bool textMode = false);
Key waitKey(uint32_t timeoutMs = 0, bool textMode = false);
void idle();   // call often inside long loops (keyboard, launcher hotkey)
// Called about once a second from getKey() (background WiFi roaming).
extern void (*backgroundTick)();

// Cypher OS: returns to the launcher. No-op (returns false) when not launched by it.
bool underCypher();
bool returnToCypher();

void clear();
void header(const String& title, const String& right = "");
void footer(const String& hint);
void busy(const String& what, const String& detail = "");
void message(const String& title, const String& body, bool wait = true);
bool confirm(const String& question);
void toast(const String& msg, uint32_t ms = 900);

// Word-wraps `s` into a box and draws it. Returns the y after the last line.
int drawWrapped(const String& s, int x, int y, int w, int maxY, const lgfx::IFont* f, uint16_t color, int lineH = 0);

struct Item {
    String label, sub;
    uint16_t color = 0;   // 0 = theme fg
    Item() {}
    Item(const String& l, const String& s = "", uint16_t c = 0) : label(l), sub(s), color(c) {}
};
// Returns the chosen index or -1 for back. When a key listed in `extra` is
// pressed, returns the highlighted index and sets *pressed to that key.
int list(const String& title, const std::vector<Item>& items, int sel = 0, const String& hint = "",
         const char* extra = nullptr, char* pressed = nullptr);

// One-line text entry. Returns false if cancelled.
bool input(const String& title, String& text, bool password = false, size_t maxLen = 300, const String& hint = "");

}  // namespace ui
