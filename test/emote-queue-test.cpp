// The emote loader's scheduling on the Mac, in simulated time: EmoteFetchQueue's kinds, its
// cancel, the connection count and the warm-up budget, against a CDN that answers each request in
// 1.4 s and charges 1.0 s for every connection it has to open.

#include "EmoteCache.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace TwitchTV;
using Kind = EmoteFetchQueue::Kind;
using Result = EmoteFetchQueue::Result;

static int failures = 0;

static void check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", name);
    if (!ok)
        ++failures;
}

static constexpr double kLatency = 1400;
static constexpr double kHandshake = 1000;
static constexpr double kCardRead = 40;

struct Sim {
    EmoteFetchQueue queue;
    EmoteBurst seen;
    // On the card.
    std::set<std::string> card;
    // Connections kept idle, at most this many.
    size_t idle { 0 };
    size_t idleMost { 6 };
    bool reuse { true };
    unsigned handshakes { 0 };
    unsigned fetches { 0 };
    // When each picture reached memory.
    std::map<std::string, double> arrived;
    // The ids fetched from the CDN, in start order, with their start times.
    std::vector<std::pair<std::string, double>> started;
    unsigned long warmBytesPer { 8 * 1024 };
    double now { 0 };

    struct Job {
        double end;
        std::string id;
        Kind kind;
        bool fromCard;
        bool connected;
    };
    std::vector<Job> jobs;

    explicit Sim(size_t inFlight = EmoteFetchQueue::kInFlight)
        : queue(inFlight)
    {
    }

    void ask(const std::vector<std::string>& ids, Kind kind)
    {
        queue.beginPass();
        for (auto& id : ids) {
            if (queue.want(id, now, kind) && kind != Kind::Warm)
                seen.ask(now);
        }
        if (kind == Kind::Picker)
            queue.endPass();
    }

    void start()
    {
        std::string id;
        while (queue.next(now, id)) {
            Kind kind = queue.inFlightKind(id);
            seen.started(queue.inFlight());
            if (card.count(id)) {
                if (kind == Kind::Warm) {
                    // Already there: nothing to fetch.
                    queue.finished(id, Result::Done, now);
                    continue;
                }
                jobs.push_back({ now + kCardRead, id, kind, true, false });
                continue;
            }
            bool connected = false;
            double took = kLatency;
            if (!reuse || !idle) {
                took += kHandshake;
                ++handshakes;
                connected = true;
            } else
                --idle;
            ++fetches;
            started.emplace_back(id, now);
            jobs.push_back({ now + took, id, kind, false, connected });
        }
    }

    // Runs to time `until`, finishing jobs in order.
    void run(double until)
    {
        start();
        while (!jobs.empty()) {
            auto first = std::min_element(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) { return a.end < b.end; });
            if (first->end > until)
                break;
            Job job = *first;
            jobs.erase(first);
            now = job.end;
            if (!job.fromCard) {
                if (idle < idleMost && reuse)
                    ++idle;
                card.insert(job.id);
            }
            bool keep = queue.inFlightKind(job.id) != Kind::Warm;
            queue.finished(job.id, Result::Done, now);
            if (keep) {
                arrived[job.id] = now;
                seen.ended(now, true, job.fromCard, job.connected, false);
            } else {
                seen.connections += 0;
                warmBytes += warmBytesPer;
                if (warmBytes >= EmoteFetchQueue::kWarmBytes)
                    queue.dropWarm();
            }
            start();
        }
        now = until;
    }
    unsigned long warmBytes { 0 };
    double doneAt(const std::vector<std::string>& ids) const
    {
        double last = 0;
        for (auto& id : ids) {
            auto at = arrived.find(id);
            if (at == arrived.end())
                return -1;
            last = std::max(last, at->second);
        }
        return last;
    }
};

static std::vector<std::string> range(int from, int to)
{
    std::vector<std::string> ids;
    for (int n = from; n < to; ++n)
        ids.push_back("e" + std::to_string(n));
    return ids;
}

// 105 tiles with 56 on the card: the first 24 are the visible ones, and 5 of them are not on the card.
static void fillCard(Sim& sim)
{
    int onCard = 0;
    for (int n = 0; n < 105 && onCard < 56; ++n) {
        bool visibleMiss = n < 24 && n % 5 == 3;
        if (n < 24 ? !visibleMiss : (n % 2 == 0 || n > 70)) {
            sim.card.insert("e" + std::to_string(n));
            ++onCard;
        }
    }
}

int main()
{
    auto all = range(0, 105);
    auto visible = range(0, 24);

    // The same fill the console log shows, under the old rules: four in flight, every tile asked as
    // it is drawn, newest asked first.
    {
        Sim old(4);
        fillCard(old);
        old.ask(all, Kind::Chat);
        old.run(200000);
        printf("old: visible 24 in %.0f ms, all 105 in %.0f ms, %u handshakes\n", old.doneAt(visible), old.doneAt(all), old.handshakes);
    }

    {
        Sim sim;
        fillCard(sim);
        size_t misses = 0;
        for (auto& id : visible)
            misses += !sim.card.count(id);
        check(sim.card.size() == 56 && misses == 5, "the fill has 56 tiles on the card, 5 of the visible 24 not");
        sim.ask(visible, Kind::Picker);
        sim.ask(all, Kind::Picker);
        sim.run(200000);
        double v = sim.doneAt(visible);
        double a = sim.doneAt(all);
        printf("new: visible 24 in %.0f ms, all 105 in %.0f ms, %u handshakes, in flight max %u\n", v, a, sim.handshakes, sim.seen.inFlightMost);
        check(v > 0 && v < 3000, "the visible 24 are in under 3 s");
        check(a > 0 && a < 20000, "all 105 are in under 20 s");
        check(sim.seen.inFlightMost == EmoteFetchQueue::kInFlight, "six fetches in flight at most");
        check(sim.handshakes <= EmoteFetchQueue::kInFlight, "connections are opened once per slot and then reused");
        check(sim.fetches == 49, "the 49 pictures not on the card are fetched once each");
        double firstVisible = 1e9;
        for (auto& id : visible)
            firstVisible = std::min(firstVisible, sim.arrived[id]);
        check(sim.seen.firstMs >= 0 && sim.seen.firstMs <= kCardRead + 1, "the first tile is a card read, 40 ms");
        (void)firstVisible;
    }

    // Without reuse every CDN picture pays the handshake.
    {
        Sim sim;
        sim.reuse = false;
        fillCard(sim);
        sim.ask(all, Kind::Picker);
        sim.run(200000);
        check(sim.handshakes == 49, "without reuse each of the 49 opens a connection");
    }

    // Visible first: the draw order is the fetch order, top left first.
    {
        Sim sim;
        sim.ask(range(0, 56), Kind::Picker);
        sim.run(200000);
        bool ordered = true;
        for (size_t n = 1; n < sim.started.size(); ++n)
            ordered = ordered && sim.started[n].second >= sim.started[n - 1].second;
        check(sim.started.size() == 56 && sim.started[0].first == "e0" && sim.started[5].first == "e5" && sim.started[6].first == "e6" && ordered,
            "tiles start in the order they were drawn");
        check(sim.arrived["e5"] < sim.arrived["e55"], "and the top row is in before the bottom one");
    }

    // A message's emote goes ahead of the picker's tiles, and a warm picture goes behind both.
    {
        Sim sim;
        sim.ask(range(1000, 1010), Kind::Warm);
        sim.ask(range(0, 20), Kind::Picker);
        sim.ask({ "chat1" }, Kind::Chat);
        std::string id;
        std::vector<std::string> order;
        while (sim.queue.next(0, id))
            order.push_back(id);
        check(order.size() == 6 && order[0] == "chat1" && order[1] == "e0" && order[5] == "e4", "a chat picture, then the picker's, ahead of the warm ones");
        sim.queue.finished("chat1", Result::Done, 0);
        check(sim.queue.next(0, id) && id == "e5", "a freed slot goes to the next tile and not a warm picture");
    }

    // Warm pictures take two slots at most, so the other four are free for a tile that scrolls in.
    {
        Sim sim;
        sim.ask(range(1000, 1160), Kind::Warm);
        sim.start();
        check(sim.queue.inFlight() == EmoteFetchQueue::kWarmInFlight, "a warm-up alone runs on two slots");
        sim.ask(range(0, 4), Kind::Picker);
        sim.start();
        check(sim.queue.inFlight() == 6, "and tiles asked meanwhile start at once");
        sim.run(200000);
        check(sim.warmBytes <= EmoteFetchQueue::kWarmBytes + sim.warmBytesPer && sim.warmBytes >= EmoteFetchQueue::kWarmBytes,
            "the warm-up stops at 1 MiB written");
        check(sim.queue.warmPending() == 0 && sim.queue.waiting() == 0, "and leaves nothing waiting");
        check(sim.queue.want("e1", sim.now, Kind::Picker) == false, "a tile that arrived stays done");
        check(sim.queue.want("1000", sim.now, Kind::Picker) && sim.queue.waiting() == 1, "a warmed picture is still asked for when it is drawn");
    }

    // A warm picture that is asked for while it is in flight becomes the tile.
    {
        EmoteFetchQueue queue;
        queue.want("w", 0, Kind::Warm);
        std::string id;
        queue.next(0, id);
        check(queue.inFlightKind("w") == Kind::Warm && queue.want("w", 0, Kind::Picker) && queue.inFlightKind("w") == Kind::Picker,
            "a picker ask for a warm fetch in flight makes it a tile's");
        queue.finished("w", Result::Done, 1);
        check(!queue.want("w", 2, Kind::Picker), "and it is done when it ends");
    }

    // One still waiting becomes the tile too, ahead of the warm ones asked before it.
    {
        EmoteFetchQueue queue;
        for (const char* id : { "w1", "w2", "w3" })
            queue.want(id, 0, Kind::Warm);
        check(queue.warmPending() == 3 && queue.seenPending() == 0, "a warm-up counts as nothing on screen");
        check(queue.want("w3", 0, Kind::Picker) && queue.waiting() == 3, "a picker ask for a waiting warm picture is new, with no second entry");
        check(queue.warmPending() == 2 && queue.seenPending() == 1, "and it counts as on screen from then");
        check(!queue.want("w3", 0, Kind::Warm) && queue.seenPending() == 1, "a warm ask doesn't turn it back");
        std::string id;
        check(queue.next(0, id) && id == "w3", "it starts first");
    }

    // Scrolling cancels what has not started.
    {
        Sim sim;
        sim.ask(range(0, 56), Kind::Picker);
        sim.run(2500);
        size_t startedBefore = sim.started.size();
        sim.ask(range(56, 112), Kind::Picker);
        check(sim.queue.waiting() == 56, "a scroll drops the tiles that left the view from the queue");
        sim.run(200000);
        std::set<std::string> late;
        for (size_t n = startedBefore; n < sim.started.size(); ++n)
            late.insert(sim.started[n].first);
        bool none = true;
        for (auto& id : range(0, 56))
            none = none && !late.count(id);
        check(none && sim.started.size() == startedBefore + 56, "none of them is fetched afterwards, and the new row is");
        check(sim.queue.inFlight() == 0, "the ones in flight finish");
        sim.ask({ }, Kind::Picker);
        check(sim.queue.waiting() == 0, "a picker that closes drops every tile it asked for");
    }

    // A chat picture stays when the picker moves on.
    {
        EmoteFetchQueue queue;
        queue.want("m", 0, Kind::Chat);
        queue.want("t", 0, Kind::Picker);
        queue.beginPass();
        check(queue.endPass() == 1 && queue.waiting() == 1, "a chat picture isn't the picker's to drop");
    }

    // 300 waiting at most, and the least wanted go first.
    {
        EmoteFetchQueue queue;
        for (int n = 0; n < 200; ++n)
            queue.want("w" + std::to_string(n), 0, Kind::Warm);
        for (int n = 0; n < 150; ++n)
            queue.want("c" + std::to_string(n), 0, Kind::Chat);
        std::string id;
        check(queue.waiting() == 300 && queue.next(0, id) && id == "c149", "past 300 the warm ones go before the chat ones");
    }

    // The card's size.
    {
        SizedLru<char> files(500);
        for (int n = 0; n < 498; ++n)
            files.put("f" + std::to_string(n), 0, 1);
        files.putLeast("w1", 0, 1);
        files.putLeast("w2", 0, 1);
        auto dropped = files.putLeast("w3", 0, 1);
        check(files.count() == 500 && dropped.size() == 1 && dropped[0] == "w3" && files.has("f0"), "a warm file on a full card is the one that doesn't fit");
        files.find("w1");
        auto gone = files.put("used", 0, 1);
        check(gone.size() == 1 && gone[0] == "w2" && files.has("w1"), "a warm file that was used counts as used, and the unused one goes first");
        auto gone2 = files.put("used2", 0, 1);
        check(gone2.size() == 1 && gone2[0] == "f0", "then the oldest used");
    }

    // The burst's numbers.
    {
        EmoteBurst burst;
        burst.ask(1000);
        burst.ask(1000);
        burst.started(2);
        burst.ended(1040, true, true, false, false);
        burst.ended(2500, true, false, true, false, 4096);
        check(burst.asked == 2 && burst.card == 1 && burst.network == 1 && burst.connections == 1 && burst.inFlightMost == 2 && burst.firstMs == 40
                && burst.lastMs == 1500 && burst.bytes == 4096,
            "a burst counts what asked, came from the card and the CDN, and when");
    }

    // What's given up or cooling stays bounded however many ids a long run sees.
    {
        EmoteFetchQueue queue;
        std::string id;
        size_t most = 0;
        for (size_t n = 0; n < EmoteFetchQueue::kGaveUpMost + 500; ++n) {
            queue.want("g" + std::to_string(n), 0);
            while (queue.next(0, id))
                queue.finished(id, Result::GiveUp, 0);
            most = std::max(most, queue.gaveUpCount());
        }
        check(most <= EmoteFetchQueue::kGaveUpMost, "given-up ids are capped");
        check(queue.want("g0", 0), "a given-up id forgotten by the cap is asked again");

        EmoteFetchQueue cooling;
        double now = 0;
        for (size_t n = 0; n <= EmoteFetchQueue::kGaveUpMost; ++n) {
            std::string key = "c" + std::to_string(n);
            cooling.want(key, now);
            for (int tries = 0; tries < EmoteFetchQueue::kTries; ++tries) {
                now += 10000;
                while (cooling.next(now, id))
                    cooling.finished(id, Result::TryAgain, now);
            }
        }
        check(cooling.gaveUpCount() < EmoteFetchQueue::kGaveUpMost, "cooling ids whose wait is over go once there are many");
    }

    printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
