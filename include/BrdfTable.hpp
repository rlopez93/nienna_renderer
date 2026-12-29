#pragma once

#include <cstdint>
#include <filesystem>

#include "vma.hpp"

struct RenderCore;

struct BrdfTable {
    BrdfTable(
        RenderCore&                  core,
        std::filesystem::path const& shaderDirectory);

    vma::raii::Image image;
    std::uint32_t    imageSlot;
};
