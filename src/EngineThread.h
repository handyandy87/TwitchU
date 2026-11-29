// The engine thread: Twitch's TV app in a Tab, the player under its video box, the GamePad and the
// keyboard. It runs on core 1 with JavaScriptCore's own threads, since the collector stops the
// threads it scans by keeping that core to itself, and it only reaches the main thread through the
// Screen and videoSource().

#pragma once

#include "BiscottiApp.h"
#include "GamePadInput.h"
#include "Screen.h"

#include <atomic>
#include <coreinit/thread.h>

namespace TwitchTV {

// Sets an environment variable for each name=value line in env.txt in the data folder, for the
// app's and the engine's switches. Before anything reads one, so before the boot screens.
void readEnvironment();

class EngineThread {
public:
    // input is the GamePad the main thread reads at every frame, taken in order on this thread.
    // app has ProcUI's release and acquire, queued by its loop on the main thread, which this
    // thread hands to the page.
    EngineThread(Present::Screen&, Present::GamePadInput& input, Biscotti::App& app);
    ~EngineThread();

    EngineThread(const EngineThread&) = delete;
    EngineThread& operator=(const EngineThread&) = delete;

    // Starts the thread. False when it couldn't be made.
    bool start();
    // Asks the thread to finish and waits for it. It ends the player on the way out, so the screen
    // has to let go of videoSource() first.
    // Waits up to 5 s for the thread to end. false when it's still running: it's left alone, and
    // this object and everything the thread uses have to stay.
    bool stop();

    // Where the video box's pictures come from once the thread has made the player, null before.
    // For the main thread, which hands it to the screen.
    Present::VideoSource* videoSource() const { return m_videoSource; }

private:
    static int threadMain(int, const char**);

    Present::Screen& m_screen;
    Present::GamePadInput& m_input;
    Biscotti::App& m_app;
    OSThread m_thread;
    void* m_stack { nullptr };
    bool m_started { false };
    bool m_abandoned { false };
    std::atomic<bool> m_quitting { false };
    std::atomic<Present::VideoSource*> m_videoSource { nullptr };
};

} // namespace TwitchTV
