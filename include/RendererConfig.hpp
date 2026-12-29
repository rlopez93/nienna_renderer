#pragma once

#include "ViewMode.hpp"

#include <cstdint>
#include <filesystem>

struct RendererConfig {
    std::filesystem::path shaderDirectory;

    std::string shaderName;

    uint32_t maxFramesInFlight;

    ViewMode viewMode;

    float backgroundBlur;
};
