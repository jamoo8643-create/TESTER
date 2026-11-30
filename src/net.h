// Pocket Reader - WiFi and HTTP(S) helpers.
#pragma once
#include <Arduino.h>
#include <functional>
#include <vector>

namespace net {

bool connected();
// Joins a saved network. If that fails and `interactive`, offers the WiFi menu.
bool ensure(bool interactive = true);
void wifiMenu();
// Background roaming: while offline, scan every minute and join the strongest
// saved network in range (or an open one if open_wifi=yes). Call often.
void tick();
void pauseRoaming(bool p);
String lastError();   // why the last join failed, in plain words   // e.g. while the phone page runs its own hotspot
String ip();
String ssid();

using Headers = std::vector<std::pair<String, String>>;
using Consumer = std::function<bool(const uint8_t*, size_t)>;   // return false to stop

struct Resp {
    int code = 0;
    String type;          // Content-Type
    int32_t length = -1;
    String url;           // final URL after redirects
    String error;
    bool ok() const { return code >= 200 && code < 300; }
};

Resp request(const String& url, const char* method, const String& body, const Headers& headers,
             Consumer onData, uint16_t timeoutMs = 20000);
Resp getString(const String& url, String& out, size_t cap = 96 * 1024, const Headers& headers = {});
// Downloads into a malloc'd buffer (caller frees). Fails above `cap` bytes.
Resp getBuffer(const String& url, uint8_t*& buf, size_t& len, size_t cap);

String errorText(const Resp& r);

}  // namespace net
