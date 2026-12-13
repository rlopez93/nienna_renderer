#include "FrameClock.hpp"

auto FrameClock::stepSeconds() -> float
{
    auto const now     = std::chrono::steady_clock::now();
    auto const elapsed = std::chrono::duration<float>{now - lastTick};
    lastTick           = now;

    return elapsed.count();
}
