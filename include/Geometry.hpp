#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/glm.hpp>

struct Primitive {
    std::vector<glm::vec3>                positions;
    std::vector<glm::vec3>                normals;
    std::vector<glm::vec4>                tangents;
    std::array<std::vector<glm::vec2>, 2> uvs;

    std::vector<glm::vec4> colors;

    std::vector<glm::u16vec4> joints0;
    std::vector<glm::vec4>    weights0;
    std::vector<glm::u16vec4> joints1;
    std::vector<glm::vec4>    weights1;

    std::vector<std::uint32_t> indices;

    std::vector<std::vector<glm::vec3>> positionDeltas;
    std::vector<std::vector<glm::vec3>> normalDeltas;
    std::vector<std::vector<glm::vec3>> tangentDeltas;

    std::uint32_t materialIndex = 0u;
};

struct Mesh {
    std::vector<Primitive> primitives;

    std::vector<float> weights;
};
