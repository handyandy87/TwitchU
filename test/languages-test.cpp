// twitchLanguages' table for every console language and region, its en-US fallback for anything
// else, the Accept-Language line it makes, and that EngineThread.cpp hands the console's tags to the
// engine right after initialize, before the page's first request.
//
//   make agent-test

#include "Languages.h"

#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

using namespace TwitchTV;

static int failures = 0;

static void check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok)
        ++failures;
}

// What stock WTF's LanguageUnix.cpp makes of an LC_CTYPE when no app sets languages: "C" for
// devkitPPC newlib's starting "C.UTF-8". The engine's own mapping gives en-US there.
static std::string engineDefault(std::string locale)
{
    if (locale.empty() || locale == "C" || locale == "POSIX")
        return "en-US";
    for (auto& c : locale)
        c = c == '_' ? '-' : c;
    return locale.substr(0, locale.find('.'));
}

// Every tag that came back with all eight of Home's shelf titles from Twitch's GraphQL, alone or
// in the pair it was sent in.
static const std::set<std::string> kAnswered = { "en-US", "en", "en-GB", "es-MX", "es", "es-ES", "pt-BR", "pt", "pt-PT", "fr-FR",
    "fr-CA", "fr", "ja-JP", "ja", "de-DE", "de", "it", "nl", "ko-KR", "ko", "ru", "zh-TW", "zh-CN", "zh" };

static bool onlyAnswered(const std::vector<std::string>& tags)
{
    if (tags.empty())
        return false;
    for (auto& tag : tags) {
        if (!kAnswered.count(tag))
            return false;
    }
    return true;
}

static bool is(const std::vector<std::string>& tags, std::vector<std::string> expected)
{
    return tags == expected;
}

int main(int argc, char** argv)
{
    auto tags = twitchLanguages();
    check(tags.size() == 2 && tags[0] == "en-US" && tags[1] == "en", "the fallback is US English, then English");

    // Every pair the table holds.
    check(is(twitchLanguages("en", "US"), { "en-US", "en" }), "US English");
    check(is(twitchLanguages("es", "US"), { "es-MX", "es" }), "US Spanish is Mexican Spanish");
    check(is(twitchLanguages("pt", "US"), { "pt-BR", "pt" }), "US Portuguese is Brazilian");
    check(is(twitchLanguages("fr", "US"), { "fr-CA", "fr" }), "US French is Canadian");
    check(is(twitchLanguages("ja", "JP"), { "ja-JP", "ja" }), "Japanese");
    check(is(twitchLanguages("en", "EU"), { "en-GB", "en" }), "EU English is British");
    for (const char* plain : { "fr", "de", "es", "it", "nl", "pt", "ru", "zh", "ko" })
        check(is(twitchLanguages(plain, "EU"), { plain }), (std::string("EU ") + plain + " alone").c_str());

    // Every console language on every region, and on the regions a console can't report.
    const char* languages[] = { "ja", "en", "fr", "de", "it", "es", "zh", "ko", "nl", "pt", "ru" };
    const char* regions[] = { "US", "EU", "JP", "", "us", "CN", "KR", "TW", "XX" };
    int pairs = 0;
    int answered = 0;
    for (const char* region : regions) {
        for (const char* language : languages) {
            auto got = twitchLanguages(language, region);
            ++pairs;
            answered += onlyAnswered(got);
            bool listed = false;
            for (auto& entry : languageTable())
                listed = listed || (std::string(entry.region) == region && std::string(entry.language) == language);
            if (!listed && got != twitchLanguages())
                check(false, (std::string("unlisted ") + language + "/" + region + " falls back").c_str());
        }
    }
    check(answered == pairs, "every language and region gives only tags Twitch answered");

    // Not in the table: other languages, wrong case, the engine's C, empty and garbage.
    const char* odd[][2] = { { "", "" }, { "", "US" }, { "en", "" }, { "ja", "US" }, { "ja", "EU" }, { "en", "JP" }, { "fr", "JP" },
        { "de", "US" }, { "zh", "US" }, { "EN", "US" }, { "en", "us" }, { "en-US", "US" }, { "C", "US" }, { "C.UTF-8", "" },
        { "xx", "EU" }, { "en ", "US" }, { " en", "US" }, { "en;q=0.9", "US" }, { "en, xx", "US" }, { "fr", "EU, xx" }, { "*", "EU" } };
    for (auto& pair : odd) {
        auto got = twitchLanguages(pair[0], pair[1]);
        check(got == twitchLanguages() && onlyAnswered(got),
            (std::string("'") + pair[0] + "' on '" + pair[1] + "' falls back to en-US, en").c_str());
    }
    std::string withNul("en\0xx", 5);
    check(twitchLanguages(withNul, "US") == twitchLanguages(), "a language with a NUL in it falls back");

    // The table itself: only answered tags, each entry's first tag set, no pair twice.
    std::set<std::string> seen;
    bool tableOk = true;
    for (auto& entry : languageTable()) {
        tableOk = tableOk && entry.tags[0] && kAnswered.count(entry.tags[0]) && (!entry.tags[1] || kAnswered.count(entry.tags[1]));
        tableOk = tableOk && seen.insert(std::string(entry.region) + "/" + entry.language).second;
    }
    check(tableOk, "the table holds only answered tags, once per pair");

    check(languagesLine(tags) == "en-US, en", "the Accept-Language line is en-US, en");
    check(languagesLine({ "en-US" }) == "en-US", "one tag has no comma");
    check(languagesLine({}).empty(), "no tags, no line");
    check(engineDefault("C.UTF-8") == "C", "stock WTF makes C of C.UTF-8");
    check(tags[0] != engineDefault("C.UTF-8"), "the app's first tag isn't stock WTF's C");

    if (argc < 2) {
        printf("FAIL no EngineThread.cpp given\n");
        return 1;
    }
    std::ifstream file(argv[1]);
    std::stringstream text;
    text << file.rdbuf();
    std::string source = text.str();
    size_t initialize = source.find("Biscotti::initialize(");
    size_t set = source.find("Biscotti::setLanguages(languages)");
    size_t read = source.find("twitchLanguages(console.language, console.region)");
    size_t load = source.find(".load(");
    check(!source.empty(), "EngineThread.cpp read");
    check(set != std::string::npos, "EngineThread.cpp sets the languages");
    check(read != std::string::npos && read < set, "from the console's language and region");
    check(set != std::string::npos && initialize != std::string::npos && set > initialize, "after Biscotti::initialize");
    check(set != std::string::npos && (load == std::string::npos || set < load), "before the page loads");
    check(source.find("logWarning(\"languages %s: console language %s, region %s\"") != std::string::npos,
        "the log says which languages, at the default level");

    printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
