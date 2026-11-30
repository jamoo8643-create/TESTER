// Pocket Reader - screen, keyboard and small reusable widgets.
#include "ui.h"
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>

namespace ui {

M5Canvas canvas(&M5Cardputer.Display);

static constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

static Theme THEMES[] = {
    {"Night", rgb(14, 14, 18), rgb(232, 226, 210), rgb(120, 116, 128), rgb(255, 72, 64), rgb(32, 30, 40), rgb(56, 50, 72), rgb(255, 72, 64)},
    {"Paper", rgb(244, 236, 216), rgb(36, 30, 26), rgb(140, 124, 104), rgb(200, 30, 30), rgb(226, 214, 188), rgb(206, 190, 160), rgb(210, 20, 20)},
    {"Ink", rgb(0, 0, 0), rgb(255, 255, 255), rgb(140, 140, 140), rgb(255, 40, 40), rgb(28, 28, 28), rgb(60, 60, 60), rgb(255, 40, 40)},
    {"Terminal", rgb(0, 10, 4), rgb(120, 255, 150), rgb(40, 140, 70), rgb(255, 220, 80), rgb(0, 30, 12), rgb(0, 60, 26), rgb(255, 80, 80)},
};
Theme T = THEMES[0];

int themeCount() { return sizeof(THEMES) / sizeof(THEMES[0]); }
const char* themeName(int i) { return THEMES[(i % themeCount() + themeCount()) % themeCount()].name; }
void setTheme(int i) { T = THEMES[(i % themeCount() + themeCount()) % themeCount()]; }

const lgfx::IFont* FONT_UI = &fonts::DejaVu12;
const lgfx::IFont* FONT_SMALL = &fonts::Font0;

static int rot = 1;

void setRotation(int r)
{
    rot = r & 3;
    M5Cardputer.Display.setRotation(rot);
    M5Cardputer.Display.fillScreen(TFT_BLACK);
}
int rotation() { return rot; }

void begin(int r)
{
    if (r >= 0) {
        setRotation(r);
    } else {
        // M5GFX 0.3+ offsets the Cardputer panel rotation; pick the landscape one.
        setRotation(1);
        if (M5Cardputer.Display.width() < M5Cardputer.Display.height()) setRotation(0);
    }
    canvas.setColorDepth(8);
    canvas.createSprite(W, H);
    canvas.setTextWrap(false);
}

void setBrightness(int b) { M5Cardputer.Display.setBrightness(constrain(b, 8, 255)); }

void push() { canvas.pushSprite(0, 0); }

// ------------------------------------------------------------- Cypher OS
bool underCypher()
{
    const esp_partition_t* run = esp_ota_get_running_partition();
    return run && run->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1 &&
           esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "littlefs");
}

bool returnToCypher()
{
    if (!underCypher()) return false;
    const esp_partition_t* app0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, "app0");
    if (!app0) return false;
    Preferences cp;
    cp.begin("cyputeros", false);
    cp.putBool("returnOnce", true);
    cp.putBool("bootToApp", false);
    cp.end();
    if (esp_ota_set_boot_partition(app0) != ESP_OK) return false;
    canvas.fillSprite(TFT_BLACK);
    canvas.setFont(FONT_UI);
    canvas.setTextColor(TFT_WHITE);
    canvas.setTextDatum(middle_center);
    canvas.drawString("Returning to Cypher OS...", W / 2, H / 2);
    push();
    delay(300);
    ESP.restart();
    return true;
}

// ------------------------------------------------------------- keyboard
static uint32_t pressedAt = 0, lastRepeat = 0, lastTick = 0;
void (*backgroundTick)() = nullptr;

static Key readState(bool textMode)
{
    Key k;
    auto& st = M5Cardputer.Keyboard.keysState();
    k.fn = st.fn;
    k.enter = st.enter;
    k.del = st.del;
    k.tab = st.tab;
    for (char c : st.word) k.ch = c;
    if (st.space && !k.ch) k.ch = ' ';
    if (k.ch == '`' || k.ch == 27) { k.esc = true; k.ch = 0; }
    if (!textMode || k.fn) {
        switch (k.ch) {
        case ';': k.up = true; k.ch = 0; break;
        case '.': k.down = true; k.ch = 0; break;
        case ',': k.left = true; k.ch = 0; break;
        case '/': k.right = true; k.ch = 0; break;
        }
    }
    k.any = k.ch || k.enter || k.del || k.esc || k.tab || k.up || k.down || k.left || k.right;
    return k;
}

Key getKey(bool textMode)
{
    M5Cardputer.update();
    Key none;
    uint32_t now = millis();
    if (backgroundTick && now - lastTick > 1000) {
        lastTick = now;
        backgroundTick();
    }
    if (M5Cardputer.Keyboard.isChange()) {
        if (!M5Cardputer.Keyboard.isPressed()) return none;
        pressedAt = now;
        lastRepeat = now;
        Key k = readState(textMode);
        if (k.fn && k.esc) returnToCypher();
        return k;
    }
    // auto-repeat while held
    if (M5Cardputer.Keyboard.isPressed() && now - pressedAt > 420 && now - lastRepeat > 85) {
        lastRepeat = now;
        Key k = readState(textMode);
        if (k.up || k.down || k.left || k.right || k.del || (textMode && k.ch)) return k;
    }
    return none;
}

Key waitKey(uint32_t timeoutMs, bool textMode)
{
    uint32_t start = millis();
    while (true) {
        Key k = getKey(textMode);
        if (k.any) return k;
        if (timeoutMs && millis() - start >= timeoutMs) return Key();
        delay(8);
    }
}

void idle()
{
    getKey();
}

// ------------------------------------------------------------- drawing
void clear() { canvas.fillSprite(T.bg); }

void header(const String& title, const String& right)
{
    canvas.fillRect(0, 0, W, 16, T.panel);
    canvas.setFont(FONT_UI);
    canvas.setTextDatum(middle_left);
    canvas.setTextColor(T.accent);
    canvas.drawString(title, 5, 8);
    if (right.length()) {
        canvas.setFont(FONT_SMALL);
        canvas.setTextDatum(middle_right);
        canvas.setTextColor(T.dim);
        canvas.drawString(right, W - 4, 8);
    }
    canvas.setTextDatum(top_left);
}

void footer(const String& hint)
{
    canvas.fillRect(0, H - 11, W, 11, T.panel);
    canvas.setFont(FONT_SMALL);
    canvas.setTextDatum(middle_center);
    canvas.setTextColor(T.dim);
    canvas.drawString(hint, W / 2, H - 5);
    canvas.setTextDatum(top_left);
}

int drawWrapped(const String& s, int x, int y, int w, int maxY, const lgfx::IFont* f, uint16_t color, int lineH)
{
    canvas.setFont(f);
    canvas.setTextColor(color);
    canvas.setTextDatum(top_left);
    if (!lineH) lineH = canvas.fontHeight() + 1;
    int i = 0, n = s.length();
    while (i < n && y + lineH <= maxY + 1) {
        // hard newline
        int nl = s.indexOf('\n', i);
        int end = nl < 0 ? n : nl;
        // take as many words as fit
        int lineEnd = i, lastSpace = -1;
        String line;
        int j = i;
        while (j < end) {
            String trial = s.substring(i, j + 1);
            if (canvas.textWidth(trial) > w) break;
            if (s[j] == ' ') lastSpace = j;
            j++;
        }
        if (j >= end) lineEnd = end;
        else if (lastSpace > i) lineEnd = lastSpace;
        else lineEnd = max(j, i + 1);
        canvas.drawString(s.substring(i, lineEnd), x, y);
        y += lineH;
        i = lineEnd;
        while (i < n && s[i] == ' ') i++;
        if (i < n && s[i] == '\n') i++;
    }
    return y;
}

void busy(const String& what, const String& detail)
{
    clear();
    canvas.setFont(FONT_UI);
    canvas.setTextDatum(middle_center);
    canvas.setTextColor(T.fg);
    canvas.drawString(what, W / 2, H / 2 - 8);
    if (detail.length()) {
        canvas.setFont(FONT_SMALL);
        canvas.setTextColor(T.dim);
        canvas.drawString(detail.substring(0, 38), W / 2, H / 2 + 10);
    }
    // little spinner dots
    static int phase = 0;
    phase = (phase + 1) % 3;
    for (int i = 0; i < 3; i++) canvas.fillCircle(W / 2 - 10 + i * 10, H / 2 + 26, 2, i == phase ? T.accent : T.dim);
    canvas.setTextDatum(top_left);
    push();
}

void message(const String& title, const String& body, bool wait)
{
    clear();
    header(title);
    drawWrapped(body, 6, 22, W - 12, H - 14, &fonts::DejaVu9, T.fg);
    if (wait) footer("any key");
    push();
    if (wait) waitKey();
}

bool confirm(const String& question)
{
    clear();
    header("Confirm");
    drawWrapped(question, 6, 26, W - 12, H - 14, FONT_UI, T.fg);
    footer("Enter/y = yes    ` / n = no");
    push();
    while (true) {
        Key k = waitKey();
        if (k.enter || k.ch == 'y' || k.ch == 'Y') return true;
        if (k.esc || k.ch == 'n' || k.ch == 'N' || k.del) return false;
    }
}

void toast(const String& msg, uint32_t ms)
{
    canvas.setFont(FONT_UI);
    int w = min(W - 10, (int)canvas.textWidth(msg) + 16);
    int x = (W - w) / 2, y = H / 2 - 12;
    canvas.fillRoundRect(x, y, w, 24, 5, T.panel);
    canvas.drawRoundRect(x, y, w, 24, 5, T.accent);
    canvas.setTextDatum(middle_center);
    canvas.setTextColor(T.fg);
    canvas.drawString(msg, W / 2, y + 12);
    canvas.setTextDatum(top_left);
    push();
    uint32_t t = millis();
    while (millis() - t < ms) { getKey(); delay(10); }
}

// ------------------------------------------------------------- list
int list(const String& title, const std::vector<Item>& items, int sel, const String& hint,
         const char* extra, char* pressed)
{
    if (pressed) *pressed = 0;
    bool two = false;
    for (auto& it : items) if (it.sub.length()) { two = true; break; }
    const int top = 18, bottom = hint.length() ? H - 12 : H;
    const int rowH = two ? 26 : 16;
    const int rows = max(1, (bottom - top) / rowH);
    int n = items.size();
    if (sel >= n) sel = n - 1;
    if (sel < 0) sel = 0;
    int scroll = max(0, sel - rows / 2);
    bool dirty = true;
    while (true) {
        if (dirty) {
            dirty = false;
            if (sel < scroll) scroll = sel;
            if (sel >= scroll + rows) scroll = sel - rows + 1;
            clear();
            header(title, n ? String(sel + 1) + "/" + String(n) : String(""));
            if (!n) {
                canvas.setFont(FONT_UI);
                canvas.setTextColor(T.dim);
                canvas.drawString("(nothing here yet)", 8, top + 8);
            }
            for (int r = 0; r < rows && scroll + r < n; r++) {
                int i = scroll + r;
                int y = top + r * rowH;
                const Item& it = items[i];
                if (i == sel) {
                    canvas.fillRoundRect(2, y, W - 8, rowH - 1, 3, T.sel);
                    canvas.fillRect(2, y + 2, 2, rowH - 5, T.accent);
                }
                canvas.setFont(FONT_UI);
                canvas.setTextDatum(top_left);
                canvas.setTextColor(it.color ? it.color : T.fg);
                String l = it.label;
                while (l.length() > 1 && canvas.textWidth(l) > W - 20) l.remove(l.length() - 1);
                if (l.length() < it.label.length()) { l.remove(l.length() - 1); l += "..."; }
                canvas.drawString(l, 8, y + 2);
                if (two && it.sub.length()) {
                    canvas.setFont(FONT_SMALL);
                    canvas.setTextColor(T.dim);
                    String s = it.sub;
                    if (s.length() > 37) s = s.substring(0, 36) + "...";
                    canvas.drawString(s, 9, y + 16);
                }
            }
            // scrollbar
            if (n > rows) {
                int bh = max(8, (bottom - top) * rows / n);
                int by = top + (bottom - top - bh) * scroll / max(1, n - rows);
                canvas.fillRect(W - 4, top, 2, bottom - top, T.panel);
                canvas.fillRect(W - 4, by, 2, bh, T.accent);
            }
            if (hint.length()) footer(hint);
            push();
        }
        Key k = getKey();
        if (!k.any) { delay(8); continue; }
        if (k.esc) return -1;
        if (k.up && n) { sel = (sel - 1 + n) % n; dirty = true; }
        else if (k.down && n) { sel = (sel + 1) % n; dirty = true; }
        else if (k.left && n) { sel = max(0, sel - rows); dirty = true; }
        else if (k.right && n) { sel = min(n - 1, sel + rows); dirty = true; }
        else if ((k.enter || k.ch == ' ') && n) return sel;
        else if (k.del && extra && strchr(extra, 8)) { if (pressed) *pressed = 8; return n ? sel : -1; }
        else if (k.ch && extra && strchr(extra, k.ch)) { if (pressed) *pressed = k.ch; return n ? sel : -1; }
    }
}

// ------------------------------------------------------------- text entry
bool input(const String& title, String& text, bool password, size_t maxLen, const String& hint)
{
    bool dirty = true;
    uint32_t blink = millis();
    bool caret = true, reveal = false;
    while (true) {
        if (millis() - blink > 450) { blink = millis(); caret = !caret; dirty = true; }
        if (dirty) {
            dirty = false;
            clear();
            header(title);
            String shown = (password && !reveal) ? String() : text;
            if (password && !reveal) for (size_t i = 0; i < text.length(); i++) shown += (i + 1 == text.length()) ? text[i] : '*';
            canvas.fillRoundRect(4, 24, W - 8, H - 24 - 16, 4, T.panel);
            canvas.drawRoundRect(4, 24, W - 8, H - 24 - 16, 4, T.dim);
            String withCaret = shown + (caret ? "_" : " ");
            // show the tail if it overflows
            canvas.setFont(FONT_UI);
            int lines = (H - 24 - 16 - 8) / 15;
            String vis = withCaret;
            while (vis.length() > 1) {
                // rough check: chars per line ~ 32
                int needed = (canvas.textWidth(vis) / (W - 20)) + 1;
                if (needed <= lines) break;
                vis = vis.substring(8);
            }
            drawWrapped(vis, 10, 30, W - 20, H - 18, FONT_UI, T.fg, 15);
            footer(hint.length() ? hint : password ? String("Enter=OK  Tab=show/hide  `=cancel") : String("Enter = OK    ` = cancel"));
            push();
        }
        Key k = getKey(true);
        if (!k.any) { delay(8); continue; }
        caret = true;
        blink = millis();
        dirty = true;
        if (k.esc) return false;
        if (k.enter) return true;
        if (k.tab && password) { reveal = !reveal; continue; }
        if (k.del) { if (text.length()) text.remove(text.length() - 1); continue; }
        if (k.ch >= 32 && k.ch < 127 && text.length() < maxLen) text += k.ch;
    }
}

}  // namespace ui
