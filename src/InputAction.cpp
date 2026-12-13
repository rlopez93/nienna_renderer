#include "InputAction.hpp"

auto ActionState::update(
    InputState const&           input,
    std::span<KeyMapping const> mappings) -> void
{
    auto const previous = values;
    values.clear();

    for (auto const& mapping : mappings) {
        auto& value = values[mapping.action];

        if (input.isDown(mapping.key)) {
            value.triggered = true;
            value.strength += mapping.scale;
        }
    }

    for (auto& [action, value] : values) {
        auto const it           = previous.find(action);
        auto const wasTriggered = it != previous.end() && it->second.triggered;

        value.started   = value.triggered && !wasTriggered;
        value.completed = !value.triggered && wasTriggered;
    }
}

auto ActionState::find(std::string_view action) const -> ActionValue const*
{
    auto const it = values.find(action);

    return it != values.end() ? &it->second : nullptr;
}

auto ActionState::started(std::string_view action) const -> bool
{
    auto const* value = find(action);

    return value && value->started;
}

auto ActionState::axis(std::string_view action) const -> float
{
    auto const* value = find(action);

    return value ? value->strength : 0.0f;
}
