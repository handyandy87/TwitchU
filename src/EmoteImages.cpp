// EmoteImages.h on the console: EmoteFetchQueue under one lock, a Media::Thread for each fetch slot
// with its own CurlFetcher on the shared connection pool, the card's files by EmoteWork.h and
// EmoteFiles.h with the writes left to the SD writer, and cairo surfaces made on the engine thread.

#include "EmoteImages.h"

#include "CurlFetcher.h"
#include "EmoteCache.h"
#include "EmoteFiles.h"
#include "EmoteWork.h"
#include "Thread.h"
#include "wiiucompat.h"

#include <cairo.h>
#include <coreinit/debug.h>
#include <coreinit/time.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <sys/stat.h>
#include <utility>
#include <vector>

namespace TwitchTV {

namespace {

double nowMs()
{
    return static_cast<double>(OSTicksToMicroseconds(OSGetSystemTime())) / 1000.0;
}

// A cairo surface the cache owns.
class Surface {
public:
    explicit Surface(cairo_surface_t* surface)
        : m_surface(surface)
    {
    }
    Surface(Surface&& other)
        : m_surface(std::exchange(other.m_surface, nullptr))
    {
    }
    Surface& operator=(Surface&& other)
    {
        std::swap(m_surface, other.m_surface);
        return *this;
    }
    ~Surface()
    {
        if (m_surface)
            cairo_surface_destroy(m_surface);
    }
    cairo_surface_t* get() const { return m_surface; }

private:
    cairo_surface_t* m_surface;
};

// Files waiting for the SD writer, by key, so a read in the meantime gets the bytes. Shared with
// the writer's jobs, which can run after the images are gone.
struct Pending {
    std::mutex lock;
    std::map<std::string, std::shared_ptr<const std::vector<uint8_t>>> bytes;
};

// The picture jobs' card time, written to the system log every 10 s while they run. The window
// starts with its first job, which puts a check on the writer for 10 s later, so a window with no
// job after it still gets its line, and the exit writes the last one when it has a picture in it.
struct CardTimes {
    static constexpr double kWindowMs = 10000;

    struct Counts {
        unsigned window { 0 };
        double since { 0 };
        unsigned writes { 0 };
        unsigned failed { 0 };
        unsigned removes { 0 };
        unsigned skipped { 0 };
        double open { 0 };
        double write { 0 };
        double close { 0 };
        double remove { 0 };
        double worstOpen { 0 };
        double worstWrite { 0 };
        double worstClose { 0 };
        double worstRemove { 0 };

        bool empty() const { return !writes && !failed && !removes && !skipped; }
    };
    std::mutex lock;
    Counts counts;
    unsigned windows { 0 };

    // Under lock. A new window's number goes in opened, for check().
    Counts& at(double now, unsigned& opened)
    {
        if (counts.empty()) {
            counts.window = opened = ++windows;
            counts.since = now;
        }
        return counts;
    }

    // The writer's check on a window 10 s after it opened. With the writer off it runs at once, and
    // then the window is left to the next job or the exit.
    static void check(void* window);

    static void checkLater(unsigned opened)
    {
        if (opened)
            wiiu_writer_call_after("emote picture times", static_cast<unsigned>(kWindowMs), check, reinterpret_cast<void*>(static_cast<uintptr_t>(opened)));
    }

    void wrote(const PictureWrite& times, double now)
    {
        unsigned opened = 0;
        {
            std::lock_guard<std::mutex> locker(lock);
            Counts& c = at(now, opened);
            if (!times.ok)
                ++c.failed;
            else
                add(c, times);
        }
        checkLater(opened);
    }

    static void add(Counts& c, const PictureWrite& times)
    {
        ++c.writes;
        c.open += times.openMs;
        c.write += times.writeMs;
        c.close += times.closeMs;
        c.worstOpen = std::max(c.worstOpen, times.openMs);
        c.worstWrite = std::max(c.worstWrite, times.writeMs);
        c.worstClose = std::max(c.worstClose, times.closeMs);
    }

    void removed(double ms, double now)
    {
        unsigned opened = 0;
        {
            std::lock_guard<std::mutex> locker(lock);
            Counts& c = at(now, opened);
            ++c.removes;
            c.remove += ms;
            c.worstRemove = std::max(c.worstRemove, ms);
        }
        checkLater(opened);
    }

    void skip(double now)
    {
        unsigned opened = 0;
        {
            std::lock_guard<std::mutex> locker(lock);
            ++at(now, opened).skipped;
        }
        checkLater(opened);
    }

    void reportIfDue(double now, unsigned queued)
    {
        report(now, queued, [&](const Counts& c) { return now - c.since >= kWindowMs; });
    }

    // The window still open, at the exit, when it has a picture written.
    void flush(double now, unsigned queued)
    {
        report(now, queued, [](const Counts& c) { return c.writes > 0; });
    }

    // The window open now, emptied and written out when due(it) says so.
    template<typename Due>
    void report(double now, unsigned queued, Due due)
    {
        Counts c;
        {
            std::lock_guard<std::mutex> locker(lock);
            if (counts.empty() || !due(counts))
                return;
            c = counts;
            counts = Counts { };
        }
        auto average = [](double total, unsigned count) { return count ? static_cast<unsigned>(total / count + 0.5) : 0u; };
        OSReport("writer: emote pictures, %u written in %u s (%u failed), average/worst ms open %u/%u, write %u/%u, close %u/%u, %u removed %u/%u, %u kept off the card with the queue deep, %u queued\n",
            c.writes, static_cast<unsigned>((now - c.since) / 1000), c.failed, average(c.open, c.writes), static_cast<unsigned>(c.worstOpen),
            average(c.write, c.writes), static_cast<unsigned>(c.worstWrite), average(c.close, c.writes), static_cast<unsigned>(c.worstClose),
            c.removes, average(c.remove, c.removes), static_cast<unsigned>(c.worstRemove), c.skipped, queued);
    }
};

CardTimes cardTimes;

// The picture files by EmoteFiles.h in the folder. Fetch threads only. A new file goes to the SD
// writer, so a fetch thread never waits on the card for it, and a removal queues behind it.
struct Card {
    // Past this many picture writes queued, a picture stays off the card and comes from the CDN the
    // next time, so pictures can't hold the writer's other jobs back for long.
    static constexpr unsigned kQueuedMost = 128;
    static std::atomic<unsigned> queued;

    std::string folder;
    std::shared_ptr<Pending> pending { std::make_shared<Pending>() };

    bool read(const std::string& id, std::vector<uint8_t>& bytes)
    {
        {
            std::lock_guard<std::mutex> locker(pending->lock);
            auto at = pending->bytes.find(id);
            if (at != pending->bytes.end()) {
                bytes = *at->second;
                return true;
            }
        }
        return readPicture(folder, id, bytes);
    }

    struct Job {
        std::string folder;
        std::string id;
        std::shared_ptr<Pending> pending;
        std::shared_ptr<const std::vector<uint8_t>> bytes;
    };

    static void writeJob(void* context)
    {
        std::unique_ptr<Job> job(static_cast<Job*>(context));
        PictureWrite times = writePicture(job->folder, job->id, packPicture(job->id, *job->bytes), nowMs);
        unsigned left = --queued;
        cardTimes.wrote(times, nowMs());
        {
            std::lock_guard<std::mutex> locker(job->pending->lock);
            auto at = job->pending->bytes.find(job->id);
            if (at != job->pending->bytes.end() && at->second == job->bytes)
                job->pending->bytes.erase(at);
        }
        cardTimes.reportIfDue(nowMs(), left);
    }

    static void removeJob(void* context)
    {
        std::unique_ptr<std::string> path(static_cast<std::string*>(context));
        double start = nowMs();
        ::remove(path->c_str());
        cardTimes.removed(nowMs() - start, nowMs());
        cardTimes.reportIfDue(nowMs(), queued);
    }

    bool write(const std::string& id, const std::vector<uint8_t>& bytes)
    {
        if (queued >= kQueuedMost) {
            cardTimes.skip(nowMs());
            return false;
        }
        auto copy = std::make_shared<const std::vector<uint8_t>>(bytes);
        {
            std::lock_guard<std::mutex> locker(pending->lock);
            pending->bytes[id] = copy;
        }
        auto* job = new Job { folder, id, pending, copy };
        ++queued;
        if (!wiiu_writer_call_droppable("emote picture", writeJob, job)) {
            --queued;
            delete job;
        }
        return true;
    }

    // By key, the way EmoteWork.h asks.
    void remove(const std::string& id)
    {
        {
            std::lock_guard<std::mutex> locker(pending->lock);
            pending->bytes.erase(id);
        }
        removeName(pictureName(id));
    }

    // By the file's name, the way the file LRU keeps them.
    void removeName(const std::string& name)
    {
        auto* job = new std::string(picturePath(folder, name));
        if (!wiiu_writer_call_droppable("emote picture", removeJob, job))
            delete job;
    }
};

std::atomic<unsigned> Card::queued { 0 };

void CardTimes::check(void* context)
{
    unsigned window = static_cast<unsigned>(reinterpret_cast<uintptr_t>(context));
    double now = nowMs();
    cardTimes.report(now, Card::queued, [&](const Counts& c) { return c.window == window && now - c.since >= kWindowMs / 2; });
}

// The old layout's folder going in turns on the SD writer, the first 30 s after the start so the
// first pictures and pages don't share the card with it. One for the life of the process, so a
// turn dropped at exit leaves nothing to free.
OldPictureCleanup* oldCleanup;
double oldCleanupStart;
double oldCleanupWorst;

void oldCleanupTurn(void*)
{
    if (wiiu_writer_stopping())
        return;
    double start = nowMs();
    bool more = oldCleanup->turn(nowMs);
    oldCleanupWorst = std::max(oldCleanupWorst, nowMs() - start);
    cardTimes.reportIfDue(nowMs(), Card::queued);
    if (more) {
        wiiu_writer_call_as("emote cleanup", oldCleanupTurn, nullptr);
        return;
    }
    if (oldCleanup->removed() || oldCleanup->folderRemoved())
        OSReport("writer: old emote picture folder, %u files removed, folder %s, in %u s, worst turn %u ms\n", oldCleanup->removed(),
            oldCleanup->folderRemoved() ? "removed" : "kept", static_cast<unsigned>((nowMs() - oldCleanupStart) / 1000),
            static_cast<unsigned>(oldCleanupWorst));
}

void startOldCleanup(const std::string& folder)
{
    if (oldCleanup || folder.empty())
        return;
    oldCleanup = new OldPictureCleanup(folder);
    oldCleanupStart = nowMs() + 30000;
    wiiu_writer_call_after("emote cleanup", 30000, oldCleanupTurn, nullptr);
}

struct Done {
    std::string id;
    EmoteTile tile;
};

class Images {
public:
    explicit Images(EmoteImages::Options options)
        : m_options(std::move(options))
        , m_card { m_options.folder }
        , m_queue(std::min<size_t>(std::max<size_t>(m_options.fetches, 1), 8))
    {
    }

    ~Images() { stop(); }

    bool start()
    {
        mkdir(m_options.folder.c_str(), 0777);
        startOldCleanup(m_options.oldFolder);
        Media::CurlFetcher::Options fetch;
        fetch.caFile = m_options.caFile;
        fetch.userAgent = m_options.userAgent;
        fetch.connectSeconds = 10;
        fetch.stallSeconds = 10;
        fetch.totalSeconds = 20;
        fetch.maxBody = kEmotePngMostBytes;
        // The threads take connections from the shared pool, so a cold start pays one handshake to a host
        // and then one for each thread that runs beside it.
        fetch.pool = true;
        size_t started = 0;
        for (size_t n = 0; n < m_queue.inFlightMost(); ++n) {
            m_fetchers.push_back(std::make_unique<Media::CurlFetcher>(fetch));
            m_threads.push_back(std::make_unique<Media::Thread>());
            Media::CurlFetcher* fetcher = m_fetchers.back().get();
            bool first = n == 0;
            if (m_threads.back()->start(256 * 1024, [this, fetcher, first] { run(*fetcher, first); }, Media::placed("PROBE"), "Emote fetch"))
                ++started;
        }
        say("emotes: " + std::to_string(started) + " fetch threads, pictures on the card in " + m_options.folder
            + (m_options.warm ? ", warm-up on" : ", warm-up off (TWITCH_EMOTE_WARM=0)"));
        return started > 0;
    }

    void stop()
    {
        {
            std::lock_guard<std::mutex> locker(m_lock);
            m_quit = true;
        }
        m_stopFetch = true;
        m_wake.notify_all();
        m_threads.clear();
        m_fetchers.clear();
        m_tiles.clear();
        cardTimes.flush(nowMs(), Card::queued);
    }

    // url is empty for an emote, whose URL comes from its id.
    cairo_surface_t* get(const std::string& id, const std::string& url, EmoteFetchQueue::Kind kind)
    {
        if (Surface* surface = m_tiles.find(id))
            return surface->get();
        // An emote's id names its file and its URL, so only a plain one is asked for.
        if (url.empty() && !emoteIdOk(id))
            return nullptr;
        bool asked;
        {
            std::lock_guard<std::mutex> locker(m_lock);
            if (!url.empty())
                m_urls[id] = url;
            asked = m_queue.want(id, nowMs(), kind);
            if (asked)
                m_seen.ask(nowMs());
            m_counts.asked += asked;
        }
        if (asked)
            m_wake.notify_one();
        return nullptr;
    }

    void beginPicker()
    {
        std::lock_guard<std::mutex> locker(m_lock);
        m_queue.beginPass();
    }

    void endPicker()
    {
        std::lock_guard<std::mutex> locker(m_lock);
        m_scrolledAway += static_cast<unsigned>(m_queue.endPass());
    }

    void warm(const std::vector<std::string>& ids, bool replace)
    {
        if (!m_options.warm)
            return;
        unsigned asked = 0;
        unsigned onCard = 0;
        {
            std::lock_guard<std::mutex> locker(m_lock);
            if (replace) {
                m_queue.dropWarm();
                m_warmAsked = 0;
                m_warmBytes = 0;
            }
            for (auto& id : ids) {
                if (m_warmAsked >= EmoteFetchQueue::kWarmMost || m_warmBytes >= EmoteFetchQueue::kWarmBytes)
                    break;
                if (!emoteIdOk(id) || m_tiles.has(id))
                    continue;
                // The card has it: nothing to fetch, and the picker reads it when it is drawn.
                if (m_files.has(pictureName(id))) {
                    ++onCard;
                    continue;
                }
                if (m_queue.want(id, nowMs(), EmoteFetchQueue::Kind::Warm)) {
                    ++m_warmAsked;
                    ++asked;
                    m_warm.ask(nowMs());
                }
            }
        }
        if (asked)
            m_wake.notify_all();
        say("emotes: warm-up asked for " + std::to_string(asked) + ", " + std::to_string(onCard) + " already on the card");
    }

    bool take()
    {
        std::vector<Done> done;
        std::vector<std::string> gone;
        {
            std::lock_guard<std::mutex> locker(m_lock);
            done.swap(m_done);
        }
        for (auto& picture : done) {
            cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, picture.tile.width, picture.tile.height);
            // No surface: the id leaves the queue's done ones, so it's asked for again.
            if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
                cairo_surface_destroy(surface);
                gone.push_back(picture.id);
                continue;
            }
            cairo_surface_flush(surface);
            auto* row = cairo_image_surface_get_data(surface);
            int stride = cairo_image_surface_get_stride(surface);
            for (int y = 0; y < picture.tile.height; ++y, row += stride)
                memcpy(row, picture.tile.pixels.data() + static_cast<size_t>(y) * picture.tile.width, picture.tile.width * sizeof(uint32_t));
            cairo_surface_mark_dirty(surface);
            size_t bytes = static_cast<size_t>(stride) * picture.tile.height;
            for (auto& key : m_tiles.put(picture.id, Surface(surface), bytes))
                gone.push_back(key);
            ++m_counts.loaded;
        }
        std::string summary;
        std::string warmed;
        {
            std::lock_guard<std::mutex> locker(m_lock);
            for (auto& key : gone) {
                m_queue.forget(key);
                m_urls.erase(key);
            }
            if (m_seen.active() && !m_queue.seenPending()) {
                char line[360];
                snprintf(line, sizeof(line),
                    "emotes: %u asked, filled in %.0f ms (card %u, CDN %u, gave up %u), memory %u KiB in %u tiles, in flight max %u, connections opened %u, first visible tile %.0f ms, all visible %.0f ms, %u scrolled away",
                    m_seen.asked, nowMs() - m_seen.startMs, m_seen.card, m_seen.network, m_seen.gaveUp,
                    static_cast<unsigned>(m_tiles.size() / 1024), static_cast<unsigned>(m_tiles.count()), m_seen.inFlightMost,
                    m_seen.connections, m_seen.firstMs < 0 ? 0.0 : m_seen.firstMs, m_seen.lastMs, m_scrolledAway);
                summary = line;
                m_seen.reset();
                m_scrolledAway = 0;
            }
            if (m_warm.active() && !m_queue.warmPending()) {
                char line[260];
                snprintf(line, sizeof(line),
                    "emotes: warm-up done, %u asked, %u fetched to the card (%u KiB), %u there already, %u gave up, in flight max %u, connections opened %u, in %.0f ms",
                    m_warm.asked, m_warm.network, static_cast<unsigned>(m_warm.bytes / 1024), m_warm.card, m_warm.gaveUp, m_warm.inFlightMost,
                    m_warm.connections, m_warm.lastMs);
                warmed = line;
                m_warm.reset();
            }
        }
        if (!summary.empty())
            say(summary);
        if (!warmed.empty())
            say(warmed);
        return !done.empty();
    }

    EmoteImages::Counts counts()
    {
        std::lock_guard<std::mutex> locker(m_lock);
        return m_counts;
    }

private:
    void say(const std::string& line)
    {
        if (m_options.log)
            m_options.log(line);
    }

    // The card's files, oldest first, into the file LRU by name, and any past its cap off the card.
    // A stat a file, so stop() is checked at each one and the exit's join doesn't wait for the rest.
    void listCard()
    {
        auto start = nowMs();
        bool listed = false;
        auto files = listPictures(m_options.folder, [this] { return m_stopFetch.load(); }, &listed);
        if (m_stopFetch) {
            say("emotes: card listing stopped for the exit after " + std::to_string(files.size()) + " pictures, "
                + std::to_string(static_cast<unsigned>(nowMs() - start)) + " ms");
            return;
        }
        std::sort(files.begin(), files.end());
        std::vector<std::string> gone;
        {
            std::lock_guard<std::mutex> locker(m_lock);
            for (auto& file : files) {
                for (auto& name : m_files.put(file.second, 0, 1))
                    gone.push_back(name);
            }
            m_listed = listed;
        }
        for (auto& name : gone)
            m_card.removeName(name);
        say("emotes: " + std::to_string(files.size()) + " pictures on the card" + (gone.empty() ? "" : ", " + std::to_string(gone.size()) + " over the cap removed")
            + ", listed in " + std::to_string(static_cast<unsigned>(nowMs() - start)) + " ms");
    }

    void run(Media::CurlFetcher& fetcher, bool first)
    {
        if (first)
            listCard();
        while (true) {
            std::string id;
            std::string url;
            bool warmOnly = false;
            bool onCard = true;
            {
                std::unique_lock<std::mutex> locker(m_lock);
                // A wait for a try again has a time on it, so the wait has one too.
                while (!m_quit && !m_queue.next(nowMs(), id))
                    m_wake.wait_for(locker, std::chrono::milliseconds(500));
                if (m_quit)
                    return;
                m_seen.started(m_queue.inFlight());
                m_warm.started(m_queue.inFlight());
                auto found = m_urls.find(id);
                url = found != m_urls.end() ? found->second : emoteImageURL(id);
                warmOnly = m_queue.inFlightKind(id) == EmoteFetchQueue::Kind::Warm;
                // The card has it since it was asked for: nothing to bring in.
                if (warmOnly && m_files.has(pictureName(id))) {
                    m_queue.finished(id, EmoteFetchQueue::Result::Done, nowMs());
                    m_warm.ended(nowMs(), true, true, false, false);
                    continue;
                }
                onCard = !m_listed || m_files.has(pictureName(id));
            }
            EmoteLoad load = loadPicture(id, url, fetcher, m_card, m_stopFetch, onCard);
            std::vector<std::string> gone;
            std::string why;
            {
                std::lock_guard<std::mutex> locker(m_lock);
                // A tile asked for while it was a warm-up's becomes the tile's.
                bool warm = m_queue.inFlightKind(id) == EmoteFetchQueue::Kind::Warm;
                EmoteBurst& burst = warm ? m_warm : m_seen;
                bool done = load.result == EmoteFetchQueue::Result::Done;
                bool gave = false;
                m_queue.finished(id, load.result, nowMs());
                if (done) {
                    if (!warm)
                        m_done.push_back(Done { id, std::move(load.tile) });
                    if (load.wrote)
                        gone = warm ? m_files.putLeast(pictureName(id), 0, 1) : m_files.put(pictureName(id), 0, 1);
                    else if (!warm)
                        m_files.find(pictureName(id));
                    // Fetched, not written, so a warm-up whose writes the queue keeps off the card
                    // still stops at its limit.
                    if (warm) {
                        m_warmBytes += load.fetchedBytes;
                        if (m_warmBytes >= EmoteFetchQueue::kWarmBytes)
                            m_queue.dropWarm();
                    }
                } else if (m_queue.gaveUp(id)) {
                    gave = true;
                    m_urls.erase(id);
                    ++m_counts.failed;
                    if (m_givenUpLines < 20) {
                        ++m_givenUpLines;
                        why = "emotes: gave up on " + id + ", " + load.why;
                    }
                }
                burst.ended(nowMs(), done, load.fromCard, load.newConnection, gave, load.wroteBytes);
            }
            for (auto& name : gone)
                m_card.removeName(name);
            if (!why.empty())
                say(why);
        }
    }

    EmoteImages::Options m_options;
    Card m_card;
    std::vector<std::unique_ptr<Media::CurlFetcher>> m_fetchers;
    std::vector<std::unique_ptr<Media::Thread>> m_threads;
    std::atomic<bool> m_stopFetch { false };
    // Engine thread only.
    SizedLru<Surface> m_tiles { EmoteImages::kMemoryBytes };
    // Under m_lock.
    std::mutex m_lock;
    std::condition_variable m_wake;
    bool m_quit { false };
    EmoteFetchQueue m_queue;
    // Every picture on the card or on its way there by file name, once m_listed: a key whose name it
    // doesn't have isn't looked for on the card.
    SizedLru<char> m_files { EmoteImages::kCardFiles };
    bool m_listed { false };
    // Channel pictures' URLs by key.
    std::map<std::string, std::string> m_urls;
    std::vector<Done> m_done;
    EmoteBurst m_seen;
    EmoteBurst m_warm;
    unsigned m_scrolledAway { 0 };
    size_t m_warmAsked { 0 };
    unsigned long m_warmBytes { 0 };
    unsigned m_givenUpLines { 0 };
    EmoteImages::Counts m_counts;
};

std::unique_ptr<Images> images;

} // namespace

bool EmoteImages::start(Options options)
{
    images = std::make_unique<Images>(std::move(options));
    if (images->start())
        return true;
    images.reset();
    return false;
}

void EmoteImages::stop()
{
    images.reset();
}

bool EmoteImages::take()
{
    return images && images->take();
}

cairo_surface_t* EmoteImages::get(const std::string& id)
{
    return images ? images->get(id, { }, EmoteFetchQueue::Kind::Chat) : nullptr;
}

cairo_surface_t* EmoteImages::tile(const std::string& id)
{
    return images ? images->get(id, { }, EmoteFetchQueue::Kind::Picker) : nullptr;
}

void EmoteImages::beginPicker()
{
    if (images)
        images->beginPicker();
}

void EmoteImages::endPicker()
{
    if (images)
        images->endPicker();
}

void EmoteImages::warm(const std::vector<std::string>& ids, bool replace)
{
    if (images)
        images->warm(ids, replace);
}

EmoteImages::Counts EmoteImages::counts()
{
    return images ? images->counts() : Counts { };
}

cairo_surface_t* EmoteImages::picture(const std::string& key, const std::string& url)
{
    return images && !url.empty() ? images->get(key, url, EmoteFetchQueue::Kind::Chat) : nullptr;
}

} // namespace TwitchTV
