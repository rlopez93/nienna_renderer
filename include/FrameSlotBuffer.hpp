#pragma once

#include <concepts>
#include <cstdint>
#include <span>

#include <vulkan/vulkan_raii.hpp>

#include "Allocator.hpp"
#include "Device.hpp"
#include "DynamicBuffer.hpp"
#include "ShaderInterfaceTypes.hpp"
#include "vma.hpp"

template <typename T>
concept FrameSlotElement =
    std::same_as<T, FrameUniforms> || std::same_as<T, MeshInstanceData>
    || std::same_as<T, LightInstanceData> || std::same_as<T, float>
    || std::same_as<T, mat4>;

// A host-written array of shader-layout values that the GPU reads by address; one per
// frame slot per kind of per-frame data.
template <FrameSlotElement T> class FrameSlotBuffer
{
  public:
    FrameSlotBuffer(
        Device const&    device,
        Allocator const& allocator)
        : dynamicBuffer{
              device,
              allocator,
              sizeof(T),
              vk::BufferUsageFlags2{},
              vma::MemoryUsage::eAuto,
              vma::AllocationCreateFlagBits::eHostAccessSequentialWrite
                  | vma::AllocationCreateFlagBits::eMapped}
    {
    }

    // Call only after the ring has waited on this frame slot.
    auto write(std::span<T const> elements) -> vk::DeviceAddress
    {
        dynamicBuffer.reserve(elements.size_bytes());

        if (!elements.empty()) {
            dynamicBuffer.buffer().getAllocation().copyFromMemory(
                elements.data(),
                0,
                elements.size_bytes());
        }

        return dynamicBuffer.address();
    }

  private:
    DynamicBuffer dynamicBuffer;
};
