#pragma once

#include <filesystem>

#include <vulkan/vulkan_raii.hpp>

#include "DepthTarget.hpp"
#include "Shader.hpp"
#include "ShaderInterfaceTypes.hpp"

struct DeviceAsset;
struct FrameRecording;
struct RenderCore;
struct SceneDraw;
struct SceneInstance;
struct View;

// Draws a SceneInstance's opaque, then sorted transparent, draws into the target.
class ForwardRenderer
{
  public:
    ForwardRenderer(
        RenderCore&                  core,
        std::filesystem::path const& shaderPath,
        vk::Extent2D                 extent);

    auto resize(vk::Extent2D extent) -> void;

    auto record(
        FrameRecording const& frame,
        View const&           view,
        SceneInstance const&  sceneInstance,
        DeviceAsset const&    deviceAsset) -> void;

  private:
    RenderCore& core;
    Shaders     shaders;
    DepthTarget depth;

    auto recordDraw(
        FrameRecording const& frame,
        SceneDraw const&      sceneDraw,
        DeviceAsset const&    deviceAsset,
        PushData              pushData) -> void;
};
