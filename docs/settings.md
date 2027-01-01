# Settings

TwitchU reads `sd:/wiiu/twitchu/env.txt` when it starts, though the file doesn't exist until you
create it. Put one `NAME=value` per line, up to 1023 bytes. The log warns about any name nothing
reads and suggests the nearest valid one.

## Chat screen

| Setting | What it does |
|---|---|
| `TWITCH_GAMEPAD_CHAT=0` | Disables the chat screen on the GamePad. The chat box opens the keyboard over the mirror |
| `TWITCH_CHAT_PAD=0` | Sends the left stick and B to the page instead of the chat screen |
| `TWITCH_CHAT_PIP=0` | Hides the live stream in the corner, showing just the logo |
| `TWITCH_CHAT_CLOCK=0` | Only redraws the uptime when something else redraws |
| `TWITCH_CHAT_NOTICE=0` | Hides why Twitch refused a message, as well as lost and connected notices |
| `TWITCH_EMOTE_IMAGES=0` | Shows emotes as names and doesn't fetch or keep pictures |
| `TWITCH_EMOTE_WARM=0` | Stops fetching a channel's emotes ahead of time (up to 160 pictures and 1 MiB) |
| `TWITCH_EMOTE_FETCHES` | Pictures fetched at once, 1 to 8 (default 6) |

## Video

| Setting | What it does |
|---|---|
| `TWITCH_1080P=0` | Caps the quality menu at 720p |
| `TWITCH_1080P60=1` | Lists 1080p60 streams too, for testing; they skip frames to keep up |
| `TWITCH_CLIP_MAX_HEIGHT` | Tallest clip the player opens (default 720). The page never picks one over 720, and clips with a 720p version fail if this is lower |

Clips over 70 megapixels a second won't play either, whatever that setting says. For comparison, 720p60 is 55 and 1080p60 is 124. Streams share the same limit, and `TWITCH_1080P60=1`
raises theirs to 130.

## Picture and sound

| Setting | What it does |
|---|---|
| `TWITCH_BOOT_SOUND=0` | Disables the boot jingle |
| `TWITCH_UI_SCALE` | Zooms the page, 1.00 to 1.25 (default 1) |
| `UI_SOUNDS=1` | Turns on the Wii U browser's sounds for taps and page keys (off by default) |
| `UI_SOUNDS_VOLUME` | Sets their volume, 0 to 100 |
| `IDLE=0` | Disables the screensaver |
| `IDLE_SCREENSAVER_SECONDS` | Wait before the screensaver starts, 5 to 86400 (default 900) |
| `IDLE_SCREENSAVER_MOVE_SECONDS` | Time between moves, 2 to 3600 (default 30) |

## Wii Remote

| Setting | What it does |
|---|---|
| `WIIMOTE=0` | Ignores Wii Remotes |
| `WIIMOTE_RUMBLE=0` | Disables the buzz |
| `WIIMOTE_CALIBRATION=0` | Ignores the saved calibration and disables the - and + combo |

## GamePad

| Setting | What it does |
|---|---|
| `GAMEPAD_KEYS=0` | Stops buttons from sending keys |
| `GAMEPAD_STICKS=0` | Stops the sticks from scrolling the page |
| `GAMEPAD_STICK_DEADZONE`, `GAMEPAD_STICK_CURVE`, `GAMEPAD_STICK_SCROLL_MAX` | Tune how the sticks scroll |
| `GAMEPAD_DRAG_SCROLL=0` | Treats touches as the page's mouse, so dragging doesn't scroll |
| `GAMEPAD_TAP_SLOP` | Pixels a touch can move before becoming a drag (default 13). Try 20 if stylus taps turn into drags |
| `GAMEPAD_AXIS_LOCK=0` | Lets a drag go any direction instead of locking to its starting axis |
| `GAMEPAD_WHEEL_AT_TOUCH=0` | Scrolls what's at the middle of the page on a drag instead of what's under your finger |
| `GAMEPAD_BUSY_LOOP_MS` | Minimum engine loop interval while touching or gliding (default 16, or `0` for 33 throughout) |
| `GAMEPAD_TIGHT=0` | Reads the GamePad once a frame instead of every 8 ms (`VPAD_TIGHT` is the old name) |
| `GAMEPAD_SETTLE=0` | Keeps the first touch sample even when it's far from the next two |
| `GAMEPAD_FILTER=0` | Disables touch point smoothing |
| `GAMEPAD_FILTER_MINCUTOFF` | Lower values hold a still stylus steadier (default 1.5) |
| `GAMEPAD_FILTER_BETA` | Higher values keep a fast stylus from trailing (default 0.04) |
| `GAMEPAD_MEDIAN=0` | Removes spikes with a gate, `GAMEPAD_GATE_PX` (40), instead of the 3-sample median |
| `GAMEPAD_SAMPLE_MS` | Time between two touch samples in one read (default 5.56) |
| `GAMEPAD_VELOCITY_MS` | How far back the app looks to calculate a lift's speed (default 30) |

`GAMEPAD_SCROLL_INDICATORS` does nothing in TwitchU.

## Network and engine

| Setting | What it does |
|---|---|
| `WEBKIT_HTTP2=0` | Uses HTTP/1.1 only |
| `WEBKIT_TLS_HELLO=off` | Sends the engine's own TLS hello instead of one shaped like Safari's |
| `WEBKIT_LINK_CHECK=0` | Stops reconnecting the console when the network drops |
| `TWITCHU_UA` | Replaces the entire user agent; `TWITCHU_UA=0` sends Safari's without TwitchU on the end |
| `TWITCH_FOREGROUND=off` | Stops telling the page when the HOME Menu opens or closes |
| `TWITCH_KEYBOARD_EARLY=0` | Sets up the keyboard the first time it's needed, which pauses the screens for a few seconds |
| `BISCOTTI_IDLE_SKIP=1` | Lets a still page sleep up to 100 ms between passes (off by default) |
| `STORAGE_BUDGET_MB=0` | Removes the limit on the page's stored data |

Each account profile gets 64 MiB combined for IndexedDB, AppCache, and CacheStorage, checked at
launch, with the oldest sites cleared first. While the app runs, IndexedDB and AppCache each stop at
32 MiB, and localStorage gets 64 MiB per site.

The log's settings are in [the log](log.md).

## Language

The app reads your console's language and region and requests the same one from Twitch. There's no
setting for this.

| Console | Sent |
|---|---|
| US | `en-US, en`, `es-MX, es`, `pt-BR, pt`, or `fr-CA, fr` |
| Japan | `ja-JP, ja` |
| Europe | `en-GB, en`, or plain `fr`, `de`, `es`, `it`, `nl`, `pt`, `ru`, `zh`, or `ko` |
| Anything else | `en-US, en` |

Only tags from that list are sent, because sending a tag Twitch doesn't recognize leaves the titles
on Home's shelves empty.
