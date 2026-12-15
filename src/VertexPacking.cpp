#include "VertexPacking.hpp"
#include "Geometry.hpp"

#include <ranges>

auto packVertexData(std::span<Vertex const> vertices) -> std::vector<VertexData>
{
    return vertices | std::views::transform([](Vertex const& vertex) -> VertexData {
               return VertexData{
                   .position = vertex.position,
                   .normal   = vertex.normal,
                   .tangent  = vertex.tangent,
                   .uv0      = vertex.uv0,
                   .uv1      = vertex.uv1,
                   .color    = vertex.color,
               };
           })
         | std::ranges::to<std::vector>();
}
