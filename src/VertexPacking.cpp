#include "VertexPacking.hpp"
#include "Geometry.hpp"

#include <ranges>

auto packVertexData(Primitive const& primitive) -> std::vector<VertexData>
{
    auto const makeVertexData = [](glm::vec3 const& position,
                                   glm::vec3 const& normal,
                                   glm::vec4 const& tangent,
                                   glm::vec2 const& uv0,
                                   glm::vec2 const& uv1,
                                   glm::vec4 const& color) -> VertexData {
        return {
            .position = position,
            .normal   = normal,
            .tangent  = tangent,
            .uv0      = uv0,
            .uv1      = uv1,
            .color    = color,
        };
    };

    return std::views::zip_transform(
               makeVertexData,
               primitive.positions,
               primitive.normals,
               primitive.tangents,
               primitive.uvs0,
               primitive.uvs1,
               primitive.colors)
         | std::ranges::to<std::vector>();
}
