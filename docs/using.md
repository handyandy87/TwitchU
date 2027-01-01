# Using TwitchU

## Buttons

| Button | What it does |
|---|---|
| D-pad, left stick | Move around |
| A | Select |
| B | Go back one level |
| + | Play or pause a video |
| L / R | Rewind or fast-forward a video |
| ZL / ZR | Page up or page down |
| Y | Search |
| X | Home |
| Right stick | Scroll the page, or the emote grid while it's open |
| HOME | Open the HOME Menu, where you can leave the app |

On the GamePad, a tap presses whatever is under your finger and a drag scrolls. The Pro Controller
and the Classic Controller work like the GamePad's buttons, except that the right stick's up and
down are L and R.

## Chat

Sign in, open a live channel, and pick the "Start chatting!" box under the TV's chat. The GamePad
switches to the channel's chat while the TV keeps the stream and its own chat. If you have no
GamePad, that box brings up the keyboard instead.

- The top shows the channel's picture, name, game, and viewer count, while the stream itself plays
  small in the corner. Tap the picture to open the channel.
- Tap **Send a message** to open the Wii U keyboard. Press Send or Enter to send, and B to delete a
  letter.
- The keyboard's back arrow closes it while keeping what you typed, until you leave the channel or
  the page reloads.
- The smiley, or -, opens the emote grid, which has Recent, Channel, and Global tabs. Tap an emote
  to add it, and pick ABC to go back to the keyboard. Recent holds the last 24 emotes you picked.
- Use the left stick to scroll chat. Press B or select **Back to stream** to return to the stream.
- When Twitch refuses a message, the reason appears above the Send bar. Tap it to clear it.

If chat doesn't respond to the login, the app tries again after about 3 seconds.

## Wii Remote

Point a Wii Remote at the TV and a hand shows where you're aiming. The remote buzzes softly over
things you can press, except while a video is on screen.

| Do this | What happens |
|---|---|
| A | Presses whatever is under the hand |
| Hold A and move | Scrolls |
| B | Goes back |
| D-pad | Moves focus and hides the hand until you point again |
| Hold 1 and 2 for half a second | Turns tilt scrolling on or off |
| Hold - and + for 3 seconds | Lines up the pointer with your TV |

To line up the pointer, point at the middle of the cross in each corner and press A, or press B to
cancel. A green frame means it worked, and a red one means two points were too close together or
crossed. Your calibration is saved in `sd:/wiiu/twitchu/wiimote-calibration.txt`.

## Video quality

Auto stays at 720p or lower unless the channel has nothing that low. From the quality menu, you can
pick up to 1080p30. 1080p60 isn't listed because the console can't decode it fast enough.

## Screensaver

After 15 minutes with no input and nothing playing, both screens go black with the Twitch wordmark
moving around. Any button, touch, or movement wakes them up, and that input does nothing else.

## When the network drops

A video rides out a short drop as long as it has a few seconds buffered. If the app itself fails to
load, an error page appears, and you can press A to try again once your network is back.

## Staying signed in

Your sign-in is kept in `sd:/wiiu/twitchu/data/`. You stay signed in between launches.

## Where Starshot comes from

Starshot is Twitch's code, so it isn't in this repo. My server hosts a version I changed to work on
the Wii U with Biscotti. It serves it as www.twitch.tv using a certificate from my own root,
`revival-root.crt`, which the app adds to its trusted certificates.

Your console gets Starshot's files from my server, and that's the only name that goes there. Like any
web server, mine sees your IP address and which files the app asks for. Signing in, browsing, chat,
and video go straight to Twitch.

The cookie that keeps you signed in covers all of twitch.tv, so the app leaves it off every request
to my server. Starshot runs inside the app and can read that cookie, the way any site's own page
can. That's why using TwitchU signed in means trusting the version I host.
