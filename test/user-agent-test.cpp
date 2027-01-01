// twitchUserAgent's default and its env overrides.
//
//   make agent-test

#include "UserAgent.h"

#include <cstdio>
#include <string>

using namespace TwitchTV;

static int failures = 0;

static void check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok)
        ++failures;
}

// What UserAgentWiiU.cpp gives an app that sets no agent.
static const char* const kEngine = "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 "
                                   "(KHTML, like Gecko) Version/26.6.1 Safari/605.1.15";

int main()
{
    std::string agent = twitchUserAgent(kEngine, nullptr);
    check(agent == std::string(kEngine) + " TwitchU/" + (App::kAppVersion + 1) + " (Nintendo WiiU)", "unset gives the engine's agent plus TwitchU");
    check(twitchUserAgent(kEngine, "") == agent, "an empty TWITCHU_UA is the same as unset");
    check(agent.compare(0, 13, "Mozilla/5.0 (") == 0 && agent.find("(Macintosh; Intel Mac OS X 10_15_7)") == 12,
          "the platform is still Safari's");
    check(agent.find("WiiU;") == std::string::npos, "no semicolon WiiU anywhere");
    check(twitchUserAgent(kEngine, "0") == kEngine, "TWITCHU_UA=0 sends the engine's own");
    check(twitchUserAgent(kEngine, "Custom/2") == "Custom/2", "TWITCHU_UA replaces the whole string");

    printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
