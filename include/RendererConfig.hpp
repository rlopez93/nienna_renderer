#pragma once

#include "ViewMode.hpp"

#include <cstdint>
#include <filesystem>

struct RendererConfig {
    // Holds the compiled shaders, one .spv per shader source.
    std::filesystem::path shaderDirectory;

    uint32_t maxFramesInFlight;

    ViewMode viewMode;

    bool nullRenderer;
};
