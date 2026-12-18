#include "VertexPacking.hpp"
#include "Geometry.hpp"

#include <ranges>

auto packVertexData(Primitive const& primitive) -> std::vector<VertexData>
{
    auto const makeVertexData = [](glm::vec3 const&    position,
                                   glm::vec3 const&    normal,
                                   glm::vec4 const&    tangent,
                                   glm::vec2 const&    uv0,
                                   glm::vec2 const&    uv1,
                                   glm::vec4 const&    color,
                                   glm::u16vec4 const& joints0,
                                   glm::vec4 const&    weights0,
                                   glm::u16vec4 const& joints1,
                                   glm::vec4 const&    weights1) -> VertexData {
        return {
            .position = position,
            .normal   = normal,
            .tangent  = tangent,
            .uv0      = uv0,
            .uv1      = uv1,
            .color    = color,
            .joints0  = joints0,
            .weights0 = weights0,
            .joints1  = joints1,
            .weights1 = weights1,
        };
    };

    return std::views::zip_transform(
               makeVertexData,
               primitive.positions,
               primitive.normals,
               primitive.tangents,
               primitive.uvs0,
               primitive.uvs1,
               primitive.colors,
               primitive.joints0,
               primitive.weights0,
               primitive.joints1,
               primitive.weights1)
         | std::ranges::to<std::vector>();
}
