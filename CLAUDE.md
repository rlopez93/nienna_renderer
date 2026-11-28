# CLAUDE.md

WIP Vulkan 1.4 glTF viewer in C++26. See README.md for the feature list, dependencies and tested versions.

## Build and run

The Vulkan SDK must be sourced first (`VULKAN_SDK` set, `slangc` on `PATH`).

```bash
cmake --preset debug && cmake --build --preset debug   # or the release preset
./build/debug/nienna [model.gltf] [shader.spv]         # run from the repo root (default paths are relative)
```

- There are no tests. There is no lint target either, but `.clang-tidy` and `.clang-format` are configured, and `compile_commands.json` is written to the build dir. For example, run `clang-tidy -p build/debug src/Foo.cpp`.
- Source files are listed explicitly in `CMakeLists.txt`, so new `.cpp` files must be added there. Shaders are globbed: every `shaders/*.slang` is compiled to `build/<preset>/_autogen/<name>.slang.spv`, so a broken experimental shader breaks the build.
- VMA comes from the SDK (`$VULKAN_SDK/include/vma/`). The `third_party/VulkanMemoryAllocator-Hpp` submodule must be on the tag whose own `VulkanMemoryAllocator` submodule pins the same VMA commit as the SDK (`v3.4.0+3` ↔ `3aa9212` for SDK 1.4.363); a mismatch fails to compile. Its nested submodule isn't used.
- The `profile` preset (`build/profile/`) is `RelWithDebInfo` with on-demand Tracy; pass it `build/profile/_autogen/mesh_basepass.slang.spv`. Without the GUI, start `build/tracy-tools/capture/tracy-capture -o out.tracy` before the app, then run `build/tracy-tools/csvexport/tracy-csvexport` on it (`-F` frames, `-g` GPU zones). Build the tools per README.md.

## Code style

- Format with clang-format, using the repo's `.clang-format`.
- Use trailing return types (`auto f() -> T`) and `auto` for locals.
- Use designated initializers for config and data structs.
- Vulkan-Hpp and VMA-Hpp structs are aggregates (`VULKAN_HPP_NO_STRUCT_CONSTRUCTORS`). Initialize them with designated initializers, and use setters only for array fields that take a count and pointer (`vk::DependencyInfo{}.setImageMemoryBarriers(barrier)`). Never initialize them positionally, including nested or untyped `{...}` and constructor-style arguments (`emplace_back(a, b)`, `vk::Viewport(...)`): positional aggregate initialization fills `sType` first, compiles, and silently produces an invalid struct. `clang-tidy`'s `modernize-use-designated-initializers` reports positional braces; it doesn't see parenthesized initialization.
- Prefer Vulkan-Hpp RAII types (`vk::raii::*`), and VMA-Hpp's (`vma::raii::Allocator`, `vma::raii::Buffer`, `vma::raii::Image`) for VMA. Don't call the VMA C API directly.
- Code is largely uncommented. Don't add doc comments or comments that restate the code; comment only facts the code can't show (a precondition, a cross-file invariant, a spec reference, a license attribution).
- No speculative code: no unused enum values, helpers, or abstraction layers for things that don't exist yet.

## Working conventions

- Work in small, reviewable steps. For a multi-part change, propose an ordered list of steps first; each step touches few files and leaves the app building and running. Stop after each step for review.
- Commit only when asked. Commit messages are a single short subject line (e.g. `simplify camera transform extraction`), no body.
- One branch per topic. Don't merge or push; the user does that.
- Base non-obvious code (math, API integration, synchronization) on a readable, non-LLM reference that is actively maintained (commits in the last 12 months): official examples (`third_party/imgui/examples/`), maintained libraries (nvpro_core2), the Vulkan spec or the Khronos Vulkan Guide. Cite file:line in the plan or conversation, not in code, and point out deviations.
- Prefer local docs: SDK sources in `$VULKAN_SDK/../source/` (`Vulkan-ValidationLayers/docs/`, `Vulkan-Loader/docs/`, `VulkanMemoryAllocator/docs/`); the spec at `/usr/share/doc/vulkan/vkspec.html`, reference pages in `/usr/share/doc/vulkan/man/html/`.
- Validation layer settings come only from Vulkan Configurator (syncval on); ask the user to change them. Debug builds request the layer by default; `--validation` / `--no-validation` override that and the app exits if it's unavailable, but vkconfig can still force it on. A clean syncval run doesn't prove there's no hazard: it never reported the missing per-frame depth WAW barrier (checked 2026-11-26).
- Smoke test: `timeout 10 ./build/debug/nienna --exit-after-frames 200 [model]` should exit 0 (124 means it hung), with no `Validation Error` or `SYNC-HAZARD` in the output. The user checks visuals.
- Synchronization: write barriers inline for now; don't add new synchronization abstractions. Image layouts are tracked by the image's owner (`Swapchain::imageLayouts`, `DepthTarget::layout`), as a stopgap until a barrier abstraction exists.

## Architecture

Ownership flows top-down from `src/main.cpp`, which currently wires everything together.

1. **`RenderContext`** owns the Vulkan core objects in order: `Instance`, `Surface`, `PhysicalDevice`, `Device` (queues), `Allocator` (VMA), `Swapchain` and `RenderTargets` (depth, etc.). `main.cpp` passes in the required device extensions.
2. **Asset loading** has two layers:
   - `GltfLoader` (`getAsset`) converts fastgltf data into a CPU-side **`RenderAsset`**: nodes with TRS, meshes and primitives, materials, textures and cameras.
   - `buildSceneView` flattens the active scene's node hierarchy into a **`SceneView`**: `NodeInstance`s with world matrices, `DrawItem`s and `CameraInstance`s. `main.cpp` then appends a default camera framed on the scene AABB, which is always the last entry in `asset.cameras`.
3. **`RenderableResources`** uploads a `RenderAsset` and `SceneView` to the GPU. It creates vertex and index buffers, texture images with both sRGB and linear views, deduplicated samplers (via `samplerCache`), and the materials SSBO (see `MaterialPacking`). It also writes each frame's descriptor set.
4. **`Renderer`** owns the pipeline, descriptor pool and layout (`ShaderInterface`), plus a **`FrameContext`**. `FrameContext` holds frames-in-flight state: per-frame command buffers, a frame UBO and node-instance SSBO, and descriptor sets, synchronized by a single timeline semaphore. Each frame runs `beginFrame()` (which recreates the swapchain if flagged, then returns false to skip the frame when acquire fails, e.g. out of date), then the app updates the UBO, SSBO and descriptors, then `render()` (scene pass), `beginUiPass()`/`endUiPass()` (UI pass) and `endFrame()` (submit and present). It uses dynamic rendering, with no render passes. `main.cpp` wraps each pass in a block with a debug label and a `TracyVkZone`; the Tracy GPU context is created and collected there. Barriers are written inline in `Renderer`.
5. **`ImGuiLayer`** owns the Dear ImGui context and its SDL3 and Vulkan backends, set up after `Renderer` and destroyed before it. `main.cpp` calls `ui.beginFrame()` only after `renderer.beginFrame()` succeeds, and `ui.record(renderer.cmd())` inside the UI pass: a color-only pass on the swapchain image (`loadOp` LOAD, no depth), preceded by an inline barrier ordering it after the scene pass.

### CPU/GPU shared interface

`include/ShaderInterfaceTypes.hpp` is compiled as both C++ and Slang (`#include`d by `shaders/mesh_basepass.slang`). It defines the descriptor binding indices (`kBinding*`), and the UBO, SSBO and push-constant structs, with `static_assert`s on size and alignment. Shaders are compiled with `-force-glsl-scalar-layout`.

When changing these structs or bindings, keep the following in sync:
- the struct definitions and their `static_assert`s
- the `ShaderInterfaceDescription` built in `main.cpp`, which sets descriptor types, counts and stages. Texture arrays are sized by `asset.textures.size()`.
- `RenderableResources::updateDescriptorSet`
- the vertex input layout in `Pipeline.cpp`, which must match the `VSInput` locations in the shader (position, normal, tangent, uv0, uv1, color)

### Stale files

`include/Application.hpp`, `shaders/shader.vert` and `shader.frag`, and the other `.slang` files besides `mesh_basepass.slang` are unused. Don't delete or edit them unless asked.

## Known issues

- The shader's missing-normal fallback (`dot(N, N) < 1e-5`) runs after `normalize()`, which gives NaN for a zero normal, so it never fires; models without `NORMAL` get NaN lighting.
- `Swapchain::createSwapchain` throws on a zero extent, and nothing catches it. Minimizing (on Windows) or resizing to zero height crashes when the swapchain is recreated.
- `Renderer::beginFrame` treats `eSuboptimalKHR` from acquire as failure and returns without waiting on the acquire semaphore, leaving it pending; the next acquire reuses it.
- The pipeline bakes in back-face culling and no blending; materials' `cullMode`, `alphaBlendEnable` and `alphaMaskEnable` are loaded but never applied, and the shader doesn't discard below alpha cutoff.
- The shader transforms normals by the plain model matrix (wrong under non-uniform scale).
- `findDepthFormat` prefers D16.
- Textures are uploaded without mipmaps.
- `sceneColorLdr` is allocated and recreated but never rendered to; `reflectShader`'s result is discarded; `processEvents` and `chooseSurfaceFormat` in `main.cpp` are unused.
- Device creation requires unused extensions (e.g. `VK_EXT_host_image_copy`) and enables every supported feature.
- The glTF parser declares IOR, specular and clearcoat but the loader never reads them; `KHR_texture_transform` isn't parsed.
- On Windows the debug callback shows a message box instead of printing.
- ImGui colors look washed out: the swapchain is sRGB, and ImGui's colors assume a non-sRGB target.
- An empty scene (no draws) gives a NaN default camera: `computeSceneAABB` returns an empty `AABB` (min +∞, max −∞), which `addDefaultCameraInstance` uses as-is.
- The swapchain color format is read once at startup by both the main pipeline and `ImGuiLayer`. If swapchain recreation picked a different format, neither would be rebuilt.
