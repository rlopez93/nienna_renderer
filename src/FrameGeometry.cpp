#include "FrameGeometry.hpp"

#include "DeviceAsset.hpp"
#include "RenderCore.hpp"
#include "SceneInstance.hpp"
#include "Shader.hpp"

#include <ranges>
#include <vector>

namespace
{

auto makeMorphWeights(RenderCore& core) -> FrameSlotBuffer<float>
{
    return {core.device, core.allocator};
}

auto makeJointMatrices(RenderCore& core) -> FrameSlotBuffer<mat4>
{
    return {core.device, core.allocator};
}

auto makeMorphSkinVertices(RenderCore& core) -> DynamicBuffer
{
    return {
        core.device,
        core.allocator,
        sizeof(VertexData),
        vk::BufferUsageFlagBits2::eVertexBuffer,
        vma::MemoryUsage::eAutoPreferDevice,
        vma::AllocationCreateFlags{}};
}

} // namespace

FrameGeometry::FrameGeometry(
    RenderCore&                  core_,
    std::filesystem::path const& shaderDirectory,
    std::uint32_t const          maxFramesInFlight)
    : core{core_},
      morphSkinShader{createComputeShader(
          core.device.handle,
          shaderDirectory / "morph_skin.slang.spv")},
      morphWeights{
          std::views::repeat(
              std::ref(core),
              maxFramesInFlight)
          | std::views::transform(makeMorphWeights) | std::ranges::to<std::vector>()},
      jointMatrices{
          std::views::repeat(
              std::ref(core),
              maxFramesInFlight)
          | std::views::transform(makeJointMatrices) | std::ranges::to<std::vector>()},
      morphSkinVertices{
          std::views::repeat(
              std::ref(core),
              maxFramesInFlight)
          | std::views::transform(makeMorphSkinVertices)
          | std::ranges::to<std::vector>()}
{
}

// Returns, per MeshInstance, the byte offset of each primitive's vertices in this
// slot's morphSkinVertices buffer; the row is empty for an instance that skips the
// pass.
auto FrameGeometry::recordMorphSkinPass(
    vk::raii::CommandBuffer& cmd,
    std::uint32_t const      frameSlot,
    SceneInstance const&     sceneInstance,
    DeviceAsset const&       deviceAsset) -> std::vector<std::vector<vk::DeviceSize>>
{
    auto const needsMorphSkinPass = [](MeshInstance const& meshInstance) -> bool {
        return meshInstance.skinIndex || !meshInstance.morphWeights.empty();
    };

    auto totalBytes = vk::DeviceSize{0};
    auto offsets    = std::vector<std::vector<vk::DeviceSize>>{};

    for (auto const& meshInstance : sceneInstance.meshInstances) {
        auto& instanceOffsets = offsets.emplace_back();

        if (!needsMorphSkinPass(meshInstance)) {
            continue;
        }

        for (auto const& primitive :
             deviceAsset.meshes[meshInstance.meshIndex].primitives) {
            instanceOffsets.push_back(totalBytes);
            totalBytes += sizeof(VertexData) * primitive.vertexCount;
        }
    }

    if (totalBytes == 0u) {
        return offsets;
    }

    auto instancesToProcess =
        sceneInstance.meshInstances | std::views::filter(needsMorphSkinPass);

    auto const morphWeightsAddress = morphWeights[frameSlot].write(
        instancesToProcess | std::views::transform(&MeshInstance::morphWeights)
        | std::views::join | std::ranges::to<std::vector>());

    auto const jointMatricesAddress = jointMatrices[frameSlot].write(
        instancesToProcess | std::views::transform(&MeshInstance::jointMatrices)
        | std::views::join | std::ranges::to<std::vector>());

    auto& slotMorphSkinVertices = morphSkinVertices[frameSlot];

    slotMorphSkinVertices.reserve(totalBytes);

    cmd.bindShadersEXT(vk::ShaderStageFlagBits::eCompute, *morphSkinShader);

    auto morphWeightCount = vk::DeviceSize{0};
    auto jointMatrixCount = vk::DeviceSize{0};

    for (auto const& [meshInstance, instanceOffsets] :
         std::views::zip(sceneInstance.meshInstances, offsets)) {
        if (!needsMorphSkinPass(meshInstance)) {
            continue;
        }

        for (auto const& [primitive, offset] : std::views::zip(
                 deviceAsset.meshes[meshInstance.meshIndex].primitives,
                 instanceOffsets)) {
            auto const hasTargets = primitive.targetCount > 0u;

            auto const pushData = MorphSkinPushData{
                .originalVertices = core.device.handle.getBufferAddress(
                    vk::BufferDeviceAddressInfo{.buffer = *primitive.vertexBuffer}),
                .positionDeltas = hasTargets
                                    ? core.device.handle.getBufferAddress(
                                          vk::BufferDeviceAddressInfo{
                                              .buffer = *primitive.positionDeltas})
                                    : 0u,
                .normalDeltas   = hasTargets ? core.device.handle.getBufferAddress(
                                                   vk::BufferDeviceAddressInfo{
                                                       .buffer = *primitive.normalDeltas})
                                             : 0u,
                .tangentDeltas  = hasTargets
                                    ? core.device.handle.getBufferAddress(
                                          vk::BufferDeviceAddressInfo{
                                              .buffer = *primitive.tangentDeltas})
                                    : 0u,
                .morphWeights  = morphWeightsAddress + sizeof(float) * morphWeightCount,
                .jointMatrices = jointMatricesAddress + sizeof(mat4) * jointMatrixCount,
                .morphSkinVertices = slotMorphSkinVertices.address() + offset,
                .vertexCount       = primitive.vertexCount,
                .targetCount       = primitive.targetCount,
                .jointCount =
                    static_cast<std::uint32_t>(meshInstance.jointMatrices.size()),
            };

            cmd.pushDataEXT(
                vk::PushDataInfoEXT{
                    .offset = 0u,
                    .data   = vk::HostAddressRangeConstEXT{
                        .address = &pushData,
                        .size    = sizeof(MorphSkinPushData)}});

            cmd.dispatch((primitive.vertexCount + 63u) / 64u, 1u, 1u);
        }

        morphWeightCount += meshInstance.morphWeights.size();
        jointMatrixCount += meshInstance.jointMatrices.size();
    }

    auto const morphSkinVerticesBarrier = vk::MemoryBarrier2{
        .srcStageMask  = vk::PipelineStageFlagBits2::eComputeShader,
        .srcAccessMask = vk::AccessFlagBits2::eShaderStorageWrite,
        .dstStageMask  = vk::PipelineStageFlagBits2::eVertexAttributeInput,
        .dstAccessMask = vk::AccessFlagBits2::eVertexAttributeRead};

    cmd.pipelineBarrier2(
        vk::DependencyInfo{}.setMemoryBarriers(morphSkinVerticesBarrier));

    return offsets;
}

auto FrameGeometry::prepare(
    vk::raii::CommandBuffer& cmd,
    std::uint32_t const      frameSlot,
    SceneInstance const&     sceneInstance,
    DeviceAsset const&       deviceAsset) -> RenderDrawLists
{
    auto const morphSkinVertexOffsets =
        recordMorphSkinPass(cmd, frameSlot, sceneInstance, deviceAsset);

    auto const makeRenderDraw = [&deviceAsset,
                                 &morphSkinVertexOffsets,
                                 &slotMorphSkinVertices = morphSkinVertices[frameSlot]](
                                    SceneDraw const& sceneDraw) -> RenderDraw {
        auto const& primitive = deviceAsset.meshes[sceneDraw.sceneGeometry.meshIndex]
                                    .primitives[sceneDraw.sceneGeometry.primitiveIndex];

        auto const& instanceOffsets =
            morphSkinVertexOffsets[sceneDraw.drawState.meshInstanceIndex];

        auto const usesMorphSkinVertices = !instanceOffsets.empty();

        return {
            .renderGeometry =
                {.vertexBuffer = usesMorphSkinVertices ? *slotMorphSkinVertices.buffer()
                                                       : *primitive.vertexBuffer,
                 .vertexOffset =
                     usesMorphSkinVertices
                         ? instanceOffsets[sceneDraw.sceneGeometry.primitiveIndex]
                         : 0u,
                 .indexBuffer = *primitive.indexBuffer,
                 .indexCount  = primitive.indexCount},
            .drawState = sceneDraw.drawState,
        };
    };

    return {
        .opaque      = sceneInstance.opaqueDraws | std::views::transform(makeRenderDraw)
                     | std::ranges::to<std::vector>(),
        .transparent = sceneInstance.transparentDraws
                     | std::views::transform(makeRenderDraw)
                     | std::ranges::to<std::vector>(),
    };
}
