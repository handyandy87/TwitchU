# Building

You'll need devkitPPC, wut, and what the engine's README lists. From the app's folder, run:

```bash
git submodule update --init
make
```

The first run fetches and builds the engine, which takes a long time, then builds the app.
`TwitchU.wuhb` ends up next to the Makefile.

| Command | What it does |
|---|---|
| `make app` | Builds the app alone, against the engine as it stands |
| `make JSC_DFG=0 JSC_JIT=1` | Builds with the baseline JIT only |
| `make JSC_DFG=0` | Builds with no JIT |
| `make syntax` | Compiles the console sources with devkitPPC without linking (needs the engine's built dependencies) |

## Tests

These run on a Mac, without a toolchain or an engine build.

| Command | What it checks |
|---|---|
| `make chat-test` | Tests the GamePad's chat screen |
| `make emote-test` | Tests the emote grid, its caches, its fetches, and the picture decoders (needs libpng and libjpeg) |
| `make agent-test` | Tests the user agent and languages |
| `make chat-render` | Renders the chat screens to PNGs in `build/chat-render` (needs cairo and libpng) |

## Source

```
src/main.cpp          the main thread: ProcUI, the boot screens and a frame on both screens every vsync
src/EngineThread.cpp  the engine thread: the page, the player, the GamePad and the keyboard
src/GamePadChat.h     the chat screen's states and layout, and what the page sends it
src/ChatScreen.cpp    the chat screen's drawing
src/EmoteImages.cpp   the emote and channel pictures: fetched, decoded and kept on the card
src/AppInfo.h         the version and the description
app.cmake             what the app adds to the web app build
content.cmake         the boot screens, the icon and the packed files
revival-root.crt      the root the app trusts for www.twitch.tv
```

The engine is WebKit with Cairo painting on the CPU, GX2 driving the screens, and the console's
H.264 decoder. The decoder code comes from moonlight-wiiu by GaryOderNichts, a port of Moonlight
Embedded.

## Artwork

`branding/make_branding.py` makes the icon, boot screens, and screensaver from the marks in
`branding/source/`, while `branding/make_chat_logo.py` makes the chat screen's logo. Both need
Pillow.

```bash
python3 branding/make_branding.py
```

| File | What it is |
|---|---|
| `icon.png` | The Wii U Menu icon, 128x128 |
| `boot-tv.png`, `boot-drc.png` | The boot screens, 1280x720 and 854x480 |
| `boot-tv-1080.png` | The TV boot screen at 1920x1080 |
| `chat-logo.png` | The chat screen's logo, 81x92 (`--tile` makes the icon's tile instead) |
| `screensaver.png` | The wordmark the screensaver moves around |

The marks are the pre-2019 Twitch logo with a blue U (#0096C8): `TwitchU_icon_2012.svg` and
`TwitchU_logo_wordmark_only.svg`. They're Twitch's trademarks. `branding/render_source.mjs` renders
them with Playwright's WebKit when `NODE_PATH` is set to a folder containing `playwright`, and
`branding/source/branding-test.py` checks their sizes and colors.

## Boot jingle

`branding/boot.wav` is 4.55 s of 48 kHz 16-bit stereo audio at -13.5 LUFS, cut from a source track
whose mp3 isn't in the repo. To convert it again on a Mac with numpy, run:

```bash
python3 branding/source/convert-boot-jingle.py <source.mp3>
```

`branding/source/boot-alt.wav` is an alternate jingle with my own notes. Copy it over
`branding/boot.wav` and rebuild to use it. `make-boot-jingle.py` in the same folder makes it:

| Option | What it does |
|---|---|
| `--variant` | Picks the jingle: `e` is the one in `boot-alt.wav`, `a` is a five-note chime, `b` is a glitch version, and `c` is a coin-style jump |
| `--chip LEVEL` | Sets the chip layer against the sine for `e` (0 is the plain sine, default 0.25) |
| `--lufs LEVEL` | Sets the loudness (default -17 for `e`) |
| `--out FILE` | Sets where the file is written |

`branding/source/boot-jingle-test.py` checks the format, length, peak, silent ends, and loudness of
`boot.wav`. For the alternate one, pass `--variant e branding/source/boot-alt.wav`.
