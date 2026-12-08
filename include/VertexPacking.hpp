#pragma once

#include "ShaderInterfaceTypes.hpp"

#include <span>
#include <vector>

struct Vertex;

[[nodiscard]]
auto packVertexData(std::span<Vertex const> vertices) -> std::vector<VertexData>;
