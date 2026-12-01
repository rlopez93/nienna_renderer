#include "InputAction.hpp"

#include <fmt/format.h>

#include <ranges>
#include <stdexcept>
#include <utility>

auto ActionRegistry::add(InputAction action) -> ActionHandle
{
    for (auto const [index, existing] : std::views::enumerate(actions)) {
        if (existing.name == action.name) {
            if (existing.valueType != action.valueType) {
                throw std::runtime_error{fmt::format(
                    "input action '{}' already declared with another value type",
                    action.name)};
            }
            return ActionHandle{.index = static_cast<std::uint32_t>(index)};
        }
    }

    actions.push_back(std::move(action));

    return ActionHandle{.index = static_cast<std::uint32_t>(actions.size() - 1)};
}

auto ActionRegistry::operator[](ActionHandle handle) const -> InputAction const&
{
    return actions[handle.index];
}

auto ActionState::update(
    ActionRegistry const&       registry,
    InputState const&           input,
    std::span<KeyMapping const> engineMappings,
    std::span<KeyMapping const> gameMappings) -> void
{
    values.resize(registry.actions.size());

    for (auto& value : values) {
        value.wasHeld = value.held;
        value.held    = false;
    }

    for (auto const& mapping : std::views::concat(engineMappings, gameMappings)) {
        auto& value = values[mapping.action.index];

        switch (registry[mapping.action].valueType) {
        case ActionValueType::Boolean:
            value.held = value.held || input.isDown(mapping.key);
            break;
        }
    }

    for (auto& value : values) {
        value.started   = value.held && !value.wasHeld;
        value.completed = !value.held && value.wasHeld;
    }
}

auto ActionState::get(ActionHandle action) const -> ActionValue
{
    return action.index < values.size() ? values[action.index] : ActionValue{};
}
