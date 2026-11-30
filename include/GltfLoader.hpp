#pragma once

#include <filesystem>

#include "Asset.hpp"

auto getAsset(std::filesystem::path const& gltfPath) -> Asset;
