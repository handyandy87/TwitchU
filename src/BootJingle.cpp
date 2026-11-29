// The jingle in BootJingle.h.

#include "BootJingle.h"

#include "Log.h"
#include "audio/Output.h"
#include "audio/Voices.h"
#include "audio/Wav.h"

#include <coreinit/cache.h>
#include <coreinit/memorymap.h>
#include <coreinit/time.h>
#include <proc_ui/procui.h>
#include <sndcore2/voice.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace TwitchTV::BootJingle {

namespace {

const char* const kPath = "/vol/content/boot.wav";

// Release callbacks run highest priority first, so on the main core this one gives the voices back
// before the voice allocator's (100) waits for playing sources to stop.
constexpr uint32_t kReleasePriority = 105;

// Each channel's samples start on a 64-byte boundary, the way a voice wants them.
constexpr uint32_t kAlignFrames = 32;

// Longer than this past the file's length and the voices go back even if AX still says they play.
constexpr double kOverrun = 1.0;

std::mutex lock;
std::unique_ptr<Media::Audio::Voices::Source> source;
int16_t* samples = nullptr;
OSTime started = 0;
double length = 0;

double secondsSince(OSTime time)
{
    return static_cast<double>(OSTicksToMicroseconds(OSGetSystemTime() - time)) / 1e6;
}

// Stops and frees the voices, then the samples they played. Called with the lock.
void endLocked(const char* how)
{
    if (!source)
        return;
    source.reset();
    free(samples);
    samples = nullptr;
    logLine("boot: jingle %s at %.2f s", how, secondsSince(started));
}

// On ProcUI's thread for the main core, while the main thread waits in ProcUIProcessMessages.
uint32_t released(void*)
{
    stop("stopped for the release");
    return 0;
}

bool readFile(std::vector<uint8_t>& bytes, std::string& error)
{
    FILE* file = fopen(kPath, "rb");
    if (!file) {
        error = strerror(errno);
        return false;
    }
    long size = fseek(file, 0, SEEK_END) ? -1 : ftell(file);
    if (size > 0) {
        bytes.resize(static_cast<size_t>(size));
        rewind(file);
        if (fread(bytes.data(), 1, bytes.size(), file) != bytes.size())
            size = -1;
    }
    fclose(file);
    if (size <= 0) {
        error = size ? "can't read it" : "empty";
        return false;
    }
    return true;
}

} // namespace

void start()
{
    const char* setting = getenv("TWITCH_BOOT_SOUND");
    if (setting && !strcmp(setting, "0")) {
        logLine("boot: no jingle, TWITCH_BOOT_SOUND=0");
        return;
    }
    std::vector<uint8_t> bytes;
    std::string error;
    Media::Audio::Wav wav;
    if (!readFile(bytes, error) || !Media::Audio::parseWav(bytes.data(), bytes.size(), wav, error)) {
        logLine("boot: no jingle, %s: %s", kPath, error.c_str());
        return;
    }
    // Both channels in one block, left then right, so they sit in the same physical memory.
    uint32_t stride = (wav.frames + kAlignFrames - 1) / kAlignFrames * kAlignFrames;
    size_t size = static_cast<size_t>(stride) * 2 * sizeof(int16_t);
    auto* data = static_cast<int16_t*>(memalign(0x40, size));
    if (!data) {
        logLine("boot: no jingle, no memory for %u bytes of samples", static_cast<unsigned>(size));
        return;
    }
    memset(data, 0, size);
    Media::Audio::splitWav(wav, data, data + stride);
    DCFlushRange(data, size);
    std::vector<uint8_t>().swap(bytes);

    // AX starts here, on the main thread's core, which is core 1 like the engine thread's.
    Media::Audio::Output::start("the boot jingle");
    auto taken = Media::Audio::Voices::shared().take(2, error);
    if (!taken) {
        free(data);
        logLine("boot: no jingle, %s", error.c_str());
        return;
    }
    auto rows = Media::Audio::Layout::standard(2).rows(Media::Audio::Output::tvMode(), false);
    for (unsigned channel = 0; channel < 2; ++channel) {
        AXVoice* voice = taken->voice(channel);
        AXVoiceBegin(voice);
        Media::Audio::Output::once(voice, data + channel * stride, wav.frames, wav.rate, rows[channel]);
        AXVoiceEnd(voice);
    }
    // ProcUI can't give a callback back, so it stays for the process and finds nothing to stop
    // once the jingle is over.
    ProcUIRegisterCallback(PROCUI_CALLBACK_RELEASE, released, nullptr, kReleasePriority);
    {
        std::lock_guard<std::mutex> locker(lock);
        source = std::move(taken);
        samples = data;
        length = wav.seconds();
        started = OSGetSystemTime();
        source->play();
    }
    logLine("boot: jingle %.2f s from %s", wav.seconds(), kPath);
    logLine("boot: jingle at %u Hz, samples at physical 0x%08x to 0x%08x", static_cast<unsigned>(wav.rate),
        static_cast<unsigned>(OSEffectiveToPhysical(reinterpret_cast<uint32_t>(data))),
        static_cast<unsigned>(OSEffectiveToPhysical(reinterpret_cast<uint32_t>(data) + size - 1)));
}

void poll()
{
    std::lock_guard<std::mutex> locker(lock);
    if (!source)
        return;
    // A voice that isn't looping stops by itself after its last sample.
    bool running = false;
    for (size_t index = 0; index < source->count(); ++index)
        running = running || AXIsVoiceRunning(source->voice(index));
    if (running && secondsSince(started) < length + kOverrun)
        return;
    endLocked(running ? "still playing past its end, stopped" : "played to its end");
}

void stop(const char* why)
{
    std::lock_guard<std::mutex> locker(lock);
    endLocked(why);
}

} // namespace TwitchTV::BootJingle
