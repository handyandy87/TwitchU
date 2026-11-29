// The boot jingle, /vol/content/boot.wav, played once from the start with the boot screens on two
// voices from the engine's audio layer. It plays to its end whether the page is up by then or not,
// and AX adds it to whatever else plays. A release stops it for good. env.txt: TWITCH_BOOT_SOUND=0
// leaves it out.

#pragma once

namespace TwitchTV::BootJingle {

// Reads the file and starts it, from the main thread before the engine thread starts. The file is
// read here and nowhere else. Logs what it did, and a missing or unusable file only gets a line.
void start();
// Gives the voices and the samples back once both voices have played to the end. From the main
// thread, every frame.
void poll();
// Stops it now if it's still playing and gives everything back, with why in the log line.
void stop(const char* why);

} // namespace TwitchTV::BootJingle
