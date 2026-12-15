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

struct Primitive {
    std::vector<Vertex>        vertices;
    std::vector<std::uint32_t> indices;

    // Morph target deltas from the base attributes, [target][vertex], indexed like
    // vertices. The three outer vectors have equal size, the number of targets.
    std::vector<std::vector<glm::vec3>> morphPositions;
    std::vector<std::vector<glm::vec3>> morphNormals;
    std::vector<std::vector<glm::vec3>> morphTangents;

    std::uint32_t materialIndex = 0u;
};

struct Mesh {
    std::vector<Primitive> primitives;

    // Default morph target weights (glTF mesh.weights); empty when no primitive has
    // targets.
    std::vector<float> weights;
};
