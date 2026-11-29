// The Miiverse post text (PostText.h): the sentence for a stream, VOD and clip, the fallback with no
// channel, and a long name cut to the 200 UTF-16 unit limit.

#include "PostText.h"

#include <cstdio>
#include <string>

using namespace TwitchTV;

static int failures;

static void check(bool ok, const char* name, const std::string& detail = { })
{
    if (!ok) {
        ++failures;
        printf("FAIL %s%s%s\n", name, detail.empty() ? "" : ": ", detail.c_str());
    }
}

static std::string repeat(const std::string& part, size_t count)
{
    std::string out;
    for (size_t i = 0; i < count; ++i)
        out += part;
    return out;
}

int main()
{
    const std::string grin = "\xF0\x9F\x98\x80";
    check(utf16Units("abc") == 3 && utf16Units("\xC3\xA9") == 1 && utf16Units("\xE2\x82\xAC") == 1 && utf16Units(grin) == 2, "units are UTF-16 units");
    check(cutToUnits("a" + grin, 2) == "a", "a cut never splits a pair");

    check(postText("Ninja", "stream") == "I'm watching Ninja's stream on Twitch right now.", "a live channel");
    check(postText("xQc", "VOD") == "I'm watching xQc's VOD on Twitch right now.", "a VOD");
    check(postText("Shroud", "clip") == "I'm watching Shroud's clip on Twitch right now.", "a clip");
    check(postText("Dallas", "stream") == "I'm watching Dallas's stream on Twitch right now.", "a name ending in s keeps 's");
    check(postText("", "clip") == "I'm watching a clip on Twitch right now.", "an empty name falls back");
    check(postText("  \n ", "VOD") == "I'm watching a VOD on Twitch right now.", "a blank name falls back");
    check(postText("\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", "stream") == "I'm watching \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E's stream on Twitch right now.", "a CJK name");
    check(utf16Units(postText(repeat("C", 25), "stream")) < kPostTextUnits, "a 25 character name fits whole");
    for (const std::string kind : { "stream", "VOD", "clip" }) {
        for (const std::string& name : { repeat("n", 300), repeat(grin, 150), "a" + repeat(grin, 150) }) {
            std::string text = postText(name, kind);
            check(utf16Units(text) <= kPostTextUnits, "a long name is at most 200 units", std::to_string(utf16Units(text)));
            check(text.find("\xE2\x80\xA6's " + kind + " on Twitch right now.") != std::string::npos, "a cut name ends in an ellipsis", text);
        }
    }

    printf("%s\n", failures ? "post-text-test: FAILED" : "post-text-test: ok");
    return failures ? 1 : 0;
}
