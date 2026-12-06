#include "InputAction.hpp"

auto ActionState::update(
    InputState const&           input,
    std::span<KeyMapping const> mappings) -> void
{
    auto const previous = values;
    values.clear();

    for (auto const& mapping : mappings) {
        auto& value     = values[mapping.action];
        value.triggered = value.triggered || input.isDown(mapping.key);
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
