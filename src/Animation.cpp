#include "Animation.hpp"

#include "Utility.hpp"

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <stdexcept>
#include <variant>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

auto Animation::sample(
    float const                         time,
    std::span<NodeAnimationState> const nodeAnimationStates) const -> void
{
    for (auto const& channel : channels) {
        auto const& sampler = samplers[channel.samplerIndex];
        auto const& times   = sampler.times;

        auto const index = [&times, time] -> std::size_t {
            for (auto const i : std::views::iota(std::size_t{0}, times.size())) {
                if (time < times[i]) {
                    return i;
                }
            }

            return times.size();
        }();

        auto const lower = index == 0 ? std::size_t{0} : index - 1;
        auto const upper = std::min(index, times.size() - 1);
        auto const td    = times[upper] - times[lower];
        auto const t     = lower == upper ? 0.0f : (time - times[lower]) / td;

        auto const t2  = t * t;
        auto const t3  = t2 * t;
        auto const h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
        auto const h10 = t3 - 2.0f * t2 + t;
        auto const h01 = -2.0f * t3 + 3.0f * t2;
        auto const h11 = t3 - t2;

        auto& target = nodeAnimationStates[channel.nodeIndex];

        sampler.values.visit(
            overloads{
                [&target, &sampler, &channel, lower, upper, t, td, h00, h10, h01, h11](
                    std::vector<glm::vec3> const& values) -> void {
                    auto& property = [&target, &channel] -> glm::vec3& {
                        switch (channel.path) {
                        case AnimationPath::Translation:
                            return target.translation;
                        case AnimationPath::Scale:
                            return target.scale;
                        case AnimationPath::Rotation:
                        case AnimationPath::Weights:
                            break;
                        }

                        throw std::runtime_error{
                            "vec3 values on a rotation or weights path"};
                    }();

                    switch (sampler.interpolation) {
                    case AnimationInterpolation::Step:
                        property = values[lower];
                        break;
                    case AnimationInterpolation::Linear:
                        property = (1.0f - t) * values[lower] + t * values[upper];
                        break;
                    case AnimationInterpolation::CubicSpline:
                        property = h00 * values[3 * lower + 1]
                                 + h10 * td * values[3 * lower + 2]
                                 + h01 * values[3 * upper + 1]
                                 + h11 * td * values[3 * upper];
                        break;
                    }
                },
                [&target, &sampler, lower, upper, t, td, h00, h10, h01, h11](
                    std::vector<glm::quat> const& values) -> void {
                    switch (sampler.interpolation) {
                    case AnimationInterpolation::Step:
                        target.rotation = values[lower];
                        break;
                    case AnimationInterpolation::Linear:
                        target.rotation =
                            glm::normalize(glm::slerp(values[lower], values[upper], t));
                        break;
                    case AnimationInterpolation::CubicSpline:
                        target.rotation = glm::normalize(
                            h00 * values[3 * lower + 1]
                            + h10 * td * values[3 * lower + 2]
                            + h01 * values[3 * upper + 1]
                            + h11 * td * values[3 * upper]);
                        break;
                    }
                },
                [&target, &sampler, lower, upper, t](
                    std::vector<float> const& values) -> void {
                    auto const count = target.weights.size();

                    switch (sampler.interpolation) {
                    case AnimationInterpolation::Linear:
                        for (auto const j : std::views::iota(0uz, count)) {
                            target.weights[j] = (1.0f - t) * values[lower * count + j]
                                              + t * values[upper * count + j];
                        }
                        return;
                    case AnimationInterpolation::Step:
                    case AnimationInterpolation::CubicSpline:
                        break;
                    }

                    throw std::runtime_error{"weights interpolation unsupported"};
                },
            });
    }
}
