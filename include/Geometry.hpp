#pragma once

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

struct Vertex {
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f};

    glm::vec4 tangent{0.0f, 0.0f, 0.0f, 1.0f};

    glm::vec2 uv0{0.0f};
    glm::vec2 uv1{0.0f};

    glm::vec4 color{1.0f};
};

// One morph target of a primitive: per-vertex differences from the base attributes,
// indexed like Primitive::vertices.
struct MorphTarget {
    std::vector<glm::vec3> positions;
    std::vector<glm::vec3> normals;
    std::vector<glm::vec3> tangents;
};

struct Primitive {
    std::vector<Vertex>        vertices;
    std::vector<std::uint32_t> indices;
    std::vector<MorphTarget>   morphTargets;

    std::uint32_t materialIndex = 0u;
};

struct Mesh {
    std::vector<Primitive> primitives;

    // Default morph target weights (glTF mesh.weights); empty when no primitive has
    // targets.
    std::vector<float> weights;
};
