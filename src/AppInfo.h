// The app's version and its one-line description. The version is what a release is tagged with,
// TwitchU-vX.Y.Z, and each macro appears once in src.

#pragma once

#define WEBAPP_VERSION(text) inline constexpr const char* kAppVersion = text
#define WEBAPP_DESCRIPTION(text) inline constexpr const char* kAppDescription = text

namespace App {

WEBAPP_VERSION("v0.2.2");
WEBAPP_DESCRIPTION("Twitch's TV app for the Wii U");

} // namespace App
