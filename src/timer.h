#pragma once
#include <cstdint>
#include <limits>

// All durations and deadlines are in monotonic milliseconds, including sleep.
using Millis = std::uint64_t;
inline constexpr Millis minute = 60000;

struct Timer {
    unsigned minutes = 45;
    std::uint64_t available = 0;
    Millis deadline = 0;

    Millis duration() const { return minutes * minute; }
    bool running() const { return deadline != 0; }
    Millis remaining(Millis now) const { return deadline > now ? deadline - now : 0; }

    bool settle(Millis now) {
        if (!running() || now < deadline) return false;
        const auto earned = 1 + (now - deadline) / duration();
        const auto room = std::numeric_limits<std::uint64_t>::max() - available;
        available += earned < room ? earned : room;
        deadline += earned * duration();
        return true;
    }

    void start(unsigned newMinutes, Millis now) {
        settle(now);
        minutes = newMinutes;
        deadline = now + duration();
    }

    void useOne(Millis now) {
        settle(now);
        if (available) --available;
    }
};
