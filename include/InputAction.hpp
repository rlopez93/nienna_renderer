#pragma once

#include "InputState.hpp"

#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>

struct KeyMapping {
    InputKey    key;
    std::string action;
    float       scale = 1.0f;
};

struct ActionValue {
    bool  triggered = false;
    bool  started   = false;
    bool  completed = false;
    float strength  = 0.0f;
};

struct ActionState {
    std::map<std::string, ActionValue, std::less<>> values;

    auto update(
        InputState const&           input,
        std::span<KeyMapping const> mappings) -> void;

    [[nodiscard]]
    auto find(std::string_view action) const -> ActionValue const*;

    [[nodiscard]]
    auto started(std::string_view action) const -> bool;

    [[nodiscard]]
    auto axis(std::string_view action) const -> float;
};
