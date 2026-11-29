// TwitchU's small files on the card: present/CardFile.h's stdio-free reads and whole-file writes,
// and when a changing list gets saved again.
#pragma once

#include "CardFile.h"

#include <cstdint>

namespace TwitchTV {

using Present::atomicReadPath;
using Present::isFile;
using Present::readFileUpTo;
using Present::writeAll;
using Present::writeFileAtomic;

// When a changing list goes to the card: each change count is written once, and a failed write
// leaves it unsaved so it is tried again kRetryMs later.
struct SaveRetry {
    static constexpr double kRetryMs = 5000;
    uint32_t saved { 0 };
    bool failed { false };
    double failedAt { 0 };

    bool due(uint32_t changes, double now) const { return changes != saved && (!failed || now - failedAt >= kRetryMs); }

    void wrote(uint32_t changes, bool ok, double now)
    {
        failed = !ok;
        if (ok)
            saved = changes;
        else
            failedAt = now;
    }
};

} // namespace TwitchTV
