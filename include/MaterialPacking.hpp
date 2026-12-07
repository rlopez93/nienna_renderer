#pragma once

#include "ShaderInterfaceTypes.hpp"

#include <vector>

struct DeviceTexture;
struct Material;

[[nodiscard]]
auto packMaterialData(
    Material const&                   material,
    std::vector<DeviceTexture> const& textures) -> MaterialData;
