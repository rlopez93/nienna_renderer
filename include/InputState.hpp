#pragma once

#include <glm/ext/vector_float2.hpp>

#include <compare>
#include <cstdint>
#include <map>

union SDL_Event;

struct InputKey {
    enum class Kind { Keyboard, MouseButton };

    Kind          kind = Kind::Keyboard;
    std::uint32_t code = 0u;

    auto operator<=>(InputKey const&) const = default;
};

struct KeyState {
    bool held     = false;
    bool pressed  = false;
    bool released = false;
};

struct MouseState {
    glm::vec2 delta{0.0f};
};

struct InputState {
    std::map<InputKey, KeyState> keys;
    MouseState                   mouse;

    auto beginFrame() -> void;

    auto processEvent(SDL_Event const& event) -> void;

    [[nodiscard]]
    auto isDown(InputKey key) const -> bool;
};
