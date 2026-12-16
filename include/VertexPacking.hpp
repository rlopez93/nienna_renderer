#pragma once

#include "ShaderInterfaceTypes.hpp"

#include <vector>

struct Primitive;

[[nodiscard]]
auto packVertexData(Primitive const& primitive) -> std::vector<VertexData>;
