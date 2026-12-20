# CLAUDE.md

WIP Vulkan 1.4 glTF viewer in C++26. See README.md for the feature list, dependencies and tested versions.

## Build and run

The Vulkan SDK must be sourced first (`VULKAN_SDK` set, `slangc` on `PATH`).

```bash
cmake --preset debug && cmake --build --preset debug   # or the release preset
./build/debug/nienna [model.gltf]                      # run from the repo root (default paths are relative); loads the shaders its own preset compiled
```

- `compile_commands.json` is written to the build dir.
- New `.cpp` files and shaders must be added to `CMakeLists.txt` (shaders to `SHADER_SOURCES`; each compiles to `build/<preset>/_autogen/<name>.slang.spv`).
- Third-party code is included as system headers (`SYSTEM`); include new third-party code the same way.
- nienna's own code builds with the warning flags in `CMakeLists.txt` (`target_compile_options`), without `-Werror`; keep both builds warning-free. Third-party sources compiled into the target get `-w`.

## Testing

There are no unit tests. `tools/smoke.sh [binary]` runs every listed model and flag combination for 200 frames and fails on crashes, hangs, validation messages, or if synchronization validation is off (turn it on with Vulkan Configurator); it doesn't check rendering output. `tools/resize-test.sh` checks swapchain recreation (KDE Wayland, needs kdotool).

## Code style

- Format with the repo's `.clang-format`.
- Trailing return types on functions and lambdas (`auto f() -> T`, `[](int x) -> float {...}`). `auto` for every local, however short the type (`auto const count = std::uint32_t{0}`); keep the `*` in `auto*`.
- Designated initializers for every aggregate, including single-member ones (`Foo{.value = 1}`).
- C++26 with GCC only: use C++26 features where they fit (member `variant.visit` with a local `overloads` helper); never work around clang or clangd.
- Vulkan-Hpp and VMA-Hpp structs and unions are aggregates (`VULKAN_HPP_NO_STRUCT_CONSTRUCTORS`, `VULKAN_HPP_NO_UNION_CONSTRUCTORS`): never initialize them positionally, including untyped `{...}`, `emplace_back(a, b)` and `vk::Viewport(...)`, because positional initialization fills `sType` (or a union's first member) first and compiles into an invalid value. Name the union member (`vk::ResourceDescriptorDataEXT{.pImage = &imageInfo}`, `.clearValue = {.color = {.float32 = ...}}`). Use setters only for count-and-pointer array fields (`vk::DependencyInfo{}.setImageMemoryBarriers(barrier)`).
- Use RAII types (`vk::raii::*`, `vma::raii::*`); never the VMA C API.

## Architecture

`include/ShaderInterfaceTypes.hpp` is shared by C++ and Slang with scalar layout: no implicit padding (an explicit `u32 pad` field is fine) and no `bool`. When changing its structs, keep in sync `PushData` as filled in `ForwardRenderer::record` and `recordDraw`, `TextureInfoData` as filled in `DeviceAsset.cpp`, and the vertex input layout in `ForwardRenderer::record`, which must match the shader's `VSInput` locations.
