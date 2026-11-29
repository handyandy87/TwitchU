// The card's picture files: one per key in one folder, each named by eight hex digits and .PIC, an
// 8.3 name, so the folder holds one entry for it. A FAT folder is a list that every create, open and
// rename reads through, and a long name takes a slot for every 13 characters plus one.
//
// A file is "TWP1", the key's length in one byte, the key, the picture's length as 4 bytes
// big-endian, then the picture. It's written in place with no temporary name and no rename, and a
// read takes it only when the key and the length match, so a write cut short or two keys on one name
// read as nothing there and the picture is fetched again.
//
// The older layout, one long-named .png and its .part per key in emotes/, goes in turns on the SD
// writer by OldPictureCleanup. POSIX calls only, so the Mac tests run all of it in a temp folder.

#pragma once

#include "AtomicFile.h"
#include "EmotePng.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <utility>
#include <vector>

namespace TwitchTV {

constexpr char kPictureMagic[4] = { 'T', 'W', 'P', '1' };
constexpr size_t kPictureKeyMost = 255;
constexpr size_t kPictureHeadMost = sizeof(kPictureMagic) + 1 + kPictureKeyMost + 4;

// The file's name, without .PIC: FNV-1a of the key in upper case hex.
inline std::string pictureName(const std::string& key)
{
    uint32_t hash = 2166136261u;
    for (char c : key)
        hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
    char name[9];
    snprintf(name, sizeof(name), "%08X", static_cast<unsigned>(hash));
    return name;
}

inline std::string picturePath(const std::string& folder, const std::string& name)
{
    return folder + "/" + name + ".PIC";
}

// The name a listing's entry stands for, or empty for anything else. A card can hand an 8.3 name
// back in lower case, so either is taken.
inline std::string pictureNameOf(const std::string& entry)
{
    if (entry.size() != 12 || entry[8] != '.')
        return { };
    std::string name;
    for (size_t n = 0; n < 8; ++n) {
        char c = entry[n];
        if (c >= 'a' && c <= 'f')
            c = static_cast<char>(c - 'a' + 'A');
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')))
            return { };
        name += c;
    }
    for (size_t n = 0; n < 3; ++n) {
        char c = entry[9 + n];
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
        if (c != "PIC"[n])
            return { };
    }
    return name;
}

inline std::vector<uint8_t> packPicture(const std::string& key, const std::vector<uint8_t>& bytes)
{
    std::vector<uint8_t> file;
    if (key.empty() || key.size() > kPictureKeyMost || bytes.size() > kEmotePngMostBytes)
        return file;
    file.reserve(sizeof(kPictureMagic) + 1 + key.size() + 4 + bytes.size());
    file.insert(file.end(), kPictureMagic, kPictureMagic + sizeof(kPictureMagic));
    file.push_back(static_cast<uint8_t>(key.size()));
    file.insert(file.end(), key.begin(), key.end());
    uint32_t size = static_cast<uint32_t>(bytes.size());
    for (int shift = 24; shift >= 0; shift -= 8)
        file.push_back(static_cast<uint8_t>(size >> shift));
    file.insert(file.end(), bytes.begin(), bytes.end());
    return file;
}

// The picture in file when it's key's and whole.
inline bool unpackPicture(const std::string& key, const uint8_t* file, size_t size, std::vector<uint8_t>& bytes)
{
    size_t head = sizeof(kPictureMagic) + 1 + key.size() + 4;
    if (key.empty() || size < head || memcmp(file, kPictureMagic, sizeof(kPictureMagic)) || file[4] != key.size()
        || memcmp(file + 5, key.data(), key.size()))
        return false;
    const uint8_t* at = file + 5 + key.size();
    uint32_t length = (uint32_t(at[0]) << 24) | (uint32_t(at[1]) << 16) | (uint32_t(at[2]) << 8) | at[3];
    if (length == 0 || length != size - head)
        return false;
    bytes.assign(file + head, file + size);
    return true;
}

inline bool readPicture(const std::string& folder, const std::string& key, std::vector<uint8_t>& bytes)
{
    std::vector<uint8_t> file(kPictureHeadMost + kEmotePngMostBytes + 1);
    ssize_t got = readFileUpTo(picturePath(folder, pictureName(key)), file.data(), file.size());
    bytes.clear();
    return got > 0 && unpackPicture(key, file.data(), static_cast<size_t>(got), bytes);
}

// How long each call of one write took, in ms, by now().
struct PictureWrite {
    bool ok { false };
    double openMs { 0 };
    double writeMs { 0 };
    double closeMs { 0 };
};

// file from packPicture() under key's name, over whatever is there. A failed write takes the file
// away again, so a short one isn't left behind.
template<typename Clock>
PictureWrite writePicture(const std::string& folder, const std::string& key, const std::vector<uint8_t>& file, Clock now)
{
    PictureWrite result;
    if (file.empty())
        return result;
    std::string path = picturePath(folder, pictureName(key));
    double start = now();
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    double opened = now();
    result.openMs = opened - start;
    if (fd < 0)
        return result;
    bool ok = writeAll(fd, file.data(), file.size());
    double wrote = now();
    result.writeMs = wrote - opened;
    ok = ::close(fd) == 0 && ok;
    result.closeMs = now() - wrote;
    if (!ok)
        ::remove(path.c_str());
    result.ok = ok;
    return result;
}

// The folder's pictures by name with each one's time, a stat apiece. Stops early, with what it has,
// once stop() says so.
template<typename Stop>
std::vector<std::pair<time_t, std::string>> listPictures(const std::string& folder, Stop stop, bool* listed = nullptr)
{
    std::vector<std::pair<time_t, std::string>> files;
    DIR* dir = opendir(folder.c_str());
    if (listed)
        *listed = dir != nullptr;
    if (!dir)
        return files;
    while (dirent* entry = readdir(dir)) {
        if (stop())
            break;
        std::string name = pictureNameOf(entry->d_name);
        if (name.empty())
            continue;
        struct stat info { };
        time_t when = ::stat((folder + "/" + entry->d_name).c_str(), &info) == 0 ? info.st_mtime : 0;
        files.emplace_back(when, name);
    }
    closedir(dir);
    return files;
}

// Takes a folder's files away a few at a time, then the folder. Each turn reads up to kNames names
// with the folder open, or removes files with it closed, and stops short of kTurnMs: another call
// starts only while the turn's time so far plus its slowest call yet still fits, so a folder whose
// every call is slow gets one a turn and a fast one gets many. now() is in ms.
class OldPictureCleanup {
public:
    static constexpr size_t kNames = 32;
    static constexpr double kTurnMs = 250;

    explicit OldPictureCleanup(std::string folder)
        : m_folder(std::move(folder))
    {
    }

    // False once there's nothing left to do.
    template<typename Clock>
    bool turn(Clock now)
    {
        if (m_done)
            return false;
        double start = now();
        double slowest = 0;
        double last = start;
        // After each call: whether there's time for one more.
        auto room = [&] {
            double at = now();
            slowest = std::max(slowest, at - last);
            last = at;
            return at - start + slowest <= kTurnMs;
        };
        if (m_names.empty()) {
            DIR* dir = opendir(m_folder.c_str());
            if (!dir) {
                m_done = true;
                return false;
            }
            while (m_names.size() < kNames) {
                dirent* entry = readdir(dir);
                if (!entry)
                    break;
                std::string name = entry->d_name;
                if (name != "." && name != "..")
                    m_names.push_back(name);
                if (!m_names.empty() && !room())
                    break;
            }
            closedir(dir);
            if (m_names.empty()) {
                m_folderRemoved = ::rmdir(m_folder.c_str()) == 0;
                m_done = true;
                return false;
            }
            // The same names as the last listing are ones the card wouldn't remove, so it stops there.
            if (m_names == m_lastNames) {
                m_done = true;
                return false;
            }
            m_lastNames = m_names;
            return true;
        }
        do {
            m_removed += ::remove((m_folder + "/" + m_names.back()).c_str()) == 0;
            m_names.pop_back();
        } while (!m_names.empty() && room());
        return true;
    }

    unsigned removed() const { return m_removed; }
    bool folderRemoved() const { return m_folderRemoved; }

private:
    std::string m_folder;
    std::vector<std::string> m_names;
    std::vector<std::string> m_lastNames;
    unsigned m_removed { 0 };
    bool m_done { false };
    bool m_folderRemoved { false };
};

} // namespace TwitchTV
