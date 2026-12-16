#pragma once

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

struct Primitive {
    std::vector<glm::vec3> positions;
    std::vector<glm::vec3> normals;
    std::vector<glm::vec4> tangents;
    std::vector<glm::vec2> uvs0;
    std::vector<glm::vec2> uvs1;
    std::vector<glm::vec4> colors;

    std::vector<std::uint32_t> indices;

    std::vector<std::vector<glm::vec3>> positionDeltas;
    std::vector<std::vector<glm::vec3>> normalDeltas;
    std::vector<std::vector<glm::vec3>> tangentDeltas;

    std::uint32_t materialIndex = 0u;
};

struct Mesh {
    std::vector<Primitive> primitives;

    // Default morph target weights (glTF mesh.weights); empty when no primitive has
    // targets.
    std::vector<float> weights;
};
