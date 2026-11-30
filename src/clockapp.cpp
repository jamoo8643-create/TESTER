// Pocket Reader - clock and alarms.
//
// The Cardputer has no battery-backed clock, so the time comes from the
// internet (NTP) whenever WiFi is up, or can be set by hand. Alarms are
// checked once a second from anywhere in the app.
#include "clockapp.h"
#include "ui.h"
#include "net.h"
#include <Preferences.h>
#include <sys/time.h>
#include <time.h>
#include <vector>

using namespace ui;

namespace clockapp {

struct Alarm {
    uint8_t h = 7, m = 0;
    uint8_t days = 0;   // bit 0 = Sunday ... bit 6 = Saturday; 0 = once
    uint8_t on = 1;
};

static std::vector<Alarm> alarms;
static int lastFiredMin = -1;
static time_t snoozeUntil = 0;
static bool ringing = false;

static void save()
{
    Preferences p;
    p.begin("pralarm", false);
    p.putUChar("n", alarms.size());
    if (!alarms.empty()) p.putBytes("a", alarms.data(), alarms.size() * sizeof(Alarm));
    p.end();
}

void begin()
{
    Preferences p;
    p.begin("pralarm", true);
    int n = p.getUChar("n", 0);
    if (n > 0 && n <= 10 && p.getBytesLength("a") == n * sizeof(Alarm)) {
        alarms.resize(n);
        p.getBytes("a", alarms.data(), n * sizeof(Alarm));
    }
    p.end();
}

bool timeValid() { return time(nullptr) > 1700000000; }

static bool use24h()
{
    Preferences p;
    p.begin("pralarm", true);
    bool v = p.getBool("24h", false);
    p.end();
    return v;
}

static String hm(int h, int m, bool h24)
{
    char b[16];
    if (h24) snprintf(b, sizeof(b), "%02d:%02d", h, m);
    else snprintf(b, sizeof(b), "%d:%02d %s", (h + 11) % 12 + 1, m, h < 12 ? "AM" : "PM");
    return b;
}

String nowText()
{
    if (!timeValid()) return "--:--";
    time_t t = time(nullptr);
    struct tm lt;
    localtime_r(&t, &lt);
    return hm(lt.tm_hour, lt.tm_min, use24h());
}

static String daysText(uint8_t d)
{
    if (d == 0) return "once";
    if (d == 0x7F) return "every day";
    if (d == 0x3E) return "weekdays";
    if (d == 0x41) return "weekends";
    static const char* N[] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
    String s;
    for (int i = 0; i < 7; i++) if (d & (1 << i)) { if (s.length()) s += " "; s += N[i]; }
    return s;
}

// minutes until alarm a fires (from now), or -1
static int minutesUntil(const Alarm& a, const struct tm& lt)
{
    if (!a.on) return -1;
    int now = lt.tm_hour * 60 + lt.tm_min;
    for (int dd = 0; dd < 8; dd++) {
        int wd = (lt.tm_wday + dd) % 7;
        int at = a.h * 60 + a.m + dd * 1440;
        if (at <= now) continue;
        if (a.days == 0 || (a.days & (1 << wd))) return at - now;
    }
    return -1;
}

String nextAlarmText()
{
    if (!timeValid()) return alarms.empty() ? String("no alarms") : String("clock not set yet");
    time_t t = time(nullptr);
    struct tm lt;
    localtime_r(&t, &lt);
    int best = -1;
    const Alarm* ba = nullptr;
    for (auto& a : alarms) {
        int m = minutesUntil(a, lt);
        if (m >= 0 && (best < 0 || m < best)) { best = m; ba = &a; }
    }
    if (snoozeUntil > t) return "snoozing until " + hm(localtime(&snoozeUntil)->tm_hour, localtime(&snoozeUntil)->tm_min, use24h());
    if (!ba) return "no alarms on";
    return "alarm " + hm(ba->h, ba->m, use24h()) + " (in " + (best >= 60 ? String(best / 60) + "h " : String("")) + String(best % 60) + "m)";
}

static void ring(const String& label)
{
    ringing = true;
    M5Cardputer.Speaker.setVolume(180);
    uint32_t start = millis();
    int step = 0;
    bool snooze = false;
    while (millis() - start < 10UL * 60 * 1000) {   // give up after 10 minutes
        bool flash = (step / 2) % 2;
        clear();
        canvas.fillSprite(flash ? T.accent : T.bg);
        canvas.setTextDatum(middle_center);
        canvas.setFont(&fonts::Font7);
        canvas.setTextColor(flash ? T.bg : T.fg);
        String t = nowText();
        int sp = t.indexOf(' ');
        canvas.drawString(sp > 0 ? t.substring(0, sp) : t, W / 2, 50);
        canvas.setFont(FONT_UI);
        canvas.drawString(label, W / 2, 92);
        canvas.setFont(&fonts::Font0);
        canvas.drawString("space = snooze 9 min    Enter or ` = stop", W / 2, 120);
        canvas.setTextDatum(top_left);
        push();
        if (step % 4 < 3) M5Cardputer.Speaker.tone(step % 2 ? 1760 : 1320, 140);
        step++;
        uint32_t t0 = millis();
        while (millis() - t0 < 250) {
            M5Cardputer.update();
            if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
                auto& st = M5Cardputer.Keyboard.keysState();
                bool sp2 = st.space;
                for (char c : st.word) if (c == ' ') sp2 = true;
                snooze = sp2;
                goto done;
            }
            delay(10);
        }
    }
done:
    M5Cardputer.Speaker.stop();
    if (snooze) snoozeUntil = time(nullptr) + 9 * 60;
    ringing = false;
    // wait for the key to be let go so it doesn't act on the screen below
    uint32_t t1 = millis();
    while (millis() - t1 < 1500) {
        M5Cardputer.update();
        if (!M5Cardputer.Keyboard.isPressed()) break;
        delay(10);
    }
    clear();
    push();
}

void tick()
{
    if (ringing || !timeValid()) return;
    time_t t = time(nullptr);
    if (snoozeUntil && t >= snoozeUntil) {
        snoozeUntil = 0;
        ring("Snoozed alarm");
        return;
    }
    struct tm lt;
    localtime_r(&t, &lt);
    int minuteId = lt.tm_yday * 1440 + lt.tm_hour * 60 + lt.tm_min;
    if (minuteId == lastFiredMin) return;
    for (auto& a : alarms) {
        if (!a.on || a.h != lt.tm_hour || a.m != lt.tm_min) continue;
        if (a.days && !(a.days & (1 << lt.tm_wday))) continue;
        lastFiredMin = minuteId;
        if (!a.days) { a.on = 0; save(); }
        ring("Alarm " + hm(a.h, a.m, use24h()));
        return;
    }
}

static bool parseTime(const String& s, int& h, int& m)
{
    String t = s;
    t.trim();
    t.toLowerCase();
    bool pm = t.endsWith("pm") || t.endsWith("p"), am = t.endsWith("am") || t.endsWith("a");
    int colon = t.indexOf(':');
    if (colon < 0) colon = t.indexOf('.');
    if (colon > 0) { h = t.substring(0, colon).toInt(); m = t.substring(colon + 1).toInt(); }
    else { int v = t.toInt(); if (v > 99) { h = v / 100; m = v % 100; } else { h = v; m = 0; } }
    if (pm && h < 12) h += 12;
    if (am && h == 12) h = 0;
    return h >= 0 && h < 24 && m >= 0 && m < 60;
}

static void editAlarm(int idx)
{
    Alarm a = idx >= 0 ? alarms[idx] : Alarm();
    if (idx < 0) {
        String v = "7:00 am";
        if (!input("Alarm time (e.g. 6:45 am)", v, false, 10)) return;
        int h, m;
        if (!parseTime(v, h, m)) { toast("Didn't understand that time"); return; }
        a.h = h;
        a.m = m;
        a.days = 0x3E;
        alarms.push_back(a);
        idx = alarms.size() - 1;
        save();
    }
    int sel = 0;
    static const uint8_t REPEATS[] = {0, 0x7F, 0x3E, 0x41};
    while (true) {
        Alarm& x = alarms[idx];
        std::vector<Item> items = {
            {"Time", hm(x.h, x.m, use24h())},
            {"Repeat", daysText(x.days)},
            {x.on ? "On" : "Off", "Enter to switch"},
            {"Delete this alarm", ""},
        };
        sel = list("Alarm", items, sel, "Enter = change    ` = done");
        if (sel < 0) { save(); return; }
        if (sel == 0) {
            String v = hm(x.h, x.m, use24h());
            int h, m;
            if (input("Alarm time", v, false, 10) && parseTime(v, h, m)) { x.h = h; x.m = m; x.on = 1; }
        } else if (sel == 1) {
            int i = 0;
            while (i < 4 && REPEATS[i] != x.days) i++;
            x.days = REPEATS[(i + 1) % 4];
        } else if (sel == 2) {
            x.on = !x.on;
        } else if (sel == 3) {
            alarms.erase(alarms.begin() + idx);
            save();
            return;
        }
        save();
    }
}

static void alarmList()
{
    int sel = 0;
    while (true) {
        std::vector<Item> items;
        for (auto& a : alarms) items.push_back({hm(a.h, a.m, use24h()) + (a.on ? "" : "  (off)"), daysText(a.days)});
        items.push_back({"+ New alarm", "alarms ring while Pocket Reader is open"});
        sel = list("Alarms", items, sel, "Enter = edit    ` = back");
        if (sel < 0) return;
        if (sel == (int)alarms.size()) {
            if (alarms.size() >= 10) { toast("That's plenty of alarms"); continue; }
            editAlarm(-1);
        } else {
            editAlarm(sel);
        }
    }
}

static void setClockByHand()
{
    String v;
    if (!input("Time now (e.g. 9:15 pm)", v, false, 10)) return;
    int h, m;
    if (!parseTime(v, h, m)) { toast("Didn't understand that time"); return; }
    String d;
    if (!input("Date (YYYY-MM-DD)", d, false, 10)) return;
    struct tm lt = {};
    lt.tm_year = d.substring(0, 4).toInt() - 1900;
    lt.tm_mon = d.substring(5, 7).toInt() - 1;
    lt.tm_mday = d.substring(8, 10).toInt();
    lt.tm_hour = h;
    lt.tm_min = m;
    lt.tm_isdst = -1;
    time_t t = mktime(&lt);
    if (t < 1700000000) { toast("Didn't understand that date"); return; }
    struct timeval tv = {t, 0};
    settimeofday(&tv, nullptr);
    toast("Clock set");
}

void screen()
{
    bool dim = false;
    int lastSec = -1;
    while (true) {
        time_t t = time(nullptr);
        struct tm lt;
        localtime_r(&t, &lt);
        if (lt.tm_sec != lastSec) {
            lastSec = lt.tm_sec;
            canvas.fillSprite(TFT_BLACK);
            uint16_t fg = dim ? 0x4208 : T.fg;
            canvas.setTextDatum(middle_center);
            if (timeValid()) {
                bool h24 = use24h();
                char hh[8];
                snprintf(hh, sizeof(hh), h24 ? "%02d:%02d" : "%d:%02d", h24 ? lt.tm_hour : (lt.tm_hour + 11) % 12 + 1, lt.tm_min);
                canvas.setFont(&fonts::Font7);
                canvas.setTextColor(fg);
                canvas.drawString(hh, W / 2 - (h24 ? 0 : 12), 46);
                if (!h24) {
                    canvas.setFont(FONT_UI);
                    canvas.drawString(lt.tm_hour < 12 ? "AM" : "PM", W - 22, 62);
                }
                char date[40];
                strftime(date, sizeof(date), "%A, %B %d", &lt);
                canvas.setFont(&fonts::DejaVu12);
                canvas.setTextColor(dim ? 0x4208 : T.dim);
                canvas.drawString(date, W / 2, 92);
            } else {
                canvas.setFont(&fonts::Font7);
                canvas.setTextColor(fg);
                canvas.drawString("--:--", W / 2, 46);
                canvas.setFont(&fonts::DejaVu9);
                canvas.setTextColor(T.dim);
                canvas.drawString("Waiting for WiFi to set the clock (s = set it)", W / 2, 92);
            }
            canvas.setFont(&fonts::Font0);
            canvas.setTextColor(dim ? 0x4208 : T.accent);
            canvas.drawString(nextAlarmText(), W / 2, 110);
            canvas.setTextColor(dim ? 0x2104 : T.dim);
            canvas.drawString("a=alarms  d=dim  h=12/24h  s=set  `=back", W / 2, 126);
            canvas.setTextDatum(top_left);
            push();
        }
        Key k = getKey();
        if (!k.any) { delay(30); continue; }
        lastSec = -1;
        if (k.esc) break;
        if (k.ch == 'a' || k.enter) alarmList();
        else if (k.ch == 'd') { dim = !dim; setBrightness(dim ? 10 : 120); }
        else if (k.ch == 'h') {
            Preferences p;
            p.begin("pralarm", false);
            p.putBool("24h", !p.getBool("24h", false));
            p.end();
        } else if (k.ch == 's') setClockByHand();
    }
    if (dim) setBrightness(120);
}

}  // namespace clockapp
