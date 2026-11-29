// TwitchU for the Wii U: Twitch's TV app, from the page my server serves as www.twitch.tv, on the
// engine in engine/. The main thread runs Biscotti::App's loop and puts a frame up on both screens
// every vsync, and EngineThread.cpp's thread does everything else.

#include "AppInfo.h"
#include "BootJingle.h"
#include "BiscottiApp.h"
#include "EngineThread.h"
#include "AppRemotes.h"
#include "BootImage.h"
#include "GamePadInput.h"
#include "IdleScreen.h"
#include "StartNotice.h"
#include "Log.h"
#include "ReplacementFiles.h"
#include "Screen.h"
#include "audio/Output.h"
#include "Heartbeat.h"
#include "wiiucompat.h"

#include <cairo.h>
#include <coreinit/debug.h>
#include <coreinit/time.h>

#include <algorithm>
#include <cstdint>
#include <memory>

namespace {

// A screen's boot screen from the app's content, fitted and centered on the boot screens' purple,
// in that screen's overlay. The system shows the same images while the app launches, so it goes on
// looking the same until the engine thread takes them off over the loaded page.
void showBootScreen(Present::Screen& screen, bool tv)
{
    int width = tv ? screen.pageWidth() : 854;
    int height = tv ? screen.pageHeight() : 480;
    cairo_surface_t* image = cairo_image_surface_create_from_png(tv ? "/vol/content/boot-tv.png" : "/vol/content/boot-drc.png");
    screen.lockOverlay(tv);
    cairo_surface_t* overlay = cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(screen.overlayPixels(tv)),
        CAIRO_FORMAT_ARGB32, width, height, screen.overlayStride(tv));
    cairo_t* cr = cairo_create(overlay);
    cairo_set_source_rgb(cr, 0x64 / 255.0, 0x41 / 255.0, 0xa5 / 255.0);
    cairo_paint(cr);
    if (cairo_surface_status(image) == CAIRO_STATUS_SUCCESS) {
        double imageWidth = cairo_image_surface_get_width(image);
        double imageHeight = cairo_image_surface_get_height(image);
        double scale = std::min(width / imageWidth, height / imageHeight);
        cairo_translate(cr, (width - imageWidth * scale) / 2, (height - imageHeight * scale) / 2);
        cairo_scale(cr, scale, scale);
        cairo_set_source_surface(cr, image, 0, 0);
        cairo_paint(cr);
    } else
        TwitchTV::logLine("no boot screen for the %s: %s", tv ? "TV" : "GamePad", cairo_status_to_string(cairo_surface_status(image)));
    cairo_destroy(cr);
    cairo_surface_flush(overlay);
    cairo_surface_destroy(overlay);
    cairo_surface_destroy(image);
    screen.unlockOverlay(tv, { 0, 0, width, height });
}

} // namespace

int main(int, char**)
{
    Biscotti::Log::setLevel(Biscotti::Log::Level::Warning);
    Biscotti::Log::setMaxKB(1024);
    // Made by the start hook. Parts the engine thread reads outlive it, so the exit hook stops it
    // first and lets go of the rest in the reverse order.
    std::unique_ptr<Present::Screen> screen;
    std::unique_ptr<Present::IdleScreen> idle;
    std::unique_ptr<Present::GamePadInput> input;
    std::unique_ptr<Present::AppRemotes> remotes;
    std::unique_ptr<TwitchTV::EngineThread> engine;
    Present::Heartbeat::Pulse mainPulse;
    bool videoSourceSet = false;
    bool running = false;
    OSTime countsLogged = 0;
    // The GPU's microseconds over the frames drawn since the last art: line, in all and on the
    // GamePad's page or video box.
    uint64_t gpuFrame = 0;
    uint64_t gpuGamePadPage = 0;
    unsigned gpuFrames = 0;
    Biscotti::App* appLoop = nullptr;

    Biscotti::AppHooks hooks;
    hooks.start = [&] {
        TwitchTV::logLine(APP_NAME " %s starting", App::kAppVersion);
        TwitchTV::readEnvironment();
        unsigned removed = Biscotti::recoverAndPurgeReplacementFiles(TwitchTV::kDataDir,
            { "emote-recent.txt.part", "wiimote-calibration.txt.new", "compat.log.new" });
        Biscotti::Log::write(removed ? Biscotti::Log::Level::Warning : Biscotti::Log::Level::Info,
            "storage: removed %u abandoned replacement files", removed);
        // A fault on any thread writes its registers and stack to log.txt, and a main or engine loop that
        // stops gets a record there from the heartbeat's threads.
        wiiu_crash_context_start();
        Present::Heartbeat::startStallOnly();

        // The page fills both screens, so the GamePad mirrors the TV, and each has an image over it for
        // the boot screen.
        Present::Layout tv { Present::kWholeScreen, true };
        Present::Layout gamePad { Present::kWholeScreen, true };
        screen = std::make_unique<Present::Screen>(tv, gamePad);
        if (!screen->start()) {
            TwitchTV::logLine("no screen: %s", screen->error());
            return false;
        }
        // The wuhb's boot pictures as the first frame, before anything else starts.
        Present::showBootPictures(*screen);
        TwitchTV::logLine("TV %dx%d through GX2", screen->pageWidth(), screen->pageHeight());
        showBootScreen(*screen, true);
        showBootScreen(*screen, false);
        TwitchTV::BootJingle::start();

        // The screensaver, with the wordmark. It outlives the engine thread, which reads it.
        idle = std::make_unique<Present::IdleScreen>(*screen, true, [](const std::string& line) { TwitchTV::logLine("%s", line.c_str()); });
        idle->showImage("/vol/content/screensaver.png");
        // The GamePad, read here at every frame so no press is lost while the engine thread is busy,
        // with the keyboard getting each sample first while it's up. It outlives the engine thread.
        input = std::make_unique<Present::GamePadInput>(screen.get());
        // The Wii Remotes and Pro Controllers, after the GamePad, which owns the sensor bar. The engine
        // thread finds them through AppRemotes::shared(), so they outlive it.
        remotes = std::make_unique<Present::AppRemotes>(*screen, TwitchTV::kDataDir, [](const char* line) { TwitchTV::logLine("%s", line); });
        remotes->start();
        engine = std::make_unique<TwitchTV::EngineThread>(*screen, *input, *appLoop);
        // The reason goes on both screens for about 10 s, then the Menu. A start that worked but was forced
        // to fail (BISCOTTI_APP_FORCE_START_FAIL=1) still has its thread to stop at the exit.
        bool started = engine->start();
        if (!appLoop->checkStart(started, Present::startFailure(*screen, "the engine thread didn't start"))) {
            TwitchTV::BootJingle::stop("the engine thread didn't start");
            running = started;
            return false;
        }
        // A frame a vsync, which the screen waits for. The player's pictures go in the video box
        // once the engine thread has made it. Every 5 s the log gets the screen's draw counts and
        // the GPU's time a frame.
        countsLogged = OSGetSystemTime();
        mainPulse = Present::Heartbeat::watch("Main", Present::Heartbeat::mainStallMs());
        running = true;
        return true;
    };
    hooks.frame = [&] {
        mainPulse.beat();
        if (!videoSourceSet) {
            if (auto* source = engine->videoSource()) {
                screen->setVideoSource(source);
                videoSourceSet = true;
            }
        }
        input->poll();
        TwitchTV::BootJingle::poll();
        idle->frame();
        remotes->frame();
        if (screen->frame()) {
            auto gpu = screen->gpuTimes();
            gpuFrame += gpu.frame;
            gpuGamePadPage += gpu.gamePadPage;
            ++gpuFrames;
        }
        Media::Audio::Output::logFrames();
        if (OSTicksToMilliseconds(OSGetSystemTime() - countsLogged) >= 5000) {
            auto counts = screen->takeCountLines();
            TwitchTV::logLine("screen: %s", counts.counts.c_str());
            if (!counts.warning.empty())
                TwitchTV::logLine("screen: %s", counts.warning.c_str());
            if (gpuFrames)
                TwitchTV::logLine("art: the GPU took %.2f ms a frame over %u frames, the GamePad's page or video box %.2f of it", gpuFrame / 1000.0 / gpuFrames,
                    gpuFrames, gpuGamePadPage / 1000.0 / gpuFrames);
            gpuFrame = gpuGamePadPage = 0;
            gpuFrames = 0;
            countsLogged = OSGetSystemTime();
        }
    };
    hooks.exit = [&] {
        bool stopped = true;
        if (running) {
            // The screen lets go of the player's pictures before the engine thread ends the player, and
            // the jingle's voices go back before the engine stops AX.
            screen->setVideoSource(nullptr);
            TwitchTV::BootJingle::stop("stopped at the exit");
            Present::Heartbeat::remove();
            stopped = engine->stop();
        }
        Present::Heartbeat::stop();
        if (!stopped) {
            // The engine thread may still use these, so they stay for the rest of the process.
            (void)engine.release();
            (void)remotes.release();
            (void)input.release();
            (void)idle.release();
            (void)screen.release();
            return;
        }
        engine.reset();
        remotes.reset();
        input.reset();
        idle.reset();
        screen.reset();
    };

    Biscotti::App app(APP_FOLDER, hooks, TwitchTV::kDataDir);
    appLoop = &app;
    return app.run();
}
