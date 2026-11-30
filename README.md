# Pocket Reader (Cardputer ADV)

A reading-only "mini phone" app for the M5Stack Cardputer ADV, launched from Cypher OS.

- **Library**: about 50 public-domain classics and short reads (Project Gutenberg), plus anything you add.
- **Two reading modes**: page mode, and focus mode (one word at a time, a red focus letter, adjustable words per minute, smart pauses at punctuation).
- **Daily goal, streak and stats**, **highlights** (press `m`), chapter list (`c`), go to % (`g`).
- **Wikipedia** with photos (lead image and gallery). Articles you open are saved to the library for offline reading.
- **Web search** (DuckDuckGo, or Brave with a key); results open as clean text and are saved too.
- **Ask AI** over WiFi: Ollama on your PC or Claude with an API key (see `/reader/config.txt`).
- **Phone transfer**: open the page the Cardputer shows (QR code) and send EPUB, PDF, TXT, web links or pasted text. EPUB/PDF are converted on the phone.
- **WiFi roaming**: save several networks; while offline it scans every minute and joins the strongest one.

## Install

1. Copy `PocketReader.bin` to `/cypher-puter/apps/` on the SD card and add the catalog entry to `apps.json`.
2. Copy the `sd/reader` folder to the root of the SD card (keep your own `config.txt` if you already have one).
3. Launch it from Cypher OS. `Fn` + `` ` `` returns to Cypher OS from anywhere.

## Build

GitHub Actions builds the firmware and the book library on every push to `pocket-reader` and publishes them to the `pocket-reader-bin` branch.
Local: `pio run -e cardputer`, then `python tools/make_books.py sd`.
