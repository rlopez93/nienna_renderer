#pragma once

#include <filesystem>

#include <vulkan/vulkan_raii.hpp>

#include "DepthTarget.hpp"
#include "Shader.hpp"
#include "ShaderInterfaceTypes.hpp"

struct FrameRecording;
struct RenderCore;
struct RenderDraw;

// Draws the opaque, then sorted transparent, RenderDraws of a FrameRecording into the
// target.
class ForwardRenderer
{
  public:
    ForwardRenderer(
        RenderCore&                  core,
        std::filesystem::path const& shaderPath,
        vk::Extent2D                 extent);

    auto resize(vk::Extent2D extent) -> void;

    auto record(FrameRecording const& frameRecording) -> void;

  private:
    RenderCore& core;
    Shaders     shaders;
    DepthTarget depth;

    auto recordDraw(
        vk::raii::CommandBuffer& cmd,
        RenderDraw const&        renderDraw,
        PushData                 pushData) -> void;
};
