# TwitchU

TwitchU brings Twitch to the Wii U. It runs Twitch's own TV app, the one made for smart TVs, and
plays streams with the console's video decoder.

![The home screen, with live channels](docs/screenshots/home.jpg)

![The chat screen on the GamePad, with the keyboard open. I blurred the chat.](docs/screenshots/keyboard.jpg)

## What it does

- Plays live channels, videos, and clips on the TV, showing the same picture on the GamePad.
- Lets you read and send chat with a chat screen and an emote picker on the GamePad.
- Signs in with a code you enter on your phone or computer.
- Works with the GamePad, Wii Remote, Pro Controller, and Classic Controller.

## What you need

- A Wii U running Aroma
- A network connection
- A Twitch account if you want to chat (you don't need one to watch)

## What my server does

TwitchU runs Starshot, Twitch's own TV app. My server hosts a version of it that I changed to work on
the Wii U with Biscotti, the web engine inside TwitchU. Your console downloads the latest version
when you open TwitchU, so if my server is down, the app won't work.

Hosting Starshot is all my server does for TwitchU. Signing in, browsing, chat, and video go straight
to Twitch, and your sign-in cookie is never sent to my server.

Starshot runs while you're signed in, so you're trusting the version I host as well as the app
itself. You can read more in [Using TwitchU](docs/using.md).

## Install

1. Download `TwitchU.wuhb` from this repo's Releases.
2. Copy it to `sd:/wiiu/apps/`.
3. Open TwitchU from the Wii U Menu. The first launch takes longer than later ones.

## Controls

| Button | What it does |
|---|---|
| D-pad, left stick | Move around |
| A or a tap | Select |
| B | Go back |
| + | Play or pause |
| L / R | Rewind or fast-forward |
| Y | Search |
| X | Home |
| HOME | Open the HOME Menu to leave the app |

## If something goes wrong

- **Log.** Your latest log is `sd:/wiiu/twitchu/log.txt`, and `log.prev.txt` is from the run before
  it. Send both, along with what you did and which version you have.
- **Reset.** Close the app and delete `sd:/wiiu/twitchu/data/`. That signs you out.
- **Never share `data/`** or a zip of the whole folder. It holds your Twitch sign-in.

## More

- [Using TwitchU](docs/using.md): chat, the Wii Remote, and the screensaver
- [Settings](docs/settings.md): what you can change in `env.txt`
- [The log](docs/log.md): what's in it and how to log more
- [Building](docs/building.md): building the app, the tests, and the artwork

## Credits

| Project | By | What it's used for |
|---|---|---|
| [webkitty](https://github.com/jacadcaps/webkitty) | jacadcaps | The WebKit port the engine is built from |
| [WebKit](https://github.com/WebKit/WebKit) | The WebKit project | The web engine under webkitty |
| [moonlight-wiiu](https://github.com/GaryOderNichts/moonlight-wiiu) | GaryOderNichts | The H.264 video decoding code |
| [Moonlight Embedded](https://github.com/moonlight-stream/moonlight-embedded) | Iwan Timmer and the Moonlight project | What moonlight-wiiu is a port of |
| [FFmpeg](https://github.com/FFmpeg/FFmpeg) | The FFmpeg project | Decoding the streams' sound |
| [curl](https://github.com/curl/curl) | Daniel Stenberg and contributors | Network requests |
| [OpenSSL](https://github.com/openssl/openssl) | The OpenSSL Project | Secure connections |
| [wut](https://github.com/devkitPro/wut) | devkitPro and the wut authors | The Wii U toolkit the app is built with |
| [CafeGLSL](https://github.com/Exzap/CafeGLSL) | Exzap | Compiling the shaders when the app is built |
| [Aroma](https://github.com/wiiu-env/Aroma) | wiiu-env | The homebrew environment the app runs in |

`NOTICE` has the rest, with versions and licenses.

## Built with AI assistance

The code and docs here were done with AI help. That doesn't mean I did nothing and let it
vibecode the whole thing unchecked. I directed, reviewed and tested everything in here. This
wasn't thrown together without planning, thought or care.

If you'd rather not run software built that way, that's fair. I'd sooner you knew before you
install anything.

## License

GPL-3.0, in `LICENSE`. `NOTICE` lists the third-party components and their licenses. Twitch's name
and logos are Twitch's trademarks.
