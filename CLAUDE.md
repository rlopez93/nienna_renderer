# CLAUDE.md

WIP Vulkan 1.4 glTF viewer in C++26.

## Build and run

The Vulkan SDK must be sourced first (`VULKAN_SDK` set, `slangc` on `PATH`).

```bash
cmake --preset debug && cmake --build --preset debug   # or the release preset
./build/debug/nienna [model.gltf]                      # run from the repo root (default paths are relative); loads the shaders its own preset compiled
```

- `compile_commands.json` is written to the build dir.
- New `.cpp` files and shaders must be added to `CMakeLists.txt` (shaders to `SHADER_SOURCES`; each compiles to `build/<preset>/_autogen/<name>.slang.spv`).
- Third-party code is included as system headers (`SYSTEM`); include new third-party code the same way.
- nienna's own code builds with the warning flags in `CMakeLists.txt` (`target_compile_options`), without `-Werror`; keep it warning-free. Third-party sources compiled into the target get `-w`.

## Code style

- Trailing return types on functions and lambdas (`auto f() -> T`, `[](int x) -> float {...}`). `auto` for every local, however short the type (`auto const count = std::uint32_t{0}`); keep the `*` in `auto*`.
- Designated initializers for every aggregate, including single-member ones (`Foo{.value = 1}`).
- C++26 with GCC only: use C++26 features where they fit (member `variant.visit` with a local `overloads` helper); never work around clang or clangd.
- Vulkan-Hpp and VMA-Hpp structs and unions are aggregates (`VULKAN_HPP_NO_STRUCT_CONSTRUCTORS`, `VULKAN_HPP_NO_UNION_CONSTRUCTORS`): never initialize them positionally, including untyped `{...}`, `emplace_back(a, b)` and `vk::Viewport(...)`, because positional initialization fills `sType` (or a union's first member) first and compiles into an invalid value. Name the union member (`vk::ResourceDescriptorDataEXT{.pImage = &imageInfo}`, `.clearValue = {.color = {.float32 = ...}}`). Use setters only for count-and-pointer array fields (`vk::DependencyInfo{}.setImageMemoryBarriers(barrier)`).
- Use RAII types (`vk::raii::*`, `vma::raii::*`); never the VMA C API.
