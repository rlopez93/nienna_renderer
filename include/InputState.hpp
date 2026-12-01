#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>

union SDL_Event;

struct InputKey {
    enum class Kind : std::uint32_t { Keyboard, MouseButton };

    Kind          kind = Kind::Keyboard;
    std::uint32_t code = 0u;

    auto operator==(InputKey const&) const -> bool = default;
};

template <> struct std::hash<InputKey> {
    auto operator()(InputKey const& key) const noexcept -> std::size_t
    {
        auto const packed =
            (static_cast<std::uint64_t>(key.kind) << 32u) | std::uint64_t{key.code};
        return std::hash<std::uint64_t>{}(packed);
    }
};

struct KeyState {
    bool held     = false;
    bool pressed  = false;
    bool released = false;
};

struct InputState {
    std::unordered_map<InputKey, KeyState> keys;

    auto beginFrame() -> void;

    auto processEvent(SDL_Event const& event) -> void;

    [[nodiscard]]
    auto isDown(InputKey key) const -> bool;
};
