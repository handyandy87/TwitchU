# TwitchU

TwitchU for the Wii U. It runs Twitch's own TV app, the one smart TVs and the Switch ran, and plays
streams with the console's own H.264 decoder. The GamePad shows what the TV shows.

It runs on the engine in `webkit/`: WebKit by way of webkitty, JavaScriptCore with the asm LLInt and the baseline and DFG JITs, Cairo
painting on the CPU, and the GX2 screen, the system keyboard and the video player from its
`present/` and `media/`. This area holds the app. It sits outside the `wiiu/` project rules for
now, since it builds against the engine next to it, and has no export path yet.

## What it does

- Twitch's TV app on the TV, and the same picture on the GamePad.
- The Wii U keyboard on the GamePad for the search box, or wherever else there's something to type.
- Live channels and videos through the console's decoder, under the app's own controls.
- The Twitch boot screens while it starts, and a page that says so when Twitch can't be reached, with a Try again button (or A).
- Signing in with a device code, and reading and sending chat. If chat doesn't answer the login, the app tries again about 3 seconds later.
- The first picture on both screens is the app's boot picture, drawn as soon as the screen starts and kept under the loading page until it has something to show.
- A chat screen of its own on the GamePad. Signed in, pressing the "Start chatting!" box under the
  TV's chat (a tap, A, or the Wii Remote) turns the GamePad into the channel's chat instead of
  bringing up the full-screen keyboard: the channel's picture, name, game and viewer count, Back to
  stream at the left, the live stream itself small in the top right corner (a tap on the channel's picture opens the channel) (the TwitchU logo there while no video is playing), and a Send a message bar. While the GamePad has the chat screen up, the box on the TV has no caret and no focus ring. While those keys are up, it reads "Chatting using GamePad", and goes back to "Start chatting!" when they're gone; the Wii Remote and the TV pointer keep the box as it was. A tap on the bar brings the Wii U keys up under a compose box,
  and Send (or Enter) sends. The keys' back arrow and HOME close the keys and keep what's typed,
  until you leave the channel or the page loads again. B on the keys deletes a letter. The smiley button (or -) swaps
  the compose box for an emote grid with Recent, Channel and Global tabs: tap an emote to add it to
  the message, ABC to go back, and the right stick or a drag scrolls it. The app keeps the last 24
  you picked and the emote and channel pictures it's shown in its folder on the SD card. The compose screen and the emote grid show the logo too, in whatever room their text leaves. The TV keeps the stream and its chat. With no GamePad the box works as it always did.

Not yet: staying signed in between starts hasn't been checked on the console.

| Button | What it does |
|---|---|
| D-pad, left stick | Moves around |
| A | Selects |
| B | Goes back one level. HOME leaves the app |
| + | Plays or pauses a video |
| L / R | Rewinds / fast-forwards a video |
| ZL / ZR | Page up / page down |
| Y | Search |
| X | Home |
| Right stick | Scrolls the page, or the emote grid while it's up |

Touching the GamePad's screen taps what's under your finger.

When the network drops, the error page says "No network connection." and the console starts
connecting again, and a video waits out a short drop when it has a few seconds buffered. Press A
on the error page once the network is back.

## Where the app comes from

Twitch's TV app is Twitch's code, so it isn't here. My server serves it as www.twitch.tv, with a
certificate from a root of my own, `revival-root.crt`, which the app trusts. That root can only
vouch for www.twitch.tv, not for any other site. Only that name goes to my server. Everything the
app asks of Twitch, from the channels to the video, goes straight to Twitch.

## Screensaver

After 15 minutes with no input, both screens go black with the Twitch wordmark on them, moving to a new place about every 30 seconds with a short fade. Any button, touch, stick, GamePad motion or Wii Remote press or move wakes it, and the press or touch that woke it goes no further. A video that plays holds it off. One that is paused, stopped, ended, failed or stuck with no progress for 30 s doesn't. The screens dim and power down on the system's own timers. `IDLE=0` in `env.txt` turns it off, `IDLE_SCREENSAVER_SECONDS` sets the wait (5 to 86400) and `IDLE_SCREENSAVER_MOVE_SECONDS` the time between moves.

## Wii Remote and Pro Controller

Point a Wii Remote at the TV and a hand shows where it points, with its shadow on the GamePad. A
clicks what's under the hand, and holding A while you move the remote scrolls. Holding 1 and 2
together for half a second turns tilt scrolling on: tip the remote to scroll, and hold 1 and 2 again
for off. The remote buzzes softly when the hand goes over something you can press, but not while a
video is up.

Press the D-pad and the hand goes away and the D-pad moves the focus, the same as the GamePad's.
Point again to get the hand back. B goes back. The Pro Controller and the Classic Controller work
like the GamePad's buttons.

To line the pointer up with your TV, hold - and + together on a Wii Remote for 3 seconds. A cross
shows near each corner of the picture in turn: point at its middle and press A. B cancels. A green
frame means it took, a red one that two points were too close. It's saved as
`wiimote-calibration.txt` in the app's folder on the SD and used from then on.

In `env.txt`, `WIIMOTE=0` leaves the remotes alone, `WIIMOTE_CALIBRATION=0` ignores the saved
calibration and turns the combo off, and `WIIMOTE_RUMBLE=0` stops the buzz. The remote's speaker
stays off.

## Building and installing

In this folder:

    make

That fetches and builds the engine the first time, with JavaScript's JIT in, then the app, and
leaves `TwitchU.wuhb` next to the Makefile. `make app` builds only the app, against the engine as
it stands. `make JSC_DFG=0` builds with no JIT. Copy `TwitchU.wuhb` to `sd:/wiiu/apps/`, and it
shows up on the menu as TwitchU.

TwitchU keeps its log, cookies and caches in `sd:/wiiu/twitchu/`. Each account profile has a 64 MiB
combined launch budget for IndexedDB, AppCache and CacheStorage. The engine removes oldest origin
groups whole when over budget and purges cache trash before opening stores. Runtime defaults are
32 MiB of IndexedDB estimates shared by all profile origins, also capped per origin, and 32 MiB
global for AppCache. `STORAGE_BUDGET_MB=0`
disables eviction and runtime quotas; runtime writes can exceed the combined launch budget.
localStorage stays at 64 MiB per site. An `env.txt` there, one
name=value to a line, sets environment variables for the engine (log.txt shows each one, and a
value under a name with KEY, TOKEN, SECRET, PASS, COOKIE, AUTH, CRED, SESSION or SIGN in it, or
longer than 32 characters, shows as its length): `WEBKIT_CURL_VERBOSE=1` sends
curl's account of each request to the system log. The engine speaks HTTP/2 and sends a TLS hello
shaped like Safari's. `WEBKIT_HTTP2=0` keeps it on HTTP/1.1, and `WEBKIT_TLS_HELLO=off` sends
its own hello. `WEBKIT_LINK_CHECK=0` stops the engine reconnecting when a load or a video finds
the network gone. `TWITCH_BOOT_SOUND=0`
starts the app without its boot jingle. `TWITCH_KEYBOARD_EARLY=0` sets up the system keyboard the first time it's needed instead of behind the boot screens, which stops both screens for a few seconds then. `TWITCH_GAMEPAD_CHAT=0` turns the GamePad's chat screen off, and the chat box reads "Start chatting!" and opens the keyboard over the mirror as before. `TWITCH_CHAT_CLOCK=0` stops the stream's uptime on the chat screen from redrawing each second, so on a quiet chat it only moves when something else changes. `TWITCH_CHAT_NOTICE=0` keeps the reason Twitch gave for a refused chat message (slow mode, followers only, banned words) off the chat screen, where it shows above the Send bar until it's tapped, typed over, a message goes, another channel comes or the chat screen goes. The chat connection's notices show there too: the lost one stays while you type and the connected one goes after five seconds. `TWITCH_CHAT_PAD=0` leaves the chat screen touch only; by default the left stick scrolls the chat and B goes back to the stream, closes the emote grid or takes the empty compose keys down. `TWITCH_CHAT_PIP=0` keeps the live stream off the chat screen and leaves a dark box with the logo in its place. `TWITCH_EMOTE_IMAGES=0` keeps emotes on the chat screen and in the emote grid as their names and the channel's picture a plain circle, with no pictures fetched or kept on the SD card. The emote pictures come six at a time over shared connections, the tiles on the grid first and a tile scrolled away before it starts is dropped. When a channel's emote list arrives, the card is filled ahead of time with that channel's emotes and the ones picked lately, up to 160 pictures and 1 MiB, two at a time behind everything else. `TWITCH_EMOTE_WARM=0` turns that off, and `TWITCH_EMOTE_FETCHES` (1 to 8, default 6) sets how many pictures are fetched at once. `TWITCH_FOREGROUND=off` stops the HOME menu from marking the page hidden, so the stream keeps playing under the menu. `BISCOTTI_IDLE_SKIP=1` lets a still page with nothing going on skip the paint and sleep up to 100 ms between passes; any GamePad press or touch ends the sleep within 8 ms. It's off by default. The Wii U browser's sounds for taps and page keys are off, and there is no Sounds switch since the app has no settings screen, and the keyboard's key taps aren't affected; `UI_SOUNDS=1` turns them on (the boot jingle isn't one of them), and `UI_SOUNDS_VOLUME` sets them from 0 to 100. `TWITCH_UI_SCALE` (1.00 to 1.25, default 1) zooms Starshot's page that much after each load, for the GamePad's small screen. `TWITCH_CLIP_MAX_HEIGHT` is the tallest clip file the
player opens, 720 unless set, and `0` takes any. A clip over it, or over 70 megapixels a second (1080p60
is 124, 720p60 is 55), fails to open and the log says which one, in a `clip rendition:` line.
A stream's quality menu goes up to 1080p, so 1080p30 can be picked; `TWITCH_1080P=0` stops the menu at 720p.
1080p60 is left out of the menu, since the console's decoder takes about 21 ms a picture at 1080p60
with B-frames and can't keep up. The player's pixel rate limit stays at 70 megapixels a second, which
keeps 1080p30 (62) and 720p60 (55) and drops 1080p60 (124). `TWITCH_1080P60=1` raises the limit to 130
so 1080p60 is listed too, for testing; it plays by leaving pictures out to catch up. Auto stays at
720p either way and never moves to 1080p by itself, and a pick from the menu holds. A channel with
nothing at or under 720p, a source-only 1080p60 one, plays its lowest rate since there's nothing else,
and the start line in the log says so. The log's `master:` line shows what was listed and what wasn't.

The app's user agent is macOS Safari's with `TwitchU/0.1.0 (Nintendo WiiU)` after it, and the log's
`agent` line shows it. `TWITCHU_UA` replaces the whole string, and `TWITCHU_UA=0` sends Safari's on
its own.

Requests ask for the console's language in `Accept-Language`, and the page's `navigator.language`
is the same. The app reads the console's language and region and looks them up in a fixed list: on
a US console English is `en-US, en`, Spanish `es-MX, es`, Portuguese `pt-BR, pt` and French
`fr-CA, fr`; on a Japanese console Japanese is `ja-JP, ja`; on a European console English is
`en-GB, en` and French, German, Spanish, Italian, Dutch, Portuguese, Russian, Chinese and Korean go
as the plain language (`fr`, `de`, `es`, `it`, `nl`, `pt`, `ru`, `zh`, `ko`). Anything else, or
settings that can't be read, gets `en-US, en`. Only tags from that list are ever sent, since one
tag Twitch doesn't know anywhere in the header gives Home's shelves empty titles. The log's
`languages` line shows the tags and what the console said.

The GamePad is read on a thread of its own every 8 ms in VPAD's tight mode, which keeps quick
presses and every touch sample, and touch points go through a filter that takes out the stylus's
shake. `GAMEPAD_TIGHT=0` reads it once a frame instead (`VPAD_TIGHT` is the old name and still
works), `GAMEPAD_SETTLE=0` keeps the first touch sample after the stylus lands even when it's far
off the next two, `GAMEPAD_FILTER=0` leaves touch points unfiltered, `GAMEPAD_MEDIAN=0` takes out spikes with a gate
(`GAMEPAD_GATE_PX`, 40) instead of the 3-sample median, `GAMEPAD_FILTER_MINCUTOFF`
(1.5 Hz) lower holds a still stylus steadier, `GAMEPAD_FILTER_BETA` (0.04) higher keeps a fast one
from trailing, `GAMEPAD_SAMPLE_MS` (5.56) is the time between two touch samples of one read, and
`GAMEPAD_VELOCITY_MS` (30) is how far back a lift's speed is worked out over.
`GAMEPAD_STICKS=0` turns the sticks off and `GAMEPAD_KEYS=0` the buttons' keys, and
`GAMEPAD_STICK_DEADZONE`, `GAMEPAD_STICK_CURVE` and `GAMEPAD_STICK_SCROLL_MAX` tune the stick scroll.
A drag scrolls the page and a tap clicks it, with the stock browser's 13 px before a touch drags
(`GAMEPAD_TAP_SLOP`, 20 for a stylus tap that keeps turning into a drag),
and a touch on the video is the page's mouse as before. `GAMEPAD_DRAG_SCROLL=0` hands every touch to
the page as the mouse instead, `GAMEPAD_AXIS_LOCK=0` lets a drag go any way rather than staying on
the axis it started along, `GAMEPAD_WHEEL_AT_TOUCH=0` scrolls the page itself rather than whatever
scrolls under the finger, `GAMEPAD_BUSY_LOOP_MS` (16) is the engine loop's floor while a finger is
down or a glide runs, 0 for 33 throughout, and `GAMEPAD_SCROLL_INDICATORS` does nothing here.

## The log

The default is warnings and errors (`LOG_LEVEL=warning`), with 1024 KiB per run for ordinary lines
(`LOG_MAX_KB=1024`). `LOG_LEVEL=info` or `debug` in `env.txt` raises the level; `LOG_MAX_KB=0`
removes the byte cap. At the cap one notice is saved and further ordinary lines go to the system
log only. Crash and abort traces still append to `log.txt`, even past the cap.

Keyboard, memory, memory breakdown, image and GC traces default off. `LOG_LEVEL=debug` turns
their defaults on; individual switches take precedence, including `KEYBOARD_TRACE=0` at debug
and `KEYBOARD_TRACE=1` at warning (its info lines stay out of `log.txt`).

Emote and channel pictures go in `pictures/`, one file each with a short name, written in place. A
picture file that was cut short reads as missing and gets fetched again. The older `emotes/` folder
is removed a few files at a time, starting 30 s after launch. At launch, in the app folder,
`emote-recent.txt.part`, `wiimote-calibration.txt.new` and `compat.log.new` are recovered: a lone replacement is
promoted, or kept if promotion fails. Cleanup only removes a replacement whose canonical file
exists. Replacement-only bytes are retained for their owner's content validation, including
garbage. Other files stay. One line counts removals,
at warning when nonzero so repeated interrupted writes appear in tester logs, otherwise at info.
The picture cache still holds at most 500 files.

`sd:/wiiu/twitchu/log.txt` has a stamp and a level letter in front of every line, like `[12.345] I
load: ...`. The number is seconds and milliseconds since the app started, and the letter is I for a
note, W for a warning and E for an error. The first lines say what the console's uptime and local time
were at zero, so a line can be matched to the system log, and whether the card took a write.
`LOG_SD_SPACE=1` adds the free space after 60 s. Writes to the card that fail are counted with the
error number, and a save that fails is tried once more. The run before this one is kept as
`log.prev.txt`. If the app aborts or
crashes, the call stack goes at the end of `log.txt`, and the screen says the app crashed and where
the log is (`CRASH_CONTEXT=0` leaves a crash to the system). If the main loop stops for 3 s or the
engine's for 10 s, a `watchdog` record with every thread's state goes in `log.txt` within the byte cap
(`HEARTBEAT_MAIN_STALL_MS` and `HEARTBEAT_ENGINE_STALL_MS` change those, `HEARTBEAT=0` turns it off).
If the page runs out of memory, the error page comes up, and A loads the page again. The `env.txt`
lines are logged one by one at warning with the default level, then
`env: N lines, M unknown, K equal to the default`. Secrets stay redacted. A name nothing reads shows
up as a warning with the nearest name that is read, so a typo is easy to see. A line over
1023 bytes is skipped.

## If something is wrong

TwitchU needs Aroma, the app copied to `sd:/wiiu/apps/`, and a network connection. The first start writes
about 25 MB of fonts into `sd:/wiiu/twitchu/data/`, so it takes longer than the ones after it.

- **Reset.** Close the app, then delete `sd:/wiiu/twitchu/data/`. It holds caches, cookies and fonts, and
  the app makes it again on the next start. Deleting `data/` signs you out of Twitch and clears the caches.
- **What to send.** `sd:/wiiu/twitchu/log.txt` from the run that went wrong, `log.prev.txt` next to it
  if you started the app again since (it keeps only the run before the current one), and `env.txt`
  if you made one. Say what you did before it went wrong and which build you have. Read
  through `log.txt` before you post it.
- **Never share.**
  - `data/`: it holds cookies, which include the Twitch sign-in.
  - The whole folder, zipped. Send the two logs and `env.txt` instead.

## branding

`branding/` holds the Home Menu icon, the boot screens and the boot jingle, and `make_branding.py`
builds the pictures from the marks in `branding/source/`:

    cd wiiu/TwitchU/branding && python3 make_branding.py

- `icon.png`, 128x128, the Twitch glitch mark in white on Twitch purple.
- `boot-tv.png` (1280x720) and `boot-drc.png` (854x480), the wordmark in white on the same purple.
  The system shows them while the app launches, and the app keeps them up until the page is.
- `boot-tv-1080.png` (1920x1080), the same screen for a full-resolution draw.
- `chat-logo.png`, 81x92, the glitch mark in its own purple with the blue U and clear insides, which the GamePad's chat screen draws where there's no video. `make_chat_logo.py` makes it; `--tile` makes the white-on-purple tile of the icon instead, 92x92.

`boot.wav` is the jingle the app plays once while the boot screens are up: 4.55 s, 48 kHz, 16-bit
stereo. It's a source track,
resampled, cut to length and faded out, at the track's own level (-13.5 LUFS, peak -4 dBFS). The
music is quick rising notes in the first 1.7 s, then a long echo. `TWITCH_BOOT_SOUND=0` in env.txt
leaves it out. The source mp3 isn't in the repository. To redo the conversion from the mp3
(it needs macOS for afconvert, and numpy):

    python3 wiiu/TwitchU/branding/source/convert-boot-jingle.py <source.mp3>

`source/boot-alt.wav` is an alternate in the same spirit, with my own notes: three quick rising runs
in G minor, E-flat seven and F major on a soft near-sine voice, 110 ms a note (136 BPM sixteenths),
then a climb to a high G5 into a long ping-pong echo. A chip layer sits on the sine: a 12.5% or 25%
pulse doubling every note at 0.25 of the sine's level, a 4-bit triangle bass under each run, a G5/D6
flip before the G5 and as a trill while it rings, a short noise tick on each run's first note, all at
a 24 kHz sample hold and 8 bits. It sits at -17 LUFS, 3.5 LU under the track. The echo and the tail stay pure sine. To use it, copy it over `branding/boot.wav` and rebuild. It's made by
`source/make-boot-jingle.py` from nothing (numpy, and the same numpy gives the same bytes):

    python3 wiiu/TwitchU/branding/source/make-boot-jingle.py

`--variant` picks another piece there: `a` is a quick five-note boot chime with a noise tick, `b`
is a glitch version with a pitch dive, a bit crush and a stutter, and `c` is a coin-style jump of
an octave. `--chip LEVEL` sets the chip layer against the sine for `e` (0 is the plain sine, default 0.25).
`--lufs LEVEL` sets the integrated loudness (default -17 for `e`).
`--out FILE` writes somewhere other than `source/boot-alt.wav`.
`source/boot-jingle-test.py` checks `boot.wav`: the format, the length, a peak at or under
-3 dBFS, no clipping, silent ends, the mono sum and a loudness within 1 LU of -13.5 (-17 for `e`). For `e` it
also needs the energy above 2 kHz to be well over a plain sine's. It needs no
mp3. `--variant e` checks `boot-alt.wav` the same way, and `--variant a` a quick piece.

The marks in `source/` are the pre-2019 Twitch logo and glitch with a blue U (#0096C8), public domain
as logos and Twitch trademarks: `TwitchU_icon_2012.svg` and `TwitchU_logo_wordmark_only.svg`.
`render_source.mjs` renders each at 960 and 1920 px wide with Playwright's WebKit (`NODE_PATH` set to a
folder that has `playwright`), whole and as two layers, `-purple` and `-blue`. `make_branding.py`
turns the purple layer white, keeps the U as it is, and writes `icon.png`, the boot screens and
`screensaver.png`. It needs Pillow. `source/branding-test.py` checks the pictures' sizes and colors
(needs Pillow).

## Built with AI assistance

The code and docs here were done with AI help. That doesn't mean I did nothing and let it
vibecode the whole thing unchecked. I directed, reviewed and tested everything in here. This
wasn't thrown together without planning, thought or care.

If you'd rather not run software built that way, that's fair. I'd sooner you knew before you
install anything.

## License

The video player takes moonlight-wiiu's decoder code, by GaryOderNichts, a port of Moonlight
Embedded, both under GPL-3.0. So the app is GPL-3.0 too. The full text is in `LICENSE`, and `NOTICE`
lists the third-party components, FFmpeg among them, with their licenses and where their source is.

## What is here

```
src/main.cpp          the main thread: ProcUI, the boot screens and a frame on both screens every vsync
src/EngineThread.cpp  the engine thread: the page, the player, the GamePad and the keyboard
src/Log.cpp           the log, in sd:/wiiu/twitchu/log.txt and the system log
src/GamePadChat.h     the GamePad's chat screen: its states, where things go, the channel the page sends
src/ChatScreen.cpp    the chat screen's drawing
src/ChatPip.h         when the chat screen shows the live stream in its corner
src/ChatLog.h         the chat lines it shows
test/                 make chat-test (the chat screen's states) and make chat-render (its pictures, on the Mac)
branding/             the menu icon and the boot screens, and what makes them
revival-root.crt      the root the app trusts for www.twitch.tv
src/AppInfo.h         the app's version and description
app.cmake             what the app adds to the engine's web app build: the jingle, the olv import, code area budgets
content.cmake         the boot screens, the icon and the files packed next to the page
Makefile              the engine, then the app, plus the Mac tests
```
