#pragma once

#include "ViewMode.hpp"

#include <cstdint>
#include <filesystem>

struct RendererConfig {
    std::filesystem::path shaderPath;

    uint32_t maxFramesInFlight;

    ViewMode viewMode;

    bool nullRenderer;
};
