#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "Animation.hpp"
#include "Camera.hpp"
#include "Geometry.hpp"
#include "Light.hpp"
#include "Material.hpp"
#include "Texture.hpp"

struct Scene {
    std::vector<std::uint32_t> nodeIndices;
};

// A glTF skin: the nodes used as joints and their inverse bind matrices, both indexed
// by joint index. joints holds node indices.
struct Skin {
    std::vector<std::uint32_t> joints;
    std::vector<glm::mat4>     inverseBindMatrices;
};

struct Node {
    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};

    std::optional<std::uint32_t> meshIndex;
    std::optional<std::uint32_t> cameraIndex;
    std::optional<std::uint32_t> lightIndex;
    std::optional<std::uint32_t> skinIndex;

    // Morph target weights at rest, one per target of the node's mesh: the node's own
    // weights when the file sets them, otherwise the mesh's default weights. Empty when
    // the mesh has no targets.
    std::vector<float> weights;

    std::vector<std::uint32_t> children;
};

// The loaded model, prepared for rendering and never changed after load.
struct Asset {
    std::uint32_t defaultScene = 0u;

    std::vector<Scene> scenes;
    std::vector<Node>  nodes;

    std::vector<Mesh> meshes;
    std::vector<Skin> skins;

    std::vector<Material> materials;
    std::vector<Texture>  textures;

    std::vector<Camera> cameras;
    std::vector<Light>  lights;

    std::vector<Animation> animations;
};
