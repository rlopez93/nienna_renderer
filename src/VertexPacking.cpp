#include "VertexPacking.hpp"
#include "Geometry.hpp"

auto packVertexData(std::span<Vertex const> vertices) -> std::vector<VertexData>
{
    auto packed = std::vector<VertexData>{};
    packed.reserve(vertices.size());

    for (auto const& vertex : vertices) {
        packed.push_back(
            VertexData{
                .position = vertex.position,
                .normal   = vertex.normal,
                .tangent  = vertex.tangent,
                .uv0      = vertex.uv0,
                .uv1      = vertex.uv1,
                .color    = vertex.color,
            });
    }

    return packed;
}
