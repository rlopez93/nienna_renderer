#pragma once

#include "InputState.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

enum class ActionValueType : std::uint32_t { Boolean };

struct InputAction {
    std::string     name;
    ActionValueType valueType = ActionValueType::Boolean;
};

struct ActionHandle {
    std::uint32_t index = 0u;

    auto operator==(ActionHandle const&) const -> bool = default;
};

struct ActionRegistry {
    std::vector<InputAction> actions;

    auto add(InputAction action) -> ActionHandle;

    [[nodiscard]]
    auto operator[](ActionHandle handle) const -> InputAction const&;
};

struct KeyMapping {
    InputKey     key;
    ActionHandle action;
};

struct ActionValue {
    bool held      = false;
    bool wasHeld   = false;
    bool started   = false;
    bool completed = false;
};

struct ActionState {
    std::vector<ActionValue> values;

    auto update(
        ActionRegistry const&       registry,
        InputState const&           input,
        std::span<KeyMapping const> engineMappings,
        std::span<KeyMapping const> gameMappings) -> void;

    [[nodiscard]]
    auto get(ActionHandle action) const -> ActionValue;
};
