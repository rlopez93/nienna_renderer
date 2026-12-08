#pragma once

#include <vector>

#include "Allocator.hpp"
#include "DescriptorHeap.hpp"
#include "Device.hpp"
#include "Instance.hpp"
#include "PhysicalDevice.hpp"

// The GPU device and what lives as long as it.
struct RenderCore {
    RenderCore(
        std::vector<char const*> const& instanceExtensions,
        std::vector<char const*> const& deviceExtensions,
        bool                            enableValidationLayer);

    Instance       instance;
    PhysicalDevice physicalDevice;
    Device         device;
    Allocator      allocator;
    DescriptorHeap descriptorHeap;
};
