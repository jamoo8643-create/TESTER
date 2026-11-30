// Pocket Reader - "Get apps": browse an online catalog of Cardputer apps,
// download them onto the SD card and add them to Cypher OS's app list.
#pragma once
#include <Arduino.h>
#include <SD.h>

namespace apps {

void store();       // browse and install
void installed();   // what Cypher OS lists, with remove

// Exposed for host tests: length in bytes of the ESP32 app image that starts
// at `img` (needs at least the header and segment headers), or 0 if invalid.
// `read(off, buf, n)` must return n bytes from offset `off` of the image.
}  // namespace apps
