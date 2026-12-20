#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "DynamicBuffer.hpp"
#include "FrameSlotBuffer.hpp"
#include "RenderDraw.hpp"

struct DeviceAsset;
struct RenderCore;
struct SceneInstance;

struct RenderDrawLists {
    std::vector<RenderDraw> opaque;
    std::vector<RenderDraw> transparent;
};

class FrameGeometry
{
  public:
    FrameGeometry(
        RenderCore&                  core,
        std::filesystem::path const& shaderDirectory,
        std::uint32_t                maxFramesInFlight);

    [[nodiscard]]
    auto prepare(
        vk::raii::CommandBuffer&,
        std::uint32_t,
        SceneInstance const& sceneInstance,
        DeviceAsset const&   deviceAsset) -> RenderDrawLists;

  private:
    auto recordMorphSkinPass(
        vk::raii::CommandBuffer& cmd,
        std::uint32_t            frameSlot,
        SceneInstance const&     sceneInstance,
        DeviceAsset const& deviceAsset) -> std::vector<std::vector<vk::DeviceSize>>;

    RenderCore&         core;
    vk::raii::ShaderEXT morphSkinShader;

    std::vector<FrameSlotBuffer<float>> morphWeights;
    std::vector<FrameSlotBuffer<mat4>>  jointMatrices;
    std::vector<DynamicBuffer>          morphSkinVertices;
};
