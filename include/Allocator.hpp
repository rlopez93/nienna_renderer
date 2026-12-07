#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "vma.hpp"

struct Command;
struct Device;
struct Instance;
struct PhysicalDevice;

struct Allocator {
    Allocator(
        Instance&       instance,
        PhysicalDevice& physicalDevice,
        Device&         device);

    [[nodiscard]]
    auto vmaAllocator() const -> vma::raii::Allocator const&
    {
        return allocator;
    }

    [[nodiscard]]
    auto createBuffer(
        vk::DeviceSize             deviceSize,
        vk::BufferUsageFlags2      usage,
        vma::MemoryUsage           memoryUsage,
        vma::AllocationCreateFlags flags) const -> vma::raii::Buffer;

    [[nodiscard]]
    auto createAlignedBuffer(
        vk::DeviceSize             deviceSize,
        vk::BufferUsageFlags2      usage,
        vma::MemoryUsage           memoryUsage,
        vma::AllocationCreateFlags flags,
        vk::DeviceSize             alignment) const -> vma::raii::Buffer;

    template <typename T>
    [[nodiscard]]
    auto createBufferAndUploadData(
        Command&              cmd,
        std::vector<T> const& vectorData,
        vk::BufferUsageFlags2 usageFlags) -> vma::raii::Buffer
    {
        return uploadBuffer(cmd, std::as_bytes(std::span{vectorData}), usageFlags);
    }

    [[nodiscard]]
    auto createImage(vk::ImageCreateInfo const& imageInfo) const -> vma::raii::Image;

    template <typename T>
    [[nodiscard]]
    auto createImageAndUploadData(
        Command&              cmd,
        std::vector<T> const& vectorData,
        vk::ImageCreateInfo   imageInfo) -> vma::raii::Image
    {
        return uploadImage(cmd, std::as_bytes(std::span{vectorData}), imageInfo);
    }

    void freeStagingBuffers();

  private:
    auto createStagingBuffer(std::span<std::byte const> data) -> vk::Buffer;

    auto uploadBuffer(
        Command&                   cmd,
        std::span<std::byte const> data,
        vk::BufferUsageFlags2      usageFlags) -> vma::raii::Buffer;

    auto uploadImage(
        Command&                   cmd,
        std::span<std::byte const> data,
        vk::ImageCreateInfo        imageInfo) -> vma::raii::Image;

    vma::raii::Allocator           allocator;
    std::vector<vma::raii::Buffer> stagingBuffers;
};
