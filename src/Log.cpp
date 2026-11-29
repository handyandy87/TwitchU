#include "Log.h"

#include "BiscottiLog.h"

#include <cstdarg>

namespace TwitchTV {

// No fs: in front: wut makes fs: the default device, and WebKit's path handling only takes a path
// as absolute when it starts with a slash.
const char* const kDataDir = "/vol/external01/wiiu/" APP_FOLDER;

void logLine(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Biscotti::Log::vwrite(Biscotti::Log::Level::Info, fmt, args);
    va_end(args);
}

void logWarning(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Biscotti::Log::vwrite(Biscotti::Log::Level::Warning, fmt, args);
    va_end(args);
}

void logError(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Biscotti::Log::vwrite(Biscotti::Log::Level::Error, fmt, args);
    va_end(args);
}

} // namespace TwitchTV
