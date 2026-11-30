// Pocket Reader - clock and alarms. Alarms ring while the app is running.
#pragma once
#include <Arduino.h>

namespace clockapp {
void begin();
void tick();          // call about once a second (checks alarms)
void screen();        // bedside clock + alarm list
bool timeValid();
String nowText();     // "7:42 AM" or "--:--"
String nextAlarmText();
}
