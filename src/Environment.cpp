#include "Environment.hpp"

#include <fmt/format.h>
#include <ktx.h>

#include <ranges>
#include <span>
#include <stdexcept>

namespace
{

auto loadCubeMap(std::filesystem::path const& path) -> CubeMap
{
    auto cubeMap = [&path] -> CubeMap {
        auto* texture = static_cast<ktxTexture2*>(nullptr);

        auto const result = ktxTexture2_CreateFromNamedFile(
            path.c_str(),
            KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT,
            &texture);

        if (result != KTX_SUCCESS) {
            throw std::runtime_error{fmt::format(
                "libktx failed to load {}: {}",
                path.string(),
                ktxErrorString(result))};
        }

        auto const getMipOffset = [texture](std::uint32_t level) -> vk::DeviceSize {
            auto offset = ktx_size_t{0};
            ktxTexture2_GetImageOffset(texture, level, 0u, 0u, &offset);
            return offset;
        };

        auto loaded = CubeMap{
            .format     = static_cast<vk::Format>(texture->vkFormat),
            .size       = texture->baseWidth,
            .mipOffsets = std::views::iota(std::uint32_t{0}, texture->numLevels)
                        | std::views::transform(getMipOffset)
                        | std::ranges::to<std::vector>(),
            .data       = std::as_bytes(std::span{texture->pData, texture->dataSize})
                        | std::ranges::to<std::vector>(),
        };

        ktxTexture2_Destroy(texture);

        return loaded;
    }();

    if (cubeMap.format == vk::Format::eUndefined) {
        throw std::runtime_error{
            fmt::format("{}: Basis Universal is not supported", path.string())};
    }

    return cubeMap;
}

} // namespace

auto loadEnvironment(std::filesystem::path const& directory) -> Environment
{
    return {
        .specular = loadCubeMap(directory / "ggx/specular.ktx2"),
        .diffuse  = loadCubeMap(directory / "lambertian/diffuse.ktx2"),
    };
}
