// The app's log, in the data folder and the system log.

#pragma once

namespace TwitchTV {

// The folder on the SD card with the log and what the engine keeps between runs.
extern const char* const kDataDir;

// A line to log.txt, stamped, and the system log. Callable from any thread.
void logLine(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
// The same with a W or an E in front of the line.
void logWarning(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void logError(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

} // namespace TwitchTV
