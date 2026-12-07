# CLAUDE.md

WIP Vulkan 1.4 glTF viewer in C++26. See README.md for the feature list, dependencies and tested versions.

## Build and run

The Vulkan SDK must be sourced first (`VULKAN_SDK` set, `slangc` on `PATH`).

```bash
cmake --preset debug && cmake --build --preset debug   # or the release preset
./build/debug/nienna [model.gltf] [shader.spv]         # run from the repo root (default paths are relative)
```

- There are no tests. There is no lint target either, but `.clang-tidy` and `.clang-format` are configured, and `compile_commands.json` is written to the build dir. For example, run `clang-tidy -p build/debug src/Foo.cpp`. Pass only our own sources, never `third_party/`. Third-party code is included as system headers (`add_subdirectory(... SYSTEM)` and `target_include_directories(nienna SYSTEM ...)`), so clang-tidy skips its headers (`SystemHeaders: false`); include new third-party code the same way. Static analyzer (`clang-analyzer-*`) and compiler-warning (`clang-diagnostic-*`) findings in third-party headers still print when our code reaches them (fastgltf `EnumCastOutOfRange`); ignore them.
- Source files are listed explicitly in `CMakeLists.txt`, so new `.cpp` files must be added there. Shaders are listed explicitly too (`SHADER_SOURCES`); each is compiled to `build/<preset>/_autogen/<name>.slang.spv`.
- VMA comes from the SDK (`$VULKAN_SDK/include/vma/`). The `third_party/VulkanMemoryAllocator-Hpp` submodule must be on the tag whose own `VulkanMemoryAllocator` submodule pins the same VMA commit as the SDK (`v3.4.0+3` ↔ `3aa9212` for SDK 1.4.363); a mismatch fails to compile. Its nested submodule isn't used.
- The `profile` preset (`build/profile/`) is `RelWithDebInfo` with on-demand Tracy; pass it `build/profile/_autogen/mesh_basepass.slang.spv`. Without the GUI, start `build/tracy-tools/capture/tracy-capture -o out.tracy` before the app, then run `build/tracy-tools/csvexport/tracy-csvexport` on it (`-F` frames, `-g` GPU zones). Build the tools per README.md.

## Code style

- Format with clang-format, using the repo's `.clang-format`.
- Use trailing return types (`auto f() -> T`) and `auto` for locals.
- Use designated initializers for config and data structs.
- Vulkan-Hpp and VMA-Hpp structs are aggregates (`VULKAN_HPP_NO_STRUCT_CONSTRUCTORS`). Initialize them with designated initializers, and use setters only for array fields that take a count and pointer (`vk::DependencyInfo{}.setImageMemoryBarriers(barrier)`). Never initialize them positionally, including nested or untyped `{...}` and constructor-style arguments (`emplace_back(a, b)`, `vk::Viewport(...)`): positional aggregate initialization fills `sType` first, compiles, and silently produces an invalid struct. `clang-tidy`'s `modernize-use-designated-initializers` reports positional braces; it doesn't see parenthesized initialization. Vulkan-Hpp unions (`vk::ResourceDescriptorDataEXT`) can't take designated initializers; set their member with its setter (`vk::ResourceDescriptorDataEXT{}.setPImage(&imageInfo)`).
- Prefer Vulkan-Hpp RAII types (`vk::raii::*`), and VMA-Hpp's (`vma::raii::Allocator`, `vma::raii::Buffer`, `vma::raii::Image`) for VMA. Don't call the VMA C API directly.
- Code is largely uncommented. Don't add doc comments or comments that restate the code; comment only facts the code can't show (a precondition, a cross-file invariant, a spec reference, a license attribution).
- No speculative code: no unused enum values, helpers, or abstraction layers for things that don't exist yet.
- Naming: CPU-side asset types use the glTF term (`Node`, `Primitive`, `TextureInfo`); types that own Vulkan resources mirroring a CPU-side type take a `Device` prefix (`DeviceAsset`, `DevicePrimitive`, `DeviceTexture`); structs whose layout is shared with Slang take that type's name plus `Data` (`MaterialData`, `MeshInstanceData`), while shader-only structs are named by role (`FrameUniforms`, `PushData`); wrappers of a Vulkan object take its name (`Instance`, `Swapchain`). Renderer-side code refers to Views; `Camera` is the glTF term, used only on the asset and scene side.

## Working conventions

- Keep changes small and reviewable: each commit touches few files and leaves the app building and running.
- Commit messages are a single short subject line (e.g. `simplify camera transform extraction`), with no body other than trailers such as `Co-Authored-By:`.
- One branch per topic.
- Test with the validation layer's synchronization validation (syncval) enabled. Debug builds request the layer by default; `--validation` / `--no-validation` override that and the app exits if it's unavailable, but vkconfig can still force it on. A clean syncval run doesn't prove there's no hazard: it never reported the missing per-frame depth WAW barrier (checked 2026-11-26).
- Smoke test: `tools/smoke.sh [binary]` (default `./build/debug/nienna`) runs each model and flag combination it lists for 200 frames (`--exit-after-frames`) and prints only failures and a pass count. A run fails on a nonzero exit (124 means it hung), `Validation Error`, or `SYNC-HAZARD`. It takes about 15 seconds. It doesn't check rendering output. A single model: `timeout 10 ./build/debug/nienna --exit-after-frames 200 [model]`. After each change, run the fewest models that exercise every code path the change reaches (Duck alone for edits that can't change output). Run the full set when the change reaches code that many runs exercise differently (renderer, synchronization, descriptors, shaders, per-frame buffers), or when unsure.
- Synchronization: write barriers inline for now; don't add new synchronization abstractions. Images stay in `GENERAL` (`VK_KHR_unified_image_layouts`), so barriers are memory dependencies; the only layout changes are `UNDEFINED`→`GENERAL` (swapchain image and depth at the start of each frame, textures before upload) and `GENERAL`→`PRESENT_SRC_KHR` before present.

## Architecture

Ownership flows top-down from `src/main.cpp`, which currently wires everything together.

1. **`RenderContext`** owns the Vulkan core objects in order: `Instance`, `Surface`, `PhysicalDevice`, `Device` (queues), `Allocator` (VMA), `Swapchain` and `RenderTargets` (depth, etc.). `main.cpp` passes in the required device extensions.
2. **Asset loading** has two layers:
   - `GltfLoader` (`getAsset`) converts fastgltf data into a CPU-side **`Asset`**: nodes with TRS, meshes and primitives, materials, textures and cameras.
   - `buildScene` flattens the default scene's node hierarchy into a **`Scene`**: `MeshInstance`s with global matrices, `DrawItem`s and `CameraInstance`s. Draws are split by material into `opaqueDraws` (OPAQUE and MASK) and `transparentDraws` (BLEND); each `DrawItem` carries its material's cull mode and a front face from the sign of the node's global-matrix determinant. `main.cpp` then calls `addDefaultCameraInstance` (`Scene.cpp`), which appends a camera instance framed on the scene AABB as the last entry in `cameraInstances`. Each frame `makeView` (`View.cpp`) builds a `View` (view-projection matrix, position, forward) from the active camera, and `computeTransparentOrder` fills `View::transparentOrder`: indices into `transparentDraws`, farthest first by view-axis depth (`dot(center − position, forward)`, correct for orthographic cameras too), stable so ties keep extraction order. A draw's center is the center of its primitive's `localBounds` (computed once at load) transformed by its mesh instance's matrix.
3. **`DeviceAsset`** uploads an `Asset` to the GPU. It creates vertex and index buffers, texture images with both sRGB and linear views, deduplicated samplers (via `samplerCache`) written to descriptor-heap slots, and the materials SSBO (see `MaterialPacking`).
4. **`Renderer`** owns the descriptor heap and shader objects, plus a **`FrameContext`**. `FrameContext` holds frames-in-flight state: per-frame command buffers and a frame UBO and mesh-instance SSBO (addressed through buffer device addresses), synchronized by a single timeline semaphore. Each frame runs `beginFrame()` (which recreates the swapchain if flagged, then returns false to skip the frame when acquire fails, e.g. out of date), then the app updates the UBO and SSBO, then `render(view, scene, deviceAsset)` (scene pass, reading draws from `Scene` and the transparent order from `View`), `beginUiPass()`/`endUiPass()` (UI pass) and `endFrame()` (submit and present). It uses dynamic rendering, with no render passes. The scene pass shades with the glTF metallic-roughness BRDF (`Specification.adoc` Appendix B) from one directional light, with V from `FrameUniforms::viewPosition`; a roughness of 0 takes the spec's mirror path, so the light adds no specular. Cull mode and front face are dynamic state set per draw in `recordDraw`; blend enable and depth write are set once per list in `render()` (opaque in list order, then transparent in `View::transparentOrder` with blending on and depth writes off). `main.cpp` wraps each pass in a block with a debug label and a `TracyVkZone`; the Tracy GPU context is created and collected there. Barriers are written inline in `Renderer`.
5. **`ImGuiLayer`** owns the Dear ImGui context and its SDL3 and Vulkan backends, set up after `Renderer` and destroyed before it. `main.cpp` calls `ui.beginFrame()` only after `renderer.beginFrame()` succeeds, and `ui.record(renderer.cmd())` inside the UI pass: a color-only pass on the swapchain image (`loadOp` LOAD, no depth), preceded by an inline barrier ordering it after the scene pass.

### CPU/GPU shared interface

`include/ShaderInterfaceTypes.hpp` is compiled as both C++ and Slang (`#include`d by `shaders/mesh_basepass.slang`). It defines the descriptor binding indices (`kBinding*`), and the UBO, SSBO and push-constant structs. Shaders are compiled with `-force-glsl-scalar-layout`, and the device needs `scalarBlockLayout` (required by Vulkan 1.4), so C++ and Slang share the natural layout: the structs carry no padding or `alignas`. On the C++ side, `static_assert`s check that `float` and the glm types are packed floats, and `-Wpadded` is an error inside the header (GCC and Clang only), so a new field that makes C++ insert padding fails to compile. Don't use `bool` in these structs: it is 1 byte in C++ and 4 in Slang, and consecutive `bool`s slip past `-Wpadded`; use `u32`.

When changing these structs, keep the following in sync:
- the struct definitions
- `PushData` as filled in `Renderer::render` and `recordDraw`, and `TextureInfoData` as filled in `MaterialPacking.cpp`
- the vertex input layout in `Renderer::setSceneState`, which must match the `VSInput` locations in the shader (position, normal, tangent, uv0, uv1, color)

### Stale files

`include/Application.hpp` is unused. Leave it as it is.

## Known issues

- `Swapchain::createSwapchain` throws on a zero extent, and nothing catches it. Minimizing (on Windows) or resizing to zero height crashes when the swapchain is recreated.
- `Renderer::beginFrame` treats `eSuboptimalKHR` from acquire as failure and returns without waiting on the acquire semaphore, leaving it pending; the next acquire reuses it.
- Transparent draws are sorted per draw by one center each, not per pixel, so intersecting blended surfaces, a blended mesh that overlaps itself on screen, and a double-sided blended material's back faces over its front faces can still composite in the wrong order.
- `findDepthFormat` prefers D16.
- `sceneColorLdr` is allocated and recreated but never rendered to; `reflectShader`'s result is discarded; `processEvents` and `chooseSurfaceFormat` in `main.cpp` are unused.
- The glTF parser declares IOR, specular and clearcoat but the loader never reads them; `KHR_texture_transform` isn't parsed.
- On Windows the debug callback shows a message box instead of printing.
- ImGui colors look washed out: the swapchain is sRGB, and ImGui's colors assume a non-sRGB target.
- An empty scene (no draws) gives a NaN default camera: `computeSceneAABB` returns an empty `AABB` (min +∞, max −∞), which `addDefaultCameraInstance` uses as-is.
- The swapchain color format is read once at startup by both the main pipeline and `ImGuiLayer`. If swapchain recreation picked a different format, neither would be rebuilt.
- The BRDF doesn't handle numeric extremes: a roughness factor below about 10⁻⁶ can overflow D, and L exactly opposite V leaves H undefined.
- MultiUVTest renders its top and front-left faces with their base colors but its front-right face black. It predates the 2026-11-29 refactor branches (`main` shows it too); the cause isn't investigated.
