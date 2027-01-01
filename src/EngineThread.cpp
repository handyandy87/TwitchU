// EngineThread.h's thread. Each loop, about 30 times a second, it reads the GamePad, takes the
// keyboard's answer, runs the engine, paints what changed of the page into the Screen's buffer and
// hands it over with the box the page leaves for video.

#include "EngineThread.h"

#include "BoundedWait.h"

#include "AppRemotes.h"
#include "AppSounds.h"
#include "AtomicFile.h"
#include "ChatFieldKeys.h"
#include "ChatPip.h"
#include "ChatPrompt.h"
#include "ChatScreen.h"
#include "EmoteImages.h"
#include "EngineSupport.h"
#include "LoopPacing.h"
#include "GamePadInput.h"
#include "GamePadPage.h"
#include "Heartbeat.h"
#include "HomebrewCommunity.h"
#include "IdlePage.h"
#include "IdleScreen.h"
#include "Log.h"
#include "OutOfMemory.h"
#include "PageGestures.h"
#include "PagePlayer.h"
#include "PageKeyboard.h"
#include "PageSounds.h"
#include "TitleFiles.h"
#include "UiPage.h"
#include "ConsoleLanguage.h"
#include "Languages.h"
#include "UserAgent.h"
#include "BiscottiBrowsing.h"
#include "ErrorPage.h"

#include <coreinit/time.h>
#include <malloc.h>
#include <vpad/input.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <utility>
#include <vector>
#include <wiiucompat.h>

namespace TwitchTV {

namespace {

constexpr uint32_t kStackSize = 8 * 1024 * 1024;
// What stop() gives the thread to finish the engine's shutdown before it logs a line a second, up to
// Present::kExitHoldMs.
constexpr unsigned kStopMs = 5000;
// The GamePad's overlay is the size of its screen.
constexpr int kGamePadWidth = 854;
constexpr int kGamePadHeight = 480;
// Accepted only inside the native Share request, after the page's button was clicked.
const char* const kShareClicked = "twitchu:share:clicked";

// Twitch's TV app, which my server serves as www.twitch.tv with a certificate from the revival root
// in the app's bundle. Only that name goes to my server. Everything the page asks of Twitch goes
// straight to Twitch.
const char* const kHost = "www.twitch.tv";
const char* const kServerAddress = "198.23.134.113";
const char* const kRevivalRoot = "/vol/content/revival-root.crt";
const char* const kStartURL = "https://www.twitch.tv/";
// The only origin that gets window.wiiu.player, since a page with it can have the player fetch any
// URL.
const char* const kPlayerOrigin = "https://www.twitch.tv";

double nowMs()
{
    return OSTicksToMicroseconds(OSGetSystemTime()) / 1000.0;
}

// What shows in place of the page when it doesn't load, under headline with hint below the reason.
// With the network link down it says so.
std::string errorPage(const std::string& error, bool linkDown, const char* headline, const char* hint)
{
    Present::ErrorPageOptions options;
    options.app = "TwitchU";
    options.reason = error;
    options.hint = hint;
    options.headline = headline;
    options.background = "#0e0e10";
    options.text = "#efeff1";
    options.dim = "#adadb8";
    options.accent = "#9146ff";
    options.leave = false;
    options.noNetwork = linkDown;
    return Present::errorPageHTML(options);
}

// The keys Starshot's build for this engine listens for, as rows over the framework's default: ZL and
// ZR page up and down, held ones going again, + and L and R the media keys, Y search and X home. -
// and the stick presses send nothing. The left stick moves focus like the D-pad, and the right one
// scrolls.
void useTwitchControls(Present::GamePadControls& controls)
{
    using namespace Present::PadButton;
    using Present::ButtonRow;
    using Present::findPadKey;
    controls.overrideRows({
        ButtonRow { ZL, "ZL", findPadKey("PageUp"), true },
        ButtonRow { ZR, "ZR", findPadKey("PageDown"), true },
        ButtonRow { Plus, "Plus", findPadKey("MediaPlayPause"), false },
        ButtonRow { L, "L", findPadKey("MediaRewind"), false },
        ButtonRow { R, "R", findPadKey("MediaFastForward"), false },
        ButtonRow { Y, "Y", findPadKey("BrowserSearch"), false },
        ButtonRow { X, "X", findPadKey("BrowserHome"), false },
        ButtonRow { Minus, "Minus", { }, false },
        ButtonRow { StickL, "LeftStickPress", { }, false },
        ButtonRow { StickR, "RightStickPress", { }, false },
    });
    controls.setStick(true, Present::StickUse::Arrows);
}

// TWITCH_GAMEPAD_CHAT=0 turns the GamePad's chat screen off, and the page gets no window.wiiu.chat.
bool gamePadChatOn()
{
    return Present::flag("TWITCH_GAMEPAD_CHAT", true);
}

// TWITCH_CHAT_NOTICE=0 keeps the page's refusal text off the chat screen; the log line stays.
bool chatNoticeOn()
{
    return Present::flag("TWITCH_CHAT_NOTICE", true);
}

// TWITCH_CHAT_CLOCK=0 draws the chat screen's stream uptime only when something else changes.
bool chatClockOn()
{
    return Present::flag("TWITCH_CHAT_CLOCK", true);
}

// TWITCH_CHAT_PIP=0 leaves the chat view's stand-in where the stream's video goes.
bool chatPipOn()
{
    return Present::flag("TWITCH_CHAT_PIP", true);
}

// TWITCH_CHAT_PAD=0 leaves the chat screen touch only: the left stick goes to the page and B too.
bool chatPadOn()
{
    return Present::flag("TWITCH_CHAT_PAD", true);
}

// TWITCH_EMOTE_IMAGES=0 leaves emotes as their names, with nothing fetched or kept on the card.
bool emoteImagesOn()
{
    return Present::flag("TWITCH_EMOTE_IMAGES", true);
}

// TWITCH_EMOTE_WARM=0 turns off fetching a channel's emotes to the card ahead of the picker.
bool emoteWarmOn()
{
    return Present::flag("TWITCH_EMOTE_WARM", true);
}

// TWITCH_EMOTE_FETCHES is how many emote pictures are fetched at once, 6 unless set, 1 to 8.
size_t emoteFetches()
{
    const char* text = getenv("TWITCH_EMOTE_FETCHES");
    int value = text && *text ? atoi(text) : 6;
    return static_cast<size_t>(std::min(8, std::max(1, value)));
}

// The page's quality menu lists and plays variants up to 1080 lines unless TWITCH_1080P=0. The
// player's pixel rate limit stays at 70 million a second, which keeps 1080p30 (62 million) and
// 720p60 (55 million) in and 1080p60 (124 million) out. TWITCH_1080P60=1 raises it to 130 million
// for testing. Automatic stays at 720 either way.
bool tallQualitiesOn()
{
    return Present::flag("TWITCH_1080P", true);
}

bool fastTallOn()
{
    return Present::flag("TWITCH_1080P60", false);
}

// The script that raises the page's quality cap, run after every load like the zoom script.
const char* const kTallScript = "window.sstWiiUMaxHeight=1080";

// Takes focus off the page's text field, run on the way back to the stream.
const char* const kBlurField = "var e=document.activeElement;if(e&&e.tagName==='INPUT')e.blur()";

// The emote grid's Recent list on the SD card: ids and names, nothing about the account.
std::string recentPath()
{
    return std::string(kDataDir) + "/emote-recent.txt";
}

std::string readSmallFile(const std::string& path)
{
    char buffer[4096];
    ssize_t got = readFileUpTo(path, buffer, sizeof(buffer));
    return got > 0 ? std::string(buffer, static_cast<size_t>(got)) : std::string();
}

class Session {
public:
    Session(Present::Screen& screen, Present::GamePadInput& input, Biscotti::App& app, std::atomic<bool>& quitting,
        std::atomic<Present::VideoSource*>& videoSource)
        : m_screen(screen)
        , m_input(input)
        , m_app(app)
        , m_quitting(quitting)
        , m_videoSource(videoSource)
        , m_width(screen.pageWidth())
        , m_height(screen.pageHeight())
    {
        m_chat.setClock(chatClockOn());
    }

    void run();

private:
    Biscotti::ViewClient viewClient();
    Biscotti::TabClient tabClient();
    void loop();
    void applyInput();
    void applyForeground();
    void paint();
    void showError(const std::string& url, const std::string& error, const char* headline = "TwitchU couldn't load.",
        const char* hint = nullptr);
    void clearBootScreens();
    void clearOverlay(bool tv);
    void chatFocus(const Biscotti::TextField&);
    void chatSettle();
    void chatDo(GamePadChat::Do, const char* why);
    void chatKeys();
    void chatFrame();
    void chatPaint();
    bool chatBusy() const;

    Present::Screen& m_screen;
    Present::GamePadInput& m_input;
    Biscotti::App& m_app;
    Present::GamePadPage m_pad;
    // The Wii Remotes and Pro Controllers main started: the pointer to the page, their buttons as
    // the GamePad's.
    Present::RemotesPage m_remotes;
    std::atomic<bool>& m_quitting;
    std::atomic<Present::VideoSource*>& m_videoSource;
    int m_width;
    int m_height;
    Biscotti::Tab* m_tab { nullptr };
    // window.wiiu.idle, over the screensaver main made. It outlives the Tab.
    Present::IdlePage m_idle { Present::IdleScreen::shared() };
    double m_startTime { 0 };

    // The boot screens stay up until the page has loaded, or the error page has gone up in its
    // place, and a paint has followed.
    bool m_bootScreensUp { true };
    bool m_pageReady { false };
    // TWITCH_UI_SCALE as a zoom script, and whether a page that finished loading still wants it.
    std::string m_zoomScript;
    bool m_zoomPending { false };
    // TWITCH_1080P, and whether a page that finished loading still wants kTallScript.
    bool m_tall { false };
    bool m_tallPending { false };
    // A load that failed, for the loop to put the error page up in its place.
    std::string m_failedURL;
    std::string m_failedError;
    // The error page is up, and A loads the app again.
    Present::ErrorState m_error;
    // The page's text fields and the keyboard. After m_screen, which it holds.
    Present::PageKeyboard<Present::Screen, Biscotti::View, Biscotti::TextField> m_keyboard { m_screen, [](const std::string& line) { logLine("%s", line.c_str()); } };
    std::vector<Present::GamePadEvent> m_events;
    // Whether to skip the paint and sleep longer when nothing is going on, BISCOTTI_IDLE_SKIP.
    Present::LoopPacer m_pacer { false };
    // The app came to the front or went to the background since the last pass.
    bool m_foregroundMoved { false };
    std::vector<Present::Rect> m_changed;
    std::unique_ptr<Present::PageGestures<Biscotti::View>> m_gestures;
    // The stock UI sounds for taps and the keys the page uses, and window.wiiu.sound. Gone before
    // shutdown, which stops the audio.
    std::unique_ptr<Present::AppSounds> m_sounds;
    std::unique_ptr<Present::PageSounds> m_pageSounds;
    // The GamePad's chat screen in place of the mirror, while the page asks for it.
    const bool m_community { Present::flag("HOMEBREW_COMMUNITY", true) };
    GamePadChat m_chat { gamePadChatOn(), m_community };
    bool m_chatSharing { false };
    bool m_chatShareClicked { false };
    // Whether the GamePad shows it, and what was drawn when.
    bool m_chatShown { false };
    uint32_t m_chatDrawn { 0 };
    GamePadChat::Mode m_chatDrawnMode { GamePadChat::Mode::Off };
    // The stream's video in the chat view's slot, whether the GamePad's video box is set for it,
    // and whether the last chat screen drawn left the hole for it.
    ChatPip m_pip { chatPipOn() };
    bool m_pipBox { false };
    ChatRect m_pipRect { };
    double m_emotesLoggedAt { 0 };
    EmoteImages::Counts m_picturesLogged;
    GamePadChat::EmoteCounts m_emotesLogged;
    bool m_chatDrawnVideo { false };
    bool m_foreground { true };
    double m_chatDrawnAt { 0 };
    double m_chatAwakeAt { 0 };
    // Widths for laying out chat lines as they come in, and how many came for this channel.
    ChatMeasure m_chatMeasure { chatMeasure() };
    unsigned m_chatRelaidLogged { 0 };
    bool m_chatClockLogged { false };
    size_t m_chatMessages { 0 };
    double m_chatSlowAt { -10000 };
    SaveRetry m_recentSave;
    uint32_t m_draftClearsSent { 0 };
    ChatPrompt m_chatPrompt;
};

void Session::run()
{
    m_startTime = nowMs();
    m_input.useSwitches();
    // A drag scrolls the page, except on the video, whose player takes drags as the mouse.
    Present::PageGestures<Biscotti::View>::Options gestures;
    gestures.rawAt = [this](int x, int y) {
        int boxX = 0;
        int boxY = 0;
        int boxWidth = 0;
        int boxHeight = 0;
        return m_tab && m_tab->view().videoRect(boxX, boxY, boxWidth, boxHeight) && x >= boxX && y >= boxY && x < boxX + boxWidth
            && y < boxY + boxHeight;
    };
    gestures.log = [](const char* line) { logLine("%s", line); };
    m_gestures = std::make_unique<Present::PageGestures<Biscotti::View>>(Present::GestureSettings::fromEnvironment(), OSTimerClockSpeed / 1000.0, gestures);
    mkdir((std::string(kDataDir) + "/data").c_str(), 0777);
    Biscotti::initialize(std::string(kDataDir) + "/data", "/vol/content/resources", [](const std::string& line) {
        logLine("%s", line.c_str());
    });
    // The memory guard stopping the page's script puts the error page up, and A starts over.
    Biscotti::setMemoryExhaustedHandler(Present::OutOfMemory::mark);
    // Every request's Accept-Language and navigator.language, before the page's first request. A
    // warning so it's in log.txt at the default level.
    ConsoleLanguage console = readConsoleLanguage();
    auto languages = twitchLanguages(console.language, console.region);
    Biscotti::setLanguages(languages);
    logWarning("languages %s: console language %s, region %s", languagesLine(languages).c_str(),
        console.language.empty() ? "unread" : console.language.c_str(), console.region.empty() ? "unread" : console.region.c_str());
    logLine("engine up in %.0f ms", nowMs() - m_startTime);
    // The sign-in cookie covers all of twitch.tv, and my server has no use for it.
    Biscotti::mapHost(kHost, kServerAddress, false);
    auto roots = Biscotti::addTrustRoots(kRevivalRoot);
    logLine("host map %s to %s; extra roots %s", kHost, kServerAddress, roots.c_str());

    // After initialize, which sets up the network and the console's audio the player uses, and
    // gone before shutdown, which stops the audio.
    Media::PagePlayer::Options options;
    options.caFile = Biscotti::trustRootsFile();
    // The page's agent, set on the view below, so Twitch sees one browser.
    const std::string agent = twitchUserAgent(Biscotti::defaultUserAgent(), getenv("TWITCHU_UA"));
    logLine("agent %s", agent.c_str());
    options.userAgent = agent;
    options.log = [](const std::string& line) { logLine("player: %s", line.c_str()); };
    // TWITCH_CLIP_MAX_HEIGHT is the tallest clip file the player takes, 720 unless set, 0 for no limit.
    const char* clipHeight = getenv("TWITCH_CLIP_MAX_HEIGHT");
    options.fileMaxHeight = clipHeight && *clipHeight ? static_cast<uint32_t>(std::max(0, atoi(clipHeight))) : 720;
    m_tall = tallQualitiesOn();
    // The engine leaves a variant out of the page's list past 70 million pixels a second: that
    // keeps 1080p30 and 720p60 and drops 1080p60, which the decoder can't keep up with.
    // TWITCH_1080P60=1 takes the limit to 130 million, which lets 1080p60 (124 million) in.
    const bool fastTall = m_tall && fastTallOn();
    options.maxPixelRate = fastTall ? 130e6 : 70e6;
    if (!m_tall)
        logLine("player: TWITCH_1080P off, the quality menu stops at 720 lines");
    else if (fastTall)
        logLine("player: 1080p30 and 1080p60 allowed (TWITCH_1080P60), the quality menu stops at 1080 lines");
    else
        logLine("player: 1080p30 allowed, 1080p60 left out, the quality menu stops at 1080 lines");
    if (m_chat.on() && emoteImagesOn()) {
        EmoteImages::Options images;
        images.caFile = options.caFile;
        images.userAgent = options.userAgent;
        images.folder = std::string(kDataDir) + "/pictures";
        images.oldFolder = std::string(kDataDir) + "/emotes";
        images.log = [](const std::string& line) { logLine("%s", line.c_str()); };
        images.fetches = emoteFetches();
        images.warm = emoteWarmOn();
        if (!EmoteImages::start(std::move(images)))
            logLine("emotes: no fetch threads, names only");
    } else if (m_chat.on())
        logLine("emotes: TWITCH_EMOTE_IMAGES=0, names only");
    if (m_chat.on()) {
        m_chat.picker().recent().read(readSmallFile(atomicReadPath(recentPath())));
        logLine("emotes: %u recent", static_cast<unsigned>(m_chat.picker().recent().list().size()));
        logLine("chat: the TwitchU logo %s", loadChatLogo("/vol/content/chat-logo.png") ? "is in" : "didn't load, the stand-in draws its word");
    }
    auto player = std::make_unique<Media::PagePlayer>(std::move(options));
    m_videoSource = &player->videoSource();
    {
        Present::TitleFiles title;
        Present::StdioAssetFiles packed("/vol/content/");
        m_sounds = std::make_unique<Present::AppSounds>();
        m_sounds->load(title, packed, "twitchtv", [](const std::string& line) { logLine("%s", line.c_str()); });
        m_pageSounds = std::make_unique<Present::PageSounds>(*m_sounds);
    }
    uint64_t closing = 0;
    {
        // The page paints straight into the screen's page buffer, which the GPU reads.
        Biscotti::Tab tab(m_width, m_height, viewClient(), tabClient(), m_screen.pagePixels(), m_screen.pageStride());
        m_tab = &tab;
        tab.view().setUserAgent(agent);
        // Starshot's page picks its own layout, so only the scale applies here.
        std::string scaleNote;
        double scale = Present::parseUiScale(getenv("TWITCH_UI_SCALE"), &scaleNote);
        if (!scaleNote.empty())
            logLine("ui: TWITCH_UI_SCALE=%s", scaleNote.c_str());
        m_zoomScript = Present::zoomScript(scale);
        logLine("ui: page scale %.2f", scale);
        tab.view().setIdle(&m_idle);
        tab.view().setPlayer(&player->player(), { kPlayerOrigin });
        // For the Settings page's Miiverse community row and the player's post button, on the same
        // origin as the player. On unless env.txt has HOMEBREW_COMMUNITY=0.
        if (m_community) {
            auto own = Present::ownTitle();
            std::string ids;
            tab.view().setCommunity(Present::homebrewCommunityConfig(own.titleId, own.accessKey, &ids, Present::homebrewEnv, "twitchtv"));
            logLine("community: the homebrew community on the revival there, %s", own.note.c_str());
            logLine("community: ids %s", ids.c_str());
        }
        // What the page gets from the GamePad, for window.wiiu.capabilities.
        tab.view().setInput({ true, true, true });
        useTwitchControls(m_pad.controls());
        m_pad.attach(tab.view(), getenv, "twitchtv");
        m_remotes.attach(tab.view(), "twitchtv", Present::IdleScreen::shared());
        m_pad.onKeyDown([this](Biscotti::Key key, bool used) {
            if (m_pageSounds)
                m_pageSounds->key(key, used);
        });
        if (m_sounds->on())
            tab.view().setSounds(m_pageSounds.get());
        tab.view().load(kStartURL);
        loop();
        m_tab = nullptr;
        logLine("exit: page loop ended, closing the page...");
        closing = Present::consoleMs();
    }
    logLine("exit: page closed in %u ms", static_cast<unsigned>(Present::consoleMs() - closing));
    // The main thread took the player off the screen before it asked this thread to finish.
    m_videoSource = nullptr;
    auto log = [](const std::string& line) { logLine("exit: %s", line.c_str()); };
    Present::exitStep(log, Present::consoleMs, "stopping the emote pictures", "emote pictures stopped", [] { EmoteImages::stop(); });
    Present::exitStep(log, Present::consoleMs, "stopping the player", "player stopped", [&player] { player.reset(); });
    Present::exitStep(log, Present::consoleMs, "letting the sounds go", "sounds let go", [this] {
        m_pageSounds.reset();
        m_sounds.reset();
    });
    Biscotti::shutdown();
}

Biscotti::ViewClient Session::viewClient()
{
    Biscotti::ViewClient client;
    client.loadStarted = [this] {
        if (m_error.loadStarted())
            logLine("error: Try again from the page, loading");
        // The page's chat box goes with the page, and the draft and the chat screen with it.
        if (m_chat.on())
            chatDo(m_chat.pageLoading(), "a page load");
    };
    client.loadFinished = [this] {
        m_pageReady = true;
        m_chatPrompt.resendOwner();
        m_zoomPending = !m_zoomScript.empty();
        m_tallPending = m_tall;
    };
    client.alert = [this](const std::string& message) {
        if (m_chatSharing && message == kShareClicked) {
            m_chatShareClicked = true;
            return;
        }
        logLine("alert: %s", Present::cutAddresses(message).c_str());
    };
    // What's in a field stays out of the log, since it can be a password or a chat message.
    client.textFieldFocused = [this](const Biscotti::TextField& field) { chatFocus(field); };
    // A tap on the field that kept focus after its keyboard closed. A tap while one is up does
    // nothing, and so does one while the GamePad shows the chat screen. On the chat box it brings
    // the chat screen back, not the page's keyboard.
    client.textFieldTapped = [this](const Biscotti::TextField& field) {
        if (chatFieldTapped(m_chat, m_keyboard, field, m_input.connected()) == ChatFieldTap::ChatScreen)
            logLine("chat: tap on the chat box, chat screen up");
    };
    client.textFieldBlurred = [this] {
        m_keyboard.blurred();
        m_chat.blurred();
        if (m_chat.mode() == GamePadChat::Mode::Compose)
            m_chat.closed(false);
    };
    // window.wiiu.chat: the page's chat box asks for the GamePad's chat screen and says what the
    // channel is. With no GamePad the page goes on as it would.
    if (m_chat.on()) {
        client.chatStart = [this] {
            bool gamePad = m_input.connected();
            bool up = m_chat.start(gamePad);
            logLine("chat: the page asks for the GamePad's chat screen, %s", up ? "up" : gamePad ? "refused" : "no GamePad");
            // The box's own keyboard, when its focus got here first.
            if (up && m_screen.keyboardShown())
                m_screen.hideKeyboard("chat screen");
            return up;
        };
        client.chatUpdate = [this](const std::string& json) {
            std::string before = m_chat.info().login;
            chatDo(m_chat.update(json), "the page left the channel");
            if (m_chat.info().login != before) {
                logLine("chat: channel %s%s", m_chat.info().login.empty() ? "none" : m_chat.info().login.c_str(),
                    m_chat.info().login.empty() ? "" : pictureURLOk(m_chat.info().avatar) ? ", with a picture" : ", no picture");
                m_chatMessages = 0;
            }
        };
        // The page's chat messages, kept for the chat screen whether it's up or not.
        client.chatMessages = [this](const std::string& json) {
            auto added = m_chat.messages(json, m_chatMeasure);
            if (!m_chatMessages && added.lines)
                logLine("chat: first messages from the page, %u lines, ring %u bytes", static_cast<unsigned>(added.lines),
                    static_cast<unsigned>(m_chat.log().bytes()));
            m_chatMessages += added.lines;
            if (added.cleared)
                logLine("chat: the page cleared the chat");
        };
        // The emote grid's Global and Channel lists. An empty one has the page's reason with it.
        client.chatEmotes = [this](const std::string& json) {
            if (!m_chat.emotes(json)) {
                logLine("chat: an emote list that didn't read");
                return;
            }
            bool channel = json.find("\"list\":\"channel\"") != std::string::npos;
            auto tab = channel ? EmotePicker::Tab::Channel : EmotePicker::Tab::Global;
            auto& picker = m_chat.picker();
            logLine("chat: %s emotes, %u%s%s", channel ? "channel" : "global", static_cast<unsigned>(picker.count(tab)),
                picker.reason(tab).empty() ? "" : ", ", picker.reason(tab).c_str());
            // The card gets this channel's emotes, and the ones picked lately, before the picker opens
            // for them; the global list is mostly there already, so only its first ones go.
            std::vector<std::string> ids;
            if (channel) {
                for (auto& emote : picker.recent().list())
                    ids.push_back(emote.id);
            }
            const auto& list = picker.listOf(tab);
            for (size_t n = 0; n < list.size() && (channel || n < 80); ++n)
                ids.push_back(list[n].id);
            EmoteImages::warm(ids, channel);
        };
        // Why Twitch refused the last message, or the chat connection's state, above the Send bar until
        // it's tapped, typed over or the chat screen goes; GamePadChat keeps the lost notice over typing
        // and takes the connected one down by itself. An empty text is the page saying the message went.
        client.chatNotice = [this](const std::string& text) {
            bool shown = chatNoticeOn() && m_chat.setNotice(text, m_chatMeasure);
            m_chat.sendAnswered(text);
            if (text.empty())
                logLine("chat: the page sent the message");
            else
                logLine("chat: the page's notice, %s%s", Present::forLog(text).c_str(), shown ? "" : " (chat screen off)");
        };
    }
    return client;
}

Biscotti::TabClient Session::tabClient()
{
    Biscotti::TabClient client;
    // The error page loads from the loop, once the failed load is done with.
    client.pageFailed = [this](const std::string& url, const std::string& error, int) {
        logLine("%s didn't load: %s", Present::forLog(url).c_str(), Present::cutAddresses(error).c_str());
        m_failedURL = url;
        m_failedError = error;
    };
    client.certificateRejected = [this](const std::string& url, const std::string& host, const Biscotti::Certificate& certificate) {
        logLine("%s's certificate didn't check out: %s", host.c_str(), certificate.errorText.c_str());
        m_failedURL = url;
        m_failedError = "The server's certificate didn't check out.";
    };
    // The app is one site, so a page that opens a window gets none.
    client.newWindow = [](const std::string& url) -> Biscotti::Tab* {
        logLine("no window for %s", Present::forLog(url).c_str());
        return nullptr;
    };
    return client;
}

void Session::loop()
{
    m_input.setRepeat(m_pad.repeatButtons(), OSMillisecondsToTicks(400), OSMillisecondsToTicks(80));
    // A pass that takes longer than HEARTBEAT_ENGINE_STALL_MS gets a record in log.txt.
    Present::Heartbeat::Pulse pulse = Present::Heartbeat::watch("Engine", Present::Heartbeat::engineStallMs());
    // The keyboard's lines to log.txt, and the ones around each swkbd call written out at once.
    m_screen.setKeyboardLog([](const std::string& line) { logLine("%s", line.c_str()); });
    m_screen.setKeyboardTrace([](const std::string& line) { wiiu_diag_now(WIIU_LOG_INFO, line.data(), line.size()); });
    // The keyboard made behind the boot screens, so the first chat or search doesn't stop the
    // screens for swkbd Create. TWITCH_KEYBOARD_EARLY=0 makes it at the first ask instead.
    if (Present::flag("TWITCH_KEYBOARD_EARLY", true)) {
        m_screen.prepareKeyboard();
        logLine("keyboard: made behind the boot screens, TWITCH_KEYBOARD_EARLY=0 waits for the first ask");
    }
    m_pacer = Present::LoopPacer(Present::flag("BISCOTTI_IDLE_SKIP", false));
    if (m_pacer.enabled())
        logLine("loop: BISCOTTI_IDLE_SKIP=1, a still page skips the paint and sleeps up to %d ms", Present::kIdleSleepMs);
    while (!m_quitting) {
        pulse.beat();
        double loopStart = nowMs();
        applyInput();
        chatSettle();
        applyForeground();
        auto answer = m_keyboard.frame(m_tab->view());
        if (m_chat.mode() == GamePadChat::Mode::Compose && answer != Present::Screen::KeyboardAnswer::None) {
            m_chat.closed(answer == Present::Screen::KeyboardAnswer::Ok);
            logLine("chat: keys closed, %s", answer == Present::Screen::KeyboardAnswer::Ok ? "Send pressed" : "draft kept");
        }
        chatFrame();
        m_error.frame();
        Biscotti::iterate();
        chatSettle();
        if (Present::OutOfMemory::take())
            showError(kStartURL, Present::OutOfMemory::kText, "TwitchU stopped the page.", "");
        m_idle.poll(m_tab->view());
        if (m_zoomPending) {
            m_zoomPending = false;
            m_tab->view().runJavaScript(m_zoomScript);
            logLine("ui: page zoom set after the load");
        }
        if (m_tallPending) {
            m_tallPending = false;
            m_tab->view().runJavaScript(kTallScript);
            logLine("player: 1080p in the quality menu after the load");
        }
        if (!m_failedURL.empty())
            showError(std::exchange(m_failedURL, { }), std::exchange(m_failedError, { }));
        Present::LoopPass pass;
        pass.input = !m_events.empty();
        pass.pageWantsFrame = m_tab->view().wantsFrame();
        pass.appBusy = m_foregroundMoved || m_keyboard.fieldFocused() || m_gestures->layer().active() || chatBusy();
        pass.floorMs = m_gestures->loopFloorMs();
        m_foregroundMoved = false;
        Present::LoopPlan plan = m_pacer.next(pass, loopStart);
        std::string modeLine = m_pacer.takeLine();
        if (!modeLine.empty())
            logLine("%s", modeLine.c_str());
        if (plan.paint)
            paint();
        chatPaint();
        // About 30 times a second, 60 while a finger is down or the page glides, and the rest of
        // the time goes to the main thread's frames. With BISCOTTI_IDLE_SKIP=1 a still page sleeps up to
        // 100 ms instead, in slices that a GamePad event cuts short.
        int sleepMs = Present::sleepLeft(plan.sleepMs, nowMs() - loopStart);
        auto sleepFor = [](int ms) { OSSleepTicks(OSMillisecondsToTicks(ms)); };
        if (plan.paint)
            sleepFor(sleepMs);
        else
            Present::sleepUntilInput(sleepMs, [this] { return m_input.pending(); }, sleepFor);
    }
    Present::Heartbeat::remove();
}

// HOME coming up and going away, as the main thread's ProcUI callbacks queued them. The page is
// marked hidden and visible, which fires visibilitychange and window.wiiu's event, and the player
// pauses and closes its sockets on the one and opens them on the other. The players stop and
// start themselves from their own ProcUI callbacks. TWITCH_FOREGROUND=off leaves the page alone.
void Session::applyForeground()
{
    while (auto foreground = m_app.takeForeground()) {
        bool pass = Present::flag("TWITCH_FOREGROUND", true);
        logLine("foreground: %s, the page %s", *foreground ? "acquired" : "released",
            pass ? (*foreground ? "visible" : "hidden") : "left alone, TWITCH_FOREGROUND=off");
        if (pass)
            m_tab->setVisible(*foreground);
        m_foregroundMoved = true;
        m_foreground = *foreground;
        if (*foreground)
            m_chat.acquired();
        else
            chatDo(m_chat.released(), "HOME");
    }
}

// What the GamePad did since the last loop, in order, as the main thread read it at every frame.
void Session::applyInput()
{
    using Kind = Present::GamePadEvent::Kind;
    m_events.clear();
    m_input.take(m_events);
    // A text field focused from here to the end is the user's doing, PageKeyboard.h.
    m_keyboard.inputStarts();
    auto& view = m_tab->view();
    // The remotes' pointer goes to the page here, and their buttons come after the GamePad's.
    m_remotes.apply(view, m_width, m_height, m_events);
    // A touch lands on the page where the GamePad shows it, which is where the TV shows it too.
    Present::Rect shown = m_screen.pageRect(false);
    for (auto& event : m_events) {
        bool touch = event.kind == Kind::TouchDown || event.kind == Kind::TouchMove || event.kind == Kind::TouchUp;
        // The chat screen takes the GamePad's touches, and the page none.
        if (touch && !m_chat.mirror()) {
            Biscotti::TextField field;
            if (event.kind == Kind::TouchDown)
                chatDo(m_chat.tap(event.x, event.y, view.focusedTextField(field)), "chat");
            else if (event.kind == Kind::TouchMove)
                m_chat.drag(event.x, event.y);
            else
                chatDo(m_chat.lift(), "chat");
            // Back to stream: the chat box lets go of its focus, so pressing it again focuses it
            // and asks for the chat screen again.
            if (m_chat.mirror()) {
                view.runJavaScript(kBlurField);
                logLine("chat: back to stream");
            }
            continue;
        }
        if (touch) {
            // The sound's hit test goes first, so it sees the page the finger landed on.
            if (shown.width && shown.height) {
                int x = std::clamp((event.x - shown.x) * m_width / shown.width, 0, m_width - 1);
                int y = std::clamp((event.y - shown.y) * m_height / shown.height, 0, m_height - 1);
                if (event.kind == Kind::TouchDown)
                    m_pageSounds->touchDown(view, x, y);
                else if (event.kind == Kind::TouchMove)
                    m_pageSounds->touchMove(view, x, y);
                else
                    m_pageSounds->touchUp(view, x, y);
            }
        }
        if (m_gestures->apply(event, view, shown, m_width, m_height))
            continue;
        // Minus while composing swaps the text and the emote grid. Only the GamePad's own presses
        // reach the chat screen; a Wii Remote's or Pro Controller's work the TV's page.
        if (event.kind == Kind::Press && !event.remote && event.button == VPAD_BUTTON_MINUS && m_chat.mode() == GamePadChat::Mode::Compose) {
            m_chat.pressMinus();
            logLine("chat: Minus, %s", m_chat.grid() ? "emote grid" : "text");
            continue;
        }
        if (event.kind == Kind::Press && !event.remote && event.button == VPAD_BUTTON_B && chatPadOn() && !m_error.active()
            && (m_chat.mode() == GamePadChat::Mode::Chat || m_chat.mode() == GamePadChat::Mode::Compose)) {
            auto before = m_chat.mode();
            bool grid = m_chat.grid();
            auto what = m_chat.pressB();
            if (before == GamePadChat::Mode::Chat) {
                logLine("chat: B, back to stream");
                view.runJavaScript(kBlurField);
            } else if (grid) {
                logLine("chat: B, emote grid closed");
            } else if (what == GamePadChat::Do::Nothing) {
                // Typed text is the keys' to delete with B.
                m_pad.button(view, event);
                continue;
            } else
                logLine("chat: B, keys closed");
            chatDo(what, "B");
            continue;
        }
        if (event.kind == Kind::Press && event.button == VPAD_BUTTON_A) {
            if (m_error.active()) {
                m_error.retry();
                logLine("error: A, trying again");
                logLine("loading again");
                m_tab->reload();
                continue;
            }
            // A on the text field that has focus brings the keyboard back, the compose keys with the
            // chat screen up.
            Biscotti::TextField field;
            if (!event.remote && !m_chat.mirror() && view.focusedTextField(field)) {
                chatDo(m_chat.pressA(true), "A");
                continue;
            }
            auto pressed = chatFieldPressA(m_chat, m_keyboard, view, m_input.connected());
            if (pressed == ChatFieldTap::ChatScreen)
                logLine("chat: A on the chat box, chat screen up");
            if (pressed != ChatFieldTap::Nothing)
                continue;
        }
        m_pad.button(view, event);
    }
    // The right stick scrolls the emote grid while it shows, and the page doesn't get it then.
    VPADStatus status { };
    if (!m_input.status(status))
        status = { };
    double now = nowMs();
    bool gridStick = m_chat.stick(status.rightStick.y, now);
    bool chatStick = chatPadOn() && m_chat.stickScroll(status.leftStick.y, now);
    m_pad.sticks(view, chatStick ? 0 : status.leftStick.x, chatStick ? 0 : status.leftStick.y, gridStick ? 0 : status.rightStick.x, gridStick ? 0 : status.rightStick.y, now);
    // A hold, and the glide after a drag.
    m_gestures->step(view, OSGetSystemTime());
    m_keyboard.inputEnds(std::any_of(m_events.begin(), m_events.end(), [](const Present::GamePadEvent& event) {
        return event.kind == Present::GamePadEvent::Kind::TouchDown || event.kind == Present::GamePadEvent::Kind::Press;
    }));
}

void Session::paint()
{
    auto& view = m_tab->view();
    // The main thread's frames skip copying the page while it's locked, and show the last one.
    m_screen.lockPage();
    m_changed.clear();
    bool painted = view.paint([this](const uint32_t*, int, int x, int y, int width, int height) {
        m_changed.push_back({ x, y, width, height });
    });
    Present::Rect box;
    bool boxShown = view.videoRect(box.x, box.y, box.width, box.height);
    m_screen.unlockPage(m_changed, boxShown ? &box : nullptr, 0);
    // The motors stay still while a video is up.
    m_remotes.setMediaPlaying(boxShown);
    if (painted && m_pageReady && m_bootScreensUp)
        clearBootScreens();
}

void Session::showError(const std::string& url, const std::string& error, const char* headline, const char* hint)
{
    m_error.show();
    m_pageReady = true;
    bool linkDown = !Biscotti::linkUp();
    if (!hint)
        hint = linkDown ? "Check the console's internet connection." : "The server isn't answering.";
    logLine("load: error page%s", linkDown ? ", no network" : "");
    m_tab->view().loadErrorPage(errorPage(error, linkDown, headline, hint), url);
}

// Takes the boot screens off both screens, which leaves the page.
void Session::clearBootScreens()
{
    m_bootScreensUp = false;
    clearOverlay(true);
    clearOverlay(false);
    logLine("page up in %.0f ms, malloc in use %u KiB", nowMs() - m_startTime, static_cast<unsigned>(wiiu_malloc_in_use()) / 1024);
}

// A screen's overlay all see-through, which leaves the page under it.
void Session::clearOverlay(bool tv)
{
    int width = tv ? m_width : kGamePadWidth;
    int height = tv ? m_height : kGamePadHeight;
    m_screen.lockOverlay(tv);
    auto* row = reinterpret_cast<uint8_t*>(m_screen.overlayPixels(tv));
    for (int y = 0; y < height; ++y, row += m_screen.overlayStride(tv))
        memset(row, 0, width * sizeof(uint32_t));
    m_screen.unlockOverlay(tv, { 0, 0, width, height });
}

// A page field took focus: the page's keyboard as always, nothing while the chat view shows (the
// field keeps focus for the Send bar), or the compose keys the Send bar asked for. With a GamePad
// and the chat screen off, the page's keyboard waits for chatSettle(), since the chat box asks for
// the chat screen from that same focus.
void Session::chatFocus(const Biscotti::TextField& field)
{
    if (chatFieldFocused(m_chat, m_keyboard, field, m_input.connected()))
        chatKeys();
}

// After input and after the engine's turn: a field focus that waited brings the page's keyboard
// when nothing asked for the chat screen, with what the field holds now.
void Session::chatSettle()
{
    chatFieldSettle<Biscotti::TextField>(m_chat, m_keyboard, m_tab->view());
}

void Session::chatDo(GamePadChat::Do what, const char* why)
{
    switch (what) {
    case GamePadChat::Do::Nothing:
        break;
    case GamePadChat::Do::ShowKeyboard:
        chatKeys();
        break;
    case GamePadChat::Do::FocusPageBox:
        // The page's patch focuses its chat box for this, and that focus brings the keys.
        m_tab->view().runJavaScript("window.dispatchEvent(new CustomEvent('wiiuchatcompose'))");
        logLine("chat: asked the page to focus its chat box");
        break;
    case GamePadChat::Do::HideKeyboard:
        m_screen.hideKeyboard(why);
        logLine("chat: keys taken down for %s, %s", why, m_chat.draft().empty() ? "no draft" : "draft kept");
        break;
    case GamePadChat::Do::OpenChannel:
        // The page's patch clicks the picture's own link, the click the TV's pointer and A make.
        m_tab->view().runJavaScript("window.dispatchEvent(new CustomEvent('wiiuchatchannel'))");
        logLine("chat: channel picture tapped, asked the page to open the channel");
        break;
    case GamePadChat::Do::Share:
        // The player's button keeps the page's channel, kind, confirmation and image flow.
        // Its alert reply arrives inside runJavaScript, so a missing button leaves chat up.
        if (!m_chat.shareOn())
            break;
        m_chatShareClicked = false;
        m_chatSharing = true;
        m_tab->view().runJavaScript("(function(){var b=document.querySelector('button[aria-label=\"Post to Miiverse\"]');if(b){b.click();alert('twitchu:share:clicked')}})()");
        m_chatSharing = false;
        if (m_chat.shareClicked(m_chatShareClicked))
            logLine("chat: share tapped, asked the player's Miiverse button to post");
        break;
    case GamePadChat::Do::Paste:
        m_screen.keyboardPaste(m_chat.paste());
        logLine("chat: emote pasted, %u bytes", static_cast<unsigned>(m_chat.paste().size()));
        break;
    }
}

// The keys alone for the focused chat box, under the compose area: Send for OK, the text handed
// out as it's typed so the box keeps the draft, and touches above the keys for the chat screen.
void Session::chatKeys()
{
    Present::Screen::KeyboardLook look;
    look.ok = "Send";
    look.live = true;
    look.keysOnly = true;
    look.keysTop = ChatLayout::kKeysTop;
    bool asked = m_keyboard.ask(m_tab->view(), ChatLayout::kMaxLength, look);
    logLine("chat: compose keys %s", asked ? "asked" : "not asked, no field has focus");
    if (!asked)
        m_chat.closed(false);
}

// Once a loop: the typed text into the page's box, the screensaver held off while composing, and
// the chat screen gone with the GamePad.
void Session::chatFrame()
{
    double now = nowMs();
    m_chat.frame(now);
    if (EmoteImages::take()) {
        size_t redone = m_chat.imagesArrived(m_chatMeasure);
        if (redone && m_chatRelaidLogged < 5) {
            ++m_chatRelaidLogged;
            logLine("chat: %u lines laid out again for new emote pictures", static_cast<unsigned>(redone));
        }
    }
    if (m_chat.clockTicks() && !m_chatClockLogged) {
        m_chatClockLogged = true;
        logLine("chat: the uptime redraws each second");
    }
    // The emotes in chat and their pictures, every 10 s at most and only when something changed.
    if (now - m_emotesLoggedAt >= 10000) {
        auto counts = EmoteImages::counts();
        if (counts != m_picturesLogged || m_chat.emoteCounts() != m_emotesLogged) {
            m_emotesLoggedAt = now;
            m_picturesLogged = counts;
            m_emotesLogged = m_chat.emoteCounts();
            logLine("chat: %u emotes in messages; pictures %u asked, %u loaded, %u failed",
                m_emotesLogged.seen, counts.asked, counts.loaded, counts.failed);
        }
    }
    if (m_chatPrompt.changed(m_chat)) {
        bool pad = ChatPrompt::padComposing(m_chat);
        m_tab->view().runJavaScript(ChatPrompt::script(pad));
        logLine("chat: the TV's box says %s", ChatPrompt::text(pad));
    }
    if (m_chatPrompt.ownerChanged(m_chat)) {
        bool owned = ChatPrompt::padOwns(m_chat);
        m_tab->view().runJavaScript(ChatPrompt::ownerScript(owned));
        logLine("chat: the TV's box belongs to %s", ChatPrompt::owner(owned));
    }
    // The draft went with the channel or the page: the page's box empties too, when it's still there.
    if (m_chat.draftClears() != m_draftClearsSent) {
        m_draftClearsSent = m_chat.draftClears();
        m_tab->view().runJavaScript("window.dispatchEvent(new CustomEvent('wiiuchatclear'))");
        logLine("chat: draft cleared");
    }
    if (m_recentSave.due(m_chat.recentChanges(), now)) {
        bool saved = writeFileAtomic(recentPath(), m_chat.picker().recent().text());
        m_recentSave.wrote(m_chat.recentChanges(), saved, now);
        if (!saved)
            logLine("emotes: Recent didn't save, trying again in 5 s");
    }
    if (m_chat.mirror())
        return;
    if (!m_input.connected()) {
        chatDo(m_chat.gamePadGone(), "no GamePad");
        logLine("chat: the GamePad went away, chat screen off");
        return;
    }
    if (m_chat.mode() != GamePadChat::Mode::Compose)
        return;
    std::string typed;
    if (m_screen.keyboardTyped(typed)) {
        m_chat.typed(typed);
        m_tab->view().setTextFieldValue(typed);
    }
    if (now - m_chatAwakeAt >= 1000) {
        m_chatAwakeAt = now;
        if (auto* idle = Present::IdleScreen::shared())
            idle->activity(Present::IdleInput::Keyboard);
    }
}

// Whether the chat screen has something to show in the next passes: a message or a mode change not
// drawn yet, a drag or a fading scroll bar, or the keys up.
bool Session::chatBusy() const
{
    if (!m_chat.on())
        return false;
    return m_chat.drawOwed(m_chatShown, m_chatDrawn, m_chatDrawnMode) || m_chat.mode() == GamePadChat::Mode::Compose
        || m_chat.scroll().dragging() || m_chat.scrollBarFading();
}

// The GamePad's page off and the chat screen in its overlay, or the other way round. A redraw
// for a new mode goes at once, one for new lines or text about 10 times a second at most, and one
// for a drag or the scroll bar's fade about 30. A press animates at every pass.
void Session::chatPaint()
{
    bool show = !m_chat.mirror();
    double now = nowMs();
    ChatPip::Inputs pipIn;
    pipIn.chatView = m_chat.videoSlot();
    pipIn.foreground = m_foreground;
    pipIn.live = m_chat.info().live;
    pipIn.tvPictures = m_screen.videoFrames(true);
    ChatRect slot = m_chat.videoRect();
    if (m_pip.update(pipIn, now)) {
        if (m_pip.shown())
            logLine("chat: the stream's video in the GamePad's slot, %dx%d at %d,%d", slot.width, slot.height, slot.x, slot.y);
        else
            logLine("chat: the GamePad's video slot off, %s", m_pip.why());
    }
    // The box goes on before the image with the hole, and off before the mirror's image.
    if (m_pip.shown() && !m_pipBox) {
        m_pipBox = true;
        m_pipRect = slot;
        m_screen.setVideoBox(false, { slot.x, slot.y, slot.width, slot.height });
    }
    if (show != m_chatShown) {
        m_chatShown = show;
        if (!show && m_pipBox) {
            m_pipBox = false;
            m_screen.setVideoBox(false, { });
        }
        m_screen.setPageRect(false, show ? Present::Rect { } : Present::kWholeScreen);
        logLine("chat: GamePad %s", show ? "shows the chat screen, the page and video off it" : "mirrors the TV again");
        if (!show) {
            clearOverlay(false);
            return;
        }
        m_chatDrawnMode = GamePadChat::Mode::Off;
    }
    bool video = m_pip.shown() && !m_chat.mirror();
    if (!show || (m_chat.changes() == m_chatDrawn && m_chat.mode() == m_chatDrawnMode && video == m_chatDrawnVideo))
        return;
    if (m_chat.mode() == m_chatDrawnMode && video == m_chatDrawnVideo && now - m_chatDrawnAt < (m_chat.pressAnimating() ? 16 : m_chat.scroll().dragging() || m_chat.scrollBarFading() ? 33 : 100))
        return;
    m_chatDrawn = m_chat.changes();
    m_chatDrawnMode = m_chat.mode();
    m_chatDrawnVideo = video;
    m_chatDrawnAt = now;
    m_screen.lockOverlay(false);
    drawChatScreen(m_screen.overlayPixels(false), m_screen.overlayStride(false), m_chat, video);
    m_screen.unlockOverlay(false, { 0, 0, kGamePadWidth, kGamePadHeight });
    // The box goes off once the image covers the slot again, and moves once the image has the new hole.
    if (!m_pip.shown() && m_pipBox) {
        m_pipBox = false;
        m_screen.setVideoBox(false, { });
    }
    if (m_pipBox && (slot.x != m_pipRect.x || slot.y != m_pipRect.y || slot.width != m_pipRect.width || slot.height != m_pipRect.height)) {
        m_pipRect = slot;
        m_screen.setVideoBox(false, { slot.x, slot.y, slot.width, slot.height });
        logLine("chat: the stream's video moved to %dx%d at %d,%d", slot.width, slot.height, slot.x, slot.y);
    }
    // A slow draw shows in the log, once every 10 s at most.
    double spent = nowMs() - now;
    if (spent > 20 && now - m_chatSlowAt > 10000) {
        m_chatSlowAt = now;
        logLine("chat: a draw took %.0f ms, %u lines, scrolled %.0f px", spent, static_cast<unsigned>(m_chat.log().size()), m_chat.scroll().offset());
    }
}

} // namespace

// WEBKIT_CURL_VERBOSE=1 sends curl's account of each request to the system log, and a JSC_ name
// sets one of JavaScriptCore's options. Each line goes in the log, a secret's value as its length.
void readEnvironment()
{
    wiiu_env_read((std::string(kDataDir) + "/env.txt").c_str());
}

EngineThread::EngineThread(Present::Screen& screen, Present::GamePadInput& input, Biscotti::App& app)
    : m_screen(screen)
    , m_input(input)
    , m_app(app)
{
}

EngineThread::~EngineThread()
{
    // A thread still running keeps its stack.
    if (stop())
        free(m_stack);
}

bool EngineThread::start()
{
    m_stack = memalign(16, kStackSize);
    if (!m_stack)
        return false;
    // An 8 MiB stack, since layout and script go deeper than the main thread's stack allows, and a
    // step under the main thread on its core. Cafe OS doesn't time-slice threads of the same
    // priority, so the main thread still gets in to answer HOME and put a frame up at every vsync.
    // Core 1 and 17 in the placement table's ENGINE row.
    int core = 1, priority = 17;
    wiiu_thread_place("ENGINE", &core, &priority);
    m_started = OSCreateThread(&m_thread, threadMain, 0, reinterpret_cast<char*>(this), static_cast<uint8_t*>(m_stack) + kStackSize,
        kStackSize, priority, static_cast<OSThreadAttributes>(wiiu_thread_affinity(core)));
    if (!m_started)
        return false;
    OSSetThreadName(&m_thread, "engine");
    OSResumeThread(&m_thread);
    return true;
}

// The exit's wait for window.wiiu.community's threads, taken out of the engine's kStopMs.
constexpr unsigned kCommunityStopMs = 1500;

// Stops the community posts' threads before the engine thread goes, and answers how long it took.
static unsigned stopCommunity()
{
    OSTime start = OSGetSystemTime();
    bool ended = Biscotti::stopCommunity(kCommunityStopMs);
    auto ms = static_cast<unsigned>(OSTicksToMilliseconds(OSGetSystemTime() - start));
    logLine("exit: community threads %s in %u ms", ended ? "ended" : "still in the library, left to the process's end", ms);
    return ms < kCommunityStopMs ? ms : kCommunityStopMs;
}

bool EngineThread::stop()
{
    if (m_abandoned)
        return false;
    if (!m_started)
        return true;
    // Community posts stop first, so none is in the library while the page goes, and the engine's
    // wait gets what's left of kStopMs.
    unsigned communityMs = stopCommunity();
    m_quitting = true;
    if (!Present::joinHolding(m_thread, kStopMs - communityMs, Present::kExitHoldMs - communityMs, "engine thread")) {
        m_abandoned = true;
        return false;
    }
    m_started = false;
    return true;
}

int EngineThread::threadMain(int, const char** argv)
{
    // argv is the EngineThread that start() handed OSCreateThread.
    auto* thread = static_cast<EngineThread*>(const_cast<void*>(static_cast<const void*>(argv)));
    Session session(thread->m_screen, thread->m_input, thread->m_app, thread->m_quitting, thread->m_videoSource);
    session.run();
    return 0;
}

} // namespace TwitchTV
