#include "InputState.hpp"

#include <SDL3/SDL_events.h>

auto InputState::beginFrame() -> void
{
    for (auto& [key, state] : keys) {
        state.pressed  = false;
        state.released = false;
    }

    mouse.delta = glm::vec2{0.0f};
}

auto InputState::processEvent(SDL_Event const& event) -> void
{
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (!event.key.repeat) {
            auto& state =
                keys[{.kind = InputKey::Kind::Keyboard, .code = event.key.key}];
            state.held    = true;
            state.pressed = true;
        }
        break;

    case SDL_EVENT_KEY_UP: {
        auto& state = keys[{.kind = InputKey::Kind::Keyboard, .code = event.key.key}];
        state.held  = false;
        state.released = true;
        break;
    }

    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        auto& state =
            keys[{.kind = InputKey::Kind::MouseButton, .code = event.button.button}];
        state.held    = true;
        state.pressed = true;
        break;
    }

    case SDL_EVENT_MOUSE_BUTTON_UP: {
        auto& state =
            keys[{.kind = InputKey::Kind::MouseButton, .code = event.button.button}];
        state.held     = false;
        state.released = true;
        break;
    }

    case SDL_EVENT_MOUSE_MOTION:
        mouse.delta += glm::vec2{event.motion.xrel, event.motion.yrel};
        break;

    default:
        break;
    }
}

auto InputState::isDown(InputKey key) const -> bool
{
    auto const it = keys.find(key);

    return it != keys.end() && (it->second.held || it->second.pressed);
}
