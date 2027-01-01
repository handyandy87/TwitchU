// EmoteFiles.h: a picture's 8.3 name, its file's key and length check, a write in place with no
// rename, the listing, and the old folder's cleanup a turn of 250 ms at most, in a temp folder.
//
//   make emote-test

#include "EmoteFiles.h"

#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <set>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

// rename() calls from this program, so a check can see a write made none.
static int renames = 0;

extern "C" int rename(const char* from, const char* to)
{
    ++renames;
    static auto next = reinterpret_cast<int (*)(const char*, const char*)>(dlsym(RTLD_NEXT, "rename"));
    return next(from, to);
}

using namespace TwitchTV;

static int failures = 0;

static void check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", name);
    if (!ok)
        ++failures;
}

static double fakeNow()
{
    static double now = 0;
    return now += 1;
}

static std::vector<std::string> names(const std::string& folder)
{
    std::vector<std::string> out;
    if (DIR* dir = opendir(folder.c_str())) {
        while (dirent* entry = readdir(dir)) {
            std::string name = entry->d_name;
            if (name != "." && name != "..")
                out.push_back(name);
        }
        closedir(dir);
    }
    return out;
}

static void put(const std::string& path, const std::vector<uint8_t>& bytes)
{
    FILE* file = fopen(path.c_str(), "wb");
    if (!file)
        return;
    fwrite(bytes.data(), 1, bytes.size(), file);
    fclose(file);
}

static std::vector<uint8_t> picture(size_t size, uint8_t seed)
{
    std::vector<uint8_t> bytes(size);
    for (size_t n = 0; n < size; ++n)
        bytes[n] = static_cast<uint8_t>(seed + n * 7);
    return bytes;
}

int main()
{
    std::string base = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/emote-files-test-XXXXXX";
    if (!mkdtemp(base.data())) {
        printf("FAIL no temp folder\n");
        return 1;
    }
    const std::string root = base;
    const std::string longId = "emotesv2_e3f1a2b4c5d64e7f8091a2b3c4d5e6f7";

    {
        std::string name = pictureName(longId);
        std::string file = name + ".PIC";
        check(name.size() == 8 && name.find_first_not_of("0123456789ABCDEF") == std::string::npos, "a picture's name is eight upper case hex digits");
        check(file.size() == 12, "a 41 character emote id gets an 8.3 file name");
        check(pictureName(longId) == name && pictureName("25") != name, "the name follows the key");
        check(pictureName("25") == "88F291A0" && pictureName("a") == "E40C292C", "the names are the ones already on people's cards");
        check(pictureNameOf(file) == name, "a listing's name reads back");
        std::string lower = file;
        for (auto& c : lower)
            c = static_cast<char>(tolower(c));
        check(pictureNameOf(lower) == name, "a lower case 8.3 name reads back too");
        check(pictureNameOf("25.png").empty() && pictureNameOf(name + ".PNG").empty() && pictureNameOf("0A1B2C3G.PIC").empty()
                && pictureNameOf(name + ".PIC.part").empty(),
            "an old .png, another extension, a non-hex name and a .part aren't pictures");
    }

    {
        auto bytes = picture(1600, 3);
        auto file = packPicture(longId, bytes);
        std::vector<uint8_t> out;
        check(file.size() == 4 + 1 + longId.size() + 4 + bytes.size(), "a file is the magic, the key, the length and the picture");
        check(unpackPicture(longId, file.data(), file.size(), out) && out == bytes, "it reads back for its key");
        check(!unpackPicture("25", file.data(), file.size(), out), "another key sharing the name reads as nothing");
        check(!unpackPicture(longId, file.data(), file.size() - 1, out), "a file one byte short reads as nothing");
        auto longer = file;
        longer.push_back(0);
        check(!unpackPicture(longId, longer.data(), longer.size(), out), "a file with a byte too many reads as nothing");
        auto bad = file;
        bad[0] = 'X';
        check(!unpackPicture(longId, bad.data(), bad.size(), out), "a file without the magic reads as nothing");
        check(packPicture(longId, { }).size() == 4 + 1 + longId.size() + 4 && !unpackPicture(longId, packPicture(longId, { }).data(), 4 + 1 + longId.size() + 4, out),
            "an empty picture reads as nothing");
        check(packPicture("", bytes).empty() && packPicture(longId, picture(kEmotePngMostBytes + 1, 1)).empty(), "no key or a picture too big makes no file");
    }

    {
        std::string folder = root + "/pictures";
        mkdir(folder.c_str(), 0777);
        auto first = picture(1500, 1);
        renames = 0;
        PictureWrite wrote = writePicture(folder, longId, packPicture(longId, first), fakeNow);
        auto inFolder = names(folder);
        check(wrote.ok && inFolder.size() == 1 && inFolder[0] == pictureName(longId) + ".PIC", "a write leaves one 8.3 file and no .part");
        check(renames == 0, "a write makes no rename");
        check(wrote.openMs == 1 && wrote.writeMs == 1 && wrote.closeMs == 1, "the open, the write and the close are timed apart");
        std::vector<uint8_t> out;
        check(readPicture(folder, longId, out) && out == first, "the picture reads back");
        auto second = picture(900, 9);
        check(writePicture(folder, longId, packPicture(longId, second), fakeNow).ok && readPicture(folder, longId, out) && out == second,
            "a second write replaces it, shorter as well");
        check(!readPicture(folder, "25", out) && out.empty(), "a key with no file reads as nothing");

        // A write cut short: the file is there with part of its bytes.
        auto file = packPicture(longId, first);
        file.resize(file.size() / 2);
        put(picturePath(folder, pictureName(longId)), file);
        check(!readPicture(folder, longId, out), "a file cut short reads as nothing, so the picture is fetched again");
        check(writePicture(folder, longId, packPicture(longId, first), fakeNow).ok && readPicture(folder, longId, out) && out == first,
            "and the fetched one written over it reads back");

        // Two keys on one name: the second's file is under the first's name.
        put(picturePath(folder, pictureName(longId)), packPicture("someone_else", first));
        check(!readPicture(folder, longId, out), "another key's file under the same name reads as nothing");

        check(!writePicture(root + "/missing", longId, packPicture(longId, first), fakeNow).ok, "a write to a folder that isn't there fails");
        check(!writePicture(folder, longId, { }, fakeNow).ok, "an empty file isn't written");
    }

    {
        std::string folder = root + "/listed";
        mkdir(folder.c_str(), 0777);
        std::set<std::string> keys = { "25", "306112", longId };
        for (auto& key : keys)
            writePicture(folder, key, packPicture(key, picture(100, 2)), fakeNow);
        put(folder + "/25.png", picture(10, 1));
        put(folder + "/junk.txt", picture(10, 1));
        bool listed = false;
        auto files = listPictures(folder, [] { return false; }, &listed);
        std::set<std::string> found;
        for (auto& file : files)
            found.insert(file.second);
        std::set<std::string> wanted;
        for (auto& key : keys)
            wanted.insert(pictureName(key));
        check(listed && found == wanted, "the listing has each picture by name and nothing else");
        int asked = 0;
        auto some = listPictures(folder, [&] { return ++asked > 1; });
        check(some.size() <= 1, "a stop ends the listing early");
        listPictures(root + "/missing", [] { return false; }, &listed);
        check(!listed, "a folder that isn't there isn't listed");
    }

    {
        std::string folder = root + "/emotes";
        mkdir(folder.c_str(), 0777);
        const int kFiles = 75;
        for (int n = 0; n < kFiles; ++n)
            put(folder + "/emotesv2_" + std::to_string(1000 + n) + "abcdef0123456789abcdef01.png", picture(50, 1));
        put(folder + "/emotesv2_99.png.part", picture(50, 1));
        // A card whose every call takes 10 ms: a turn fits up to 25 of them.
        double clock = 0;
        double step = 10;
        auto now = [&] { return clock += step; };
        OldPictureCleanup cleanup(folder);
        int turns = 0;
        size_t mostGone = 0;
        size_t before = names(folder).size();
        while (cleanup.turn(now) && turns < 1000) {
            ++turns;
            size_t left = names(folder).size();
            mostGone = std::max(mostGone, before - left);
            before = left;
        }
        struct stat info { };
        check(cleanup.removed() == kFiles + 1 && cleanup.folderRemoved() && ::stat(folder.c_str(), &info) != 0,
            "the old folder's pictures and .part go, then the folder");
        check(mostGone > 2 && mostGone <= OldPictureCleanup::kTurnMs / step, "a turn on a fast card removes as many as fit in 250 ms");
        check(turns < 1000 && turns >= (kFiles + 1) / 25, "it takes a turn for every 25 files and a few listings");
        check(!cleanup.turn(now), "a finished cleanup does nothing more");
        OldPictureCleanup none(root + "/never-there");
        check(!none.turn(now) && none.removed() == 0 && !none.folderRemoved(), "no old folder: the first turn ends it");

        // A card whose every call takes 300 ms, the old folder's remove on the console: one call a
        // turn, listing included, and it still finishes.
        mkdir(folder.c_str(), 0777);
        for (int n = 0; n < 10; ++n)
            put(folder + "/emotesv2_" + std::to_string(2000 + n) + "abcdef0123456789abcdef01.png", picture(50, 1));
        step = 300;
        OldPictureCleanup slow(folder);
        turns = 0;
        mostGone = 0;
        double worst = 0;
        before = names(folder).size();
        while (turns < 1000) {
            double start = clock;
            bool more = slow.turn(now);
            worst = std::max(worst, clock - start - step);
            if (!more)
                break;
            ++turns;
            size_t left = names(folder).size();
            mostGone = std::max(mostGone, before - left);
            before = left;
        }
        check(slow.removed() == 10 && slow.folderRemoved() && mostGone == 1, "a slow card gets one remove a turn and the folder still goes");
        check(worst <= step, "a slow card's turn is one call long");
        step = 1;

        // A folder in it with a file inside won't go by remove().
        std::string stuck = root + "/stuck";
        mkdir(stuck.c_str(), 0777);
        mkdir((stuck + "/inner").c_str(), 0777);
        put(stuck + "/inner/kept", picture(5, 1));
        put(stuck + "/a.png", picture(5, 1));
        OldPictureCleanup stuckCleanup(stuck);
        int stuckTurns = 0;
        while (stuckCleanup.turn(now) && stuckTurns < 100)
            ++stuckTurns;
        check(stuckTurns < 100 && stuckCleanup.removed() == 1 && !stuckCleanup.folderRemoved(), "a name the card won't remove ends the cleanup instead of looping");
    }

    std::string command = "rm -rf '" + root + "'";
    if (system(command.c_str()) != 0)
        printf("note: %s left behind\n", root.c_str());
    printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
