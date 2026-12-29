#pragma once

#include <cstdint>

#include "vma.hpp"

struct Allocator;
struct Command;
struct DescriptorHeap;
struct Device;
struct Environment;

struct DeviceCubeMap {
    vma::raii::Image image       = nullptr;
    std::uint32_t    imageSlot   = 0u;
    std::uint32_t    samplerSlot = 0u;
    std::uint32_t    mipCount    = 0u;
};

struct DeviceEnvironment {
    DeviceEnvironment(
        Environment const& environment,
        Device&            device,
        Command&           command,
        Allocator&         allocator,
        DescriptorHeap&    heap);

    DeviceCubeMap specular;
    DeviceCubeMap diffuse;
};
