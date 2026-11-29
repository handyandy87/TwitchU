// The user agent the app's page and its own requests go out with: the engine's macOS Safari one,
// so Twitch and the page pick the code they'd send Safari, then "TwitchU/<version> (Nintendo WiiU)"
// after it. Nothing parses that tail as the platform, so it can't change what Twitch serves.
//
// TWITCHU_UA in env.txt replaces the whole string, and TWITCHU_UA=0 sends the engine's own.

#pragma once

#include "AppInfo.h"

#include <string>

namespace TwitchTV {

// The app's version without its v, for the tail of the agent.
constexpr const char* kTwitchUVersion = App::kAppVersion + 1;

inline std::string twitchUserAgent(const std::string& engine, const char* setting)
{
    if (setting && *setting)
        return std::string(setting) == "0" ? engine : std::string(setting);
    return engine + " TwitchU/" + kTwitchUVersion + " (Nintendo WiiU)";
}

} // namespace TwitchTV
