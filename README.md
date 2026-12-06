# Pocket DJ 808

A self-contained two-deck DJ + 808-style drum machine for the **M5Stack Cardputer**.
Everything runs on the device and plays through its built-in speaker — no PC, no
knobs, no extra hardware. The keyboard is the whole control surface.

- **Two decks (A / B)** stream WAV loops/tracks straight off the SD card, so track
  length is limited by the card, not by RAM. Each deck has play/pause, cue, loop,
  and ±50% pitch/tempo nudging.
- **Crossfader** blends the two decks (keyboard-driven).
- **16-step 808 drum sequencer** layered on top, in its own kit, running in sync.
- All three are mixed live in software and summed to the speaker.

Built on the Cardputer MPC groovebox engine (same SD sample + sequencing core),
extended with the streaming deck mixer.

## Hardware target

- M5Stack Cardputer ADV / `m5stack:esp32:m5stack_cardputer`
- ESP32-S3, 240 MHz, 8 MB flash, no PSRAM
- 240×135 display, keyboard, microSD over SPI (SCK 40, MISO 39, MOSI 14, CS 12)
- Built-in mono I²S speaker (audio out). A Grove I²S DAC can be added later for a
  line/headphone out, but is not required.

## Build

```sh
arduino-cli compile --profile cardputer /path/to/pocket-dj-808
```

Flash with the Cardputer touch-first workflow:

```sh
arduino-cli board list
stty -f /dev/cu.usbmodemXXXX 1200     # (Windows: just re-check the COM port)
arduino-cli board list
arduino-cli upload --profile cardputer -p <port> /path/to/pocket-dj-808
```

## SD card

Copy `sdcard/pocket-dj/` to the root of the microSD card:

```text
/pocket-dj/
  kits/808.json
  samples/808/*.wav          # drum one-shots (mono, 16-bit, 16 kHz)
  decks/loopA.wav            # demo deck loops
  decks/loopB.wav
  projects/demo-groove.json
```

Put your own loops/tracks in `/pocket-dj/decks/` as **mono PCM WAV** (16-bit, and
16 kHz is recommended to keep two decks streaming smoothly). Convert with:

```sh
ffmpeg -i input.mp3 -ac 1 -ar 16000 -sample_fmt s16 /pocket-dj/decks/mytrack.wav
```

Regenerate the demo loops with `python3 tools/generate_demo_loops.py`.

## Controls

```
DECK A : 1 play/pause  2 cue  3 pitch-  4 pitch+  t loop  o next track
DECK B : 7 play/pause  8 cue  9 pitch-  0 pitch+  y loop  p next track
XFADE  : ,  toward A    .  toward B    /  center
DRUMS  : q w e r / a s d f / z x c v   (12 pads)
SEQ    : space play/stop   enter record   tab view (MIX / SEQ / HELP)
         n new pattern     l load demo    backspace clear step (SEQ) / drum panic
TEMPO  : [ bpm-   ] bpm+          VOL : - down   = up
STEP   : (SEQ view) ; / ' select step   , / . select pad   pad key toggles step
EXIT   : Shift+Q returns to Cypher OS
```

### Making a beat

1. Press `tab` to the **SEQ** view.
2. Pick a pad with `,` / `.` and a step with `;` / `'`, then tap the pad's key to
   toggle that step. Or press `enter` to record and play pads live.
3. `space` to run the sequencer.

### DJing

1. `1` / `7` start Decks A and B (the demo loops are beat-matched at 120 BPM).
2. Blend them with `,` / `.`; nudge pitch with `3`/`4` and `9`/`0` to beat-match
   your own tracks.
3. `o` / `p` load the next WAV from `/pocket-dj/decks/` onto a deck.

## Audio channels

| Channel | Use      |
|---------|----------|
| 0       | Deck A   |
| 1       | Deck B   |
| 2–5     | Drum voices (4-voice polyphony) |

Decks stream via M5Unified's double-buffered `playRaw` (the buffer is referenced,
not copied; refilled on the buffer-release callback). Deck pitch is the fed sample
rate; the crossfader and deck gain are the per-channel volume.
