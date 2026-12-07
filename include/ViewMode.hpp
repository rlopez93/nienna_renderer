#pragma once

#include "ShaderInterfaceTypes.hpp"

#include <array>
#include <string_view>
#include <utility>

inline constexpr auto kViewModeNames = std::array{
    std::pair{std::string_view{"shaded"}, ViewMode::Shaded},
    std::pair{std::string_view{"normals"}, ViewMode::Normals},
    std::pair{std::string_view{"tangents"}, ViewMode::Tangents},
    std::pair{std::string_view{"wireframe"}, ViewMode::Wireframe},
    std::pair{std::string_view{"metallic"}, ViewMode::Metallic},
    std::pair{std::string_view{"roughness"}, ViewMode::Roughness},
    std::pair{std::string_view{"bitangents"}, ViewMode::Bitangents},
    std::pair{std::string_view{"emissive"}, ViewMode::Emissive},
    std::pair{std::string_view{"occlusion"}, ViewMode::Occlusion},
};
