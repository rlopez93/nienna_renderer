#pragma once

#include <chrono>

struct FrameClock {
    std::chrono::steady_clock::time_point lastTick = std::chrono::steady_clock::now();

    [[nodiscard]]
    auto stepSeconds() -> float;
};
