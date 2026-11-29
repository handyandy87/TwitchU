// The console's language and region, read from its own settings.

#pragma once

#include <string>

namespace TwitchTV {

struct ConsoleLanguage {
    // Two letters, lowercase, by the console's numbering. Empty when it can't be read.
    std::string language;
    // US, EU or JP. Empty when it can't be read.
    std::string region;
};

// Asks the system config and MCP, so it needs nothing set up beyond coreinit. Callable from any
// thread.
ConsoleLanguage readConsoleLanguage();

} // namespace TwitchTV
