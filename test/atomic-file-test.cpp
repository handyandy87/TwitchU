// AtomicFile.h: a save keeps the old file until the new one is in place, a card that won't rename
// over a file still ends with the new bytes, a failed rename leaves something readable, and
// SaveRetry keeps a failed save unsaved and tries again.
//
//   make chat-test

#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

// Calls to the C library's FILE functions from this program while a check watches. These stand in
// front of the Mac's own, so AtomicFile.h's calls land here too.
static bool watching = false;
static int stdioCalls = 0;

template<typename Function>
static Function real(const char* name)
{
    return reinterpret_cast<Function>(dlsym(RTLD_NEXT, name));
}

extern "C" FILE* fopen(const char* path, const char* mode)
{
    stdioCalls += watching;
    static auto next = real<FILE* (*)(const char*, const char*)>("fopen");
    return next(path, mode);
}

extern "C" int fclose(FILE* file)
{
    stdioCalls += watching;
    static auto next = real<int (*)(FILE*)>("fclose");
    return next(file);
}

extern "C" size_t fread(void* buffer, size_t size, size_t count, FILE* file)
{
    stdioCalls += watching;
    static auto next = real<size_t (*)(void*, size_t, size_t, FILE*)>("fread");
    return next(buffer, size, count, file);
}

extern "C" size_t fwrite(const void* buffer, size_t size, size_t count, FILE* file)
{
    stdioCalls += watching;
    static auto next = real<size_t (*)(const void*, size_t, size_t, FILE*)>("fwrite");
    return next(buffer, size, count, file);
}

// 0: the Mac's own rename. 1: refuse to rename over a file, like the console's card. 2: always fail.
static int renameMode = 0;

static bool exists(const char* path)
{
    struct stat info;
    return stat(path, &info) == 0;
}

static int testRename(const char* from, const char* to)
{
    if (renameMode == 2 || (renameMode == 1 && exists(to)))
        return -1;
    return ::rename(from, to);
}

#define PRESENT_CARD_RENAME testRename
#include "AtomicFile.h"
#include "EmoteGrid.h"
#include "ReplacementFiles.h"

using namespace TwitchTV;

static int failures = 0;

static void check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok)
        ++failures;
}

static std::string readAll(const std::string& path)
{
    std::string text;
    if (FILE* file = fopen(path.c_str(), "rb")) {
        char buffer[256];
        size_t got;
        while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0)
            text.append(buffer, got);
        fclose(file);
    }
    return text;
}

static void writes(const std::string& folder)
{
    std::string path = folder + "/recent.txt";
    std::string part = path + ".part";

    renameMode = 0;
    check(writeFileAtomic(path, "old"), "a first save works");
    check(writeFileAtomic(path, "new") && readAll(path) == "new" && !exists(part.c_str()), "a rename over the old file puts the new one in place");

    renameMode = 1;
    check(writeFileAtomic(path, "card") && readAll(path) == "card" && !exists(part.c_str()), "a card that won't rename over a file still ends with the new one");

    renameMode = 2;
    bool ok = writeFileAtomic(path, "lost");
    std::string read = readAll(atomicReadPath(path));
    check(!ok, "a failed rename says so");
    check(read == "card" || read == "lost", "after a failed rename the old or the new bytes still read back");

    renameMode = 0;
    check(writeFileAtomic(path, "again") && readAll(atomicReadPath(path)) == "again" && !exists(part.c_str()), "the next save puts it back in place");
    ::remove(path.c_str());
    ::remove(part.c_str());
}

// newlib's fclose holds the lock every fopen takes through the card's flush and close, so the
// saves and reads here stay off FILE*.
static void noStdio(const std::string& folder)
{
    std::string path = folder + "/stdio.txt";
    renameMode = 1;
    watching = true;
    stdioCalls = 0;
    bool wrote = writeFileAtomic(path, "first") && writeFileAtomic(path, "second");
    std::string read = atomicReadPath(path);
    char buffer[16];
    ssize_t whole = readFileUpTo(path, buffer, sizeof(buffer));
    std::string got(buffer, whole > 0 ? whole : 0);
    ssize_t cut = readFileUpTo(path, buffer, 3);
    std::string first(buffer, cut > 0 ? cut : 0);
    ssize_t missing = readFileUpTo(folder + "/none.txt", buffer, sizeof(buffer));
    std::string big(100000, 'x');
    big[99999] = 'y';
    std::vector<char> bigBack(big.size() + 1);
    bool bigOk = writeFileAtomic(path, big) && readFileUpTo(path, bigBack.data(), bigBack.size()) == static_cast<ssize_t>(big.size())
        && std::string(bigBack.data(), big.size()) == big;
    watching = false;
    check(wrote && read == path && readAll(path) == big, "the saves land with a card that won't rename over a file");
    check(whole == 6 && got == "second", "a read gets the whole file");
    check(cut == 3 && first == "sec", "a read stops at its most");
    check(missing == -1, "a missing file reads as -1");
    check(bigOk, "a file past 64 KiB reads back whole");
    check(stdioCalls == 0, "saves, reads and the read path take no FILE* call");
    if (stdioCalls)
        printf("     (%d FILE* calls)\n", stdioCalls);
    renameMode = 0;
    ::remove(path.c_str());
}

static void retries()
{
    SaveRetry save;
    check(!save.due(0, 0), "nothing changed, nothing to save");
    check(save.due(1, 0), "a change is due");
    save.wrote(1, false, 100);
    check(save.due(1, 100 + SaveRetry::kRetryMs - 1) == false, "a failed save waits before trying again");
    check(save.due(1, 100 + SaveRetry::kRetryMs), "a failed save stays unsaved and is tried again");
    save.wrote(1, true, 6000);
    check(!save.due(1, 7000), "a saved change isn't written again");
    check(save.due(2, 6001), "the next change is due at once");
}

static void startup(const std::string& folder)
{
    std::string path = folder + "/emote-recent.txt";
    std::string part = path + ".part";
    auto put = [&](const std::string& text) {
        FILE* file = fopen(part.c_str(), "wb");
        check(file, "the recent-emotes replacement opens");
        if (file) {
            fwrite(text.data(), 1, text.size(), file);
            fclose(file);
        }
    };
    put("25\tKappa\n1902\tKeepo\n");
    check(Biscotti::recoverAndPurgeReplacementFiles(folder, { "emote-recent.txt.part" }) == 0, "startup preserves the only recent-emotes copy");
    EmoteRecent recent;
    recent.read(readAll(atomicReadPath(path)));
    check(recent.list().size() == 2 && recent.list()[0].id == "25" && recent.list()[1].id == "1902", "recovered recent emotes reach the picker");
    put("stale");
    check(Biscotti::recoverAndPurgeReplacementFiles(folder, { "emote-recent.txt.part" }) == 1 && !exists(part.c_str()) && readAll(path) == "25\tKappa\n1902\tKeepo\n",
        "startup removes a superseded list and keeps the canonical bytes");
    unlink(path.c_str());
    put("garbage");
    check(Biscotti::recoverAndPurgeReplacementFiles(folder, { "emote-recent.txt.part" }) == 0 && readAll(atomicReadPath(path)) == "garbage",
        "startup retains replacement-only bytes for the list parser");
    recent.read(readAll(atomicReadPath(path)));
    check(recent.list().empty(), "the recent-emotes parser rejects garbage");
    unlink(path.c_str());
    put("25\tKappa\n");
    chmod(folder.c_str(), 0500);
    check(Biscotti::recoverAndPurgeReplacementFiles(folder, { "emote-recent.txt.part" }) == 0 && exists(part.c_str()) && readAll(atomicReadPath(path)) == "25\tKappa\n",
        "a failed promotion leaves the list's read fallback intact");
    chmod(folder.c_str(), 0700);
    unlink(part.c_str());
}

int main()
{
    std::string folder = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/atomic-file-test-XXXXXX";
    if (!mkdtemp(folder.data())) {
        printf("FAIL no temp folder\n");
        return 1;
    }
    writes(folder);
    noStdio(folder);
    retries();
    startup(folder);
    rmdir(folder.c_str());
    printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
