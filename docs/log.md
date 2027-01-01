# The log

`sd:/wiiu/twitchu/log.txt` holds the log from the last run, and `log.prev.txt` holds the one before
it. Read through the log before you post it.

Each line starts with the seconds since launch followed by a letter: `I` for a note, `W` for a
warning, or `E` for an error. The first lines record the console's uptime and local time at zero
seconds, along with whether the SD card accepted a write.

## Settings

These settings go in `env.txt` (see [settings](settings.md)).

| Setting | What it does |
|---|---|
| `LOG_LEVEL=info` | Includes notes too. `debug` also turns on the keyboard, memory, image, and GC traces. Defaults to `warning` |
| `LOG_MAX_KB` | Most a run can write (default 1024; `LOG_MAX_KB=0` removes the cap) |
| `KEYBOARD_TRACE=1` | Turns on just this trace, or `KEYBOARD_TRACE=0` turns it off at `debug` |
| `LOG_SD_SPACE=1` | Logs the card's free space after 60 s |
| `WEBKIT_CURL_VERBOSE=1` | Sends the page's requests to the system log |
| `CRASH_CONTEXT=0` | Leaves a crash to the system |
| `HEARTBEAT_MAIN_STALL_MS`, `HEARTBEAT_ENGINE_STALL_MS` | How long a loop stops before the watchdog reports it (default 3 s and 10 s) |
| `HEARTBEAT=0` | Turns off the watchdog |

If you turn on a trace while the level is `warning`, its notes go to the system log instead of
`log.txt`.

Once a run passes the cap, the app writes one line saying so and sends the rest to the system log,
though a crash is always written.

## What to look for

- `env:` lists what `env.txt` set. A long value, or one whose name looks like a key, token, or
  password, shows only as its length.
- `watchdog` means part of the app stopped for a while or got going again, and it lists what the
  app's threads were doing.
- A crash or abort writes its call stack at the end, and the screen tells you where the log is.
- `agent` and `languages` show what the app told Twitch it is.
- `master:` lists the qualities a stream offered and which ones were left out, while
  `clip rendition:` shows a clip's size and whether it was too big.

When the page runs out of memory, the error page comes up and pressing A loads it again.

## Files in the folder

| File | What it is |
|---|---|
| `log.txt`, `log.prev.txt` | The logs |
| `env.txt` | Your settings, if you created it |
| `data/` | Cookies, caches, and about 25 MB of fonts. **Holds the Twitch sign-in, so never share it** |
| `pictures/` | Emote and channel pictures, up to 500 files |
| `emote-recent.txt` | The emotes you picked last |
| `wiimote-calibration.txt` | Your Wii Remote calibration |

At launch, if a file's save was cut off, the app restores it from its `.part` or `.new` copy and
removes that copy only when the real file is there. If an `emotes/` folder is left over from an
older version, the app removes it a few files at a time.
