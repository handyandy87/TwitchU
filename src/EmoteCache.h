// The emote pictures' bookkeeping, with no console calls so the Mac can test it: an LRU capped by
// size, used for the decoded tiles in memory (bytes) and for the picture files on the SD card (one
// each), and the queue that decides which picture to fetch next.

#pragma once

#include <cstddef>
#include <iterator>
#include <list>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace TwitchTV {

// Values by key, least recently used dropped first once their sizes add up past the cap. A value
// bigger than the cap on its own isn't kept.
template<typename Value>
class SizedLru {
public:
    explicit SizedLru(size_t cap)
        : m_cap(cap)
    {
    }

    size_t size() const { return m_total; }
    size_t count() const { return m_map.size(); }
    size_t cap() const { return m_cap; }
    bool has(const std::string& key) const { return m_map.count(key); }

    // The value, now the most recent, or null.
    Value* find(const std::string& key)
    {
        auto at = m_map.find(key);
        if (at == m_map.end())
            return nullptr;
        m_order.splice(m_order.begin(), m_order, at->second);
        return &at->second->value;
    }

    // Puts value in as the most recent, in place of any under key. The keys that went to make room
    // come back, oldest first.
    std::vector<std::string> put(const std::string& key, Value value, size_t size)
    {
        std::vector<std::string> dropped;
        remove(key);
        if (size > m_cap) {
            dropped.push_back(key);
            return dropped;
        }
        m_order.push_front(Entry { key, std::move(value), size });
        m_map[key] = m_order.begin();
        m_total += size;
        while (m_total > m_cap) {
            Entry& last = m_order.back();
            dropped.push_back(last.key);
            m_total -= last.size;
            m_map.erase(last.key);
            m_order.pop_back();
        }
        return dropped;
    }

    // Puts value in as the least recent, in place of any under key, and returns the keys that went
    // to make room. A full cache drops the new one first, so it never pushes out one in use.
    std::vector<std::string> putLeast(const std::string& key, Value value, size_t size)
    {
        std::vector<std::string> dropped;
        remove(key);
        if (size > m_cap || m_total + size > m_cap) {
            dropped.push_back(key);
            return dropped;
        }
        m_order.push_back(Entry { key, std::move(value), size });
        m_map[key] = std::prev(m_order.end());
        m_total += size;
        return dropped;
    }

    bool remove(const std::string& key)
    {
        auto at = m_map.find(key);
        if (at == m_map.end())
            return false;
        m_total -= at->second->size;
        m_order.erase(at->second);
        m_map.erase(at);
        return true;
    }

    void clear()
    {
        m_order.clear();
        m_map.clear();
        m_total = 0;
    }

private:
    struct Entry {
        std::string key;
        Value value;
        size_t size;
    };
    size_t m_cap;
    size_t m_total { 0 };
    std::list<Entry> m_order;
    std::unordered_map<std::string, typename std::list<Entry>::iterator> m_map;
};

// Which pictures to fetch, in three kinds. Chat is a picture in a message or a badge, newest asked
// first. Picker is a tile the picker is drawing, in the order they were drawn, and a tile that stops
// being drawn leaves the queue at endPass(). Warm is a picture only the card is to get ahead of
// time, after the other two and on at most kWarmInFlight of the slots. At most inFlightMost() are
// out at once. A failure that can pass (no answer, a 5xx, a 429) is tried again after a wait,
// kTries in all, and once those are spent the picture is left alone for kCoolMs, so a network that
// was down for a few seconds doesn't blank it for the run. One that can't pass (a 404, a picture
// that doesn't decode) isn't asked again this run. Times are in ms. Not thread safe: the caller
// locks.
class EmoteFetchQueue {
public:
    // Fetches in flight when nothing says otherwise.
    static constexpr size_t kInFlight = 6;
    // Of those, at most this many for warm pictures.
    static constexpr size_t kWarmInFlight = 2;
    static constexpr int kTries = 3;
    // Waits before the second and third tries.
    static constexpr double kRetryMs[] = { 2000, 8000 };
    // Past this many waiting, the oldest asked is forgotten; it's asked again when it's seen again.
    static constexpr size_t kMostWaiting = 300;
    // How long a picture whose tries all failed is left alone.
    static constexpr double kCoolMs = 60000;
    // What a warm-up asks for and writes to the card, per channel.
    static constexpr size_t kWarmMost = 160;
    static constexpr size_t kWarmBytes = 1024 * 1024;
    // Ids kept as given up or cooling. Past this many the given-up ones are forgotten, and asked for
    // again when they're seen again, and the cooling ones whose wait is over go.
    static constexpr size_t kGaveUpMost = 1000;

    enum class Kind {
        Chat,
        Picker,
        Warm,
    };

    enum class Result {
        Done,
        TryAgain,
        GiveUp,
    };

    explicit EmoteFetchQueue(size_t inFlightMost = kInFlight)
        : m_most(inFlightMost < 1 ? 1 : inFlightMost)
    {
    }

    size_t inFlightMost() const { return m_most; }
    size_t inFlight() const { return m_inFlight.size(); }
    size_t waiting() const { return m_waiting.size(); }
    // Counts of the Chat and Picker pictures waiting or in flight: what someone is looking at.
    size_t seenPending() const
    {
        size_t count = 0;
        for (auto& entry : m_waiting)
            count += entry.kind != Kind::Warm;
        for (auto& entry : m_inFlight)
            count += entry.second.kind != Kind::Warm;
        return count;
    }
    size_t warmPending() const
    {
        size_t count = 0;
        for (auto& entry : m_waiting)
            count += entry.kind == Kind::Warm;
        for (auto& entry : m_inFlight)
            count += entry.second.kind == Kind::Warm;
        return count;
    }
    bool gaveUp(const std::string& id) const { return m_gaveUp.count(id) || m_cooling.count(id); }
    size_t gaveUpCount() const { return m_gaveUp.size() + m_cooling.size(); }
    // The kind id is in flight as, or Warm when it isn't.
    Kind inFlightKind(const std::string& id) const
    {
        auto at = m_inFlight.find(id);
        return at == m_inFlight.end() ? Kind::Warm : at->second.kind;
    }

    // Asks for id at nowMs. False when it's waiting, in flight, done or given up already, or its
    // tries ran out less than kCoolMs ago. Without a time, those tries never come back. A Chat or
    // Picker ask for one waiting or in flight as Warm makes it that kind, and counts as new.
    bool want(const std::string& id, double nowMs = 0, Kind kind = Kind::Chat)
    {
        if (id.empty() || m_done.count(id) || m_gaveUp.count(id))
            return false;
        auto flying = m_inFlight.find(id);
        if (flying != m_inFlight.end()) {
            bool upgraded = flying->second.kind == Kind::Warm && kind != Kind::Warm;
            if (upgraded)
                flying->second.kind = kind;
            return upgraded;
        }
        auto cooling = m_cooling.find(id);
        if (cooling != m_cooling.end()) {
            if (nowMs < cooling->second)
                return false;
            m_cooling.erase(cooling);
        }
        for (auto at = m_waiting.begin(); at != m_waiting.end(); ++at) {
            if (at->id != id)
                continue;
            at->pass = m_pass;
            if (kind < at->kind) {
                at->kind = kind;
                at->order = ++m_order;
                return true;
            }
            // Seen again: a Chat one counts as the newest, keeping its tries and wait.
            if (kind == Kind::Chat && at->kind == Kind::Chat)
                at->order = ++m_order;
            return false;
        }
        m_waiting.push_back(Waiting { id, 0, 0, kind, ++m_order, m_pass });
        if (m_waiting.size() > kMostWaiting)
            dropOldest();
        return true;
    }

    // The next id to start at nowMs, which is then in flight, or false for none: the limit is out,
    // every waiting one is still in its wait, or the only ones left are Warm and kWarmInFlight of
    // those are out already.
    bool next(double nowMs, std::string& id)
    {
        if (m_inFlight.size() >= m_most)
            return false;
        size_t warmOut = 0;
        for (auto& entry : m_inFlight)
            warmOut += entry.second.kind == Kind::Warm;
        auto best = m_waiting.end();
        for (auto at = m_waiting.begin(); at != m_waiting.end(); ++at) {
            if (at->notBefore > nowMs || (at->kind == Kind::Warm && warmOut >= kWarmInFlight))
                continue;
            if (best == m_waiting.end() || before(*at, *best))
                best = at;
        }
        if (best == m_waiting.end())
            return false;
        id = best->id;
        m_inFlight[id] = Flying { best->tries + 1, best->kind };
        m_waiting.erase(best);
        return true;
    }

    // How id's fetch went. A Warm one that is done isn't recorded as done, since nothing is in
    // memory for it: the picker still has to ask for it.
    void finished(const std::string& id, Result result, double nowMs)
    {
        auto at = m_inFlight.find(id);
        if (at == m_inFlight.end())
            return;
        int tries = at->second.tries;
        Kind kind = at->second.kind;
        m_inFlight.erase(at);
        if (result == Result::Done) {
            if (kind != Kind::Warm)
                m_done.insert(id);
        } else if (result == Result::GiveUp) {
            if (m_gaveUp.size() >= kGaveUpMost)
                m_gaveUp.clear();
            m_gaveUp.insert(id);
        } else if (tries >= kTries) {
            if (m_cooling.size() >= kGaveUpMost) {
                for (auto at = m_cooling.begin(); at != m_cooling.end();)
                    at = at->second <= nowMs ? m_cooling.erase(at) : std::next(at);
            }
            m_cooling[id] = nowMs + kCoolMs;
        } else
            m_waiting.push_back(Waiting { id, tries, nowMs + kRetryMs[tries - 1], kind, ++m_order, m_pass });
    }

    // A picture that left the memory cache can be asked for again (it comes back from the card).
    void forget(const std::string& id) { m_done.erase(id); }

    // The picker is about to draw: whatever it asks for until endPass() is on screen.
    void beginPass() { ++m_pass; }
    // The Picker pictures waiting that the pass didn't ask for are dropped, and the count comes
    // back. The ones in flight finish, into the cache.
    size_t endPass()
    {
        size_t dropped = 0;
        for (auto at = m_waiting.begin(); at != m_waiting.end();) {
            if (at->kind == Kind::Picker && at->pass != m_pass) {
                at = m_waiting.erase(at);
                ++dropped;
            } else
                ++at;
        }
        return dropped;
    }

    // The Warm pictures waiting go, for another channel's. Returns how many.
    size_t dropWarm()
    {
        size_t dropped = 0;
        for (auto at = m_waiting.begin(); at != m_waiting.end();) {
            if (at->kind == Kind::Warm) {
                at = m_waiting.erase(at);
                ++dropped;
            } else
                ++at;
        }
        return dropped;
    }

private:
    struct Waiting {
        std::string id;
        int tries;
        double notBefore;
        Kind kind;
        // Ask order; the larger is the later.
        unsigned long order;
        unsigned long pass;
    };
    struct Flying {
        int tries;
        Kind kind;
    };

    // Whether a goes before b: the kind first, then Chat newest first and the others oldest first.
    static bool before(const Waiting& a, const Waiting& b)
    {
        if (a.kind != b.kind)
            return a.kind < b.kind;
        return a.kind == Kind::Chat ? a.order > b.order : a.order < b.order;
    }

    // The last in line goes: Warm before Picker before Chat, the least wanted first.
    void dropOldest()
    {
        auto worst = m_waiting.begin();
        for (auto at = m_waiting.begin(); at != m_waiting.end(); ++at) {
            if (at->kind > worst->kind || (at->kind == worst->kind && at->order < worst->order))
                worst = at;
        }
        m_waiting.erase(worst);
    }

    size_t m_most;
    unsigned long m_order { 0 };
    unsigned long m_pass { 0 };
    std::list<Waiting> m_waiting;
    std::unordered_map<std::string, Flying> m_inFlight;
    std::unordered_set<std::string> m_done;
    std::unordered_set<std::string> m_gaveUp;
    std::unordered_map<std::string, double> m_cooling;
};

// What one run of fetches did, for the log line that says it: from the first ask after the queue
// was empty to the last picture in. The caller says when each fetch starts and ends.
struct EmoteBurst {
    unsigned asked { 0 };
    unsigned card { 0 };
    unsigned network { 0 };
    unsigned gaveUp { 0 };
    unsigned connections { 0 };
    unsigned inFlightMost { 0 };
    unsigned long bytes { 0 };
    double startMs { 0 };
    double firstMs { -1 };
    double lastMs { 0 };

    bool active() const { return asked > 0; }

    void ask(double nowMs)
    {
        if (!asked)
            startMs = nowMs;
        ++asked;
    }
    void started(size_t inFlight)
    {
        if (inFlight > inFlightMost)
            inFlightMost = static_cast<unsigned>(inFlight);
    }
    // One fetch ended. fromCard when the card had it, newConnection when the fetch opened a connection
    // to the CDN, bytes what went on the card.
    void ended(double nowMs, bool done, bool fromCard, bool newConnection, bool gave, size_t wrote = 0)
    {
        connections += newConnection;
        bytes += wrote;
        if (done) {
            ++(fromCard ? card : network);
            if (firstMs < 0)
                firstMs = nowMs - startMs;
        }
        gaveUp += gave;
        lastMs = nowMs - startMs;
    }
    // Every picture is in, so the next ask starts a new run.
    void reset() { *this = EmoteBurst(); }
};

// How an HTTP answer counts for the queue: 200 with a picture that decodes is done, no answer, a
// 408, 429 or 5xx is worth another try, anything else isn't.
inline EmoteFetchQueue::Result fetchResult(int status, bool decoded)
{
    if (status == 200)
        return decoded ? EmoteFetchQueue::Result::Done : EmoteFetchQueue::Result::GiveUp;
    if (status == 0 || status == 408 || status == 429 || status >= 500)
        return EmoteFetchQueue::Result::TryAgain;
    return EmoteFetchQueue::Result::GiveUp;
}

} // namespace TwitchTV
