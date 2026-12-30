# Nienna

WIP C++26 real-time 3D renderer and glTF 2.0 viewer targeting Vulkan 1.4

## Current features

* Vulkan 1.4 dynamic rendering with descriptor heap, shader objects and unified image layouts
* glTF 2.0 metallic-roughness PBR with normal, occlusion and emissive maps, alpha blending
* node, skinning and morph target animation
* image-based lighting from a prefiltered environment, with Khronos PBR Neutral tone mapping
* multisample antialiasing at the highest sample count the GPU supports
* debug views (normals, tangents, wireframe, material channels), cycled with `]`
* puts triangles on screen
  * many of them, in fact

## Rendered with Nienna

Assets from KhronosGroup/glTF-Sample-Assets:
<img width="800" height="600" alt="Duck, shaded" src="https://github.com/user-attachments/assets/e6c2b55b-7985-4df0-b3ae-1360239aa163" />
<img width="800" height="600" alt="Duck, normals view" src="https://github.com/user-attachments/assets/3fa8f838-234f-4e48-8e9c-781ff6fcc8e0" />
<img width="800" height="600" alt="Duck, wireframe view" src="https://github.com/user-attachments/assets/553264a6-f45a-4761-85fb-08594ab3feed" />
<img width="800" height="600" alt="Damaged Helmet lit by the field environment" src="https://github.com/user-attachments/assets/ce092bf5-f467-418d-a6c8-e0d54091882d" />
<img width="800" height="600" alt="Toy Car lit by the doge2 environment" src="https://github.com/user-attachments/assets/18b7fa98-739d-4711-b844-00808e790be3" />
<img width="800" height="600" alt="Cesium Man walking, a skinned mesh animation" src="https://github.com/user-attachments/assets/9e35f874-99cd-42da-9dbe-e450d1821bca" />

## Acknowledgements

Projects that helped in writing nienna:

* [Khronos Vulkan Tutorial](https://github.com/KhronosGroup/Vulkan-Tutorial)
* [Vulkan Samples](https://github.com/KhronosGroup/Vulkan-Samples)
* [glTF Sample Renderer](https://github.com/KhronosGroup/glTF-Sample-Renderer)
* [Khronos PBR Neutral tone mapper](https://github.com/KhronosGroup/ToneMapping)
* [vk_minimal_latest](https://github.com/nvpro-samples/vk_minimal_latest) and [nvpro_core2](https://github.com/nvpro-samples/nvpro_core2), by NVIDIA
* [Vulkan examples](https://github.com/SaschaWillems/Vulkan), by Sascha Willems
* [3D Graphics Rendering Cookbook, 2nd edition](https://github.com/PacktPublishing/3D-Graphics-Rendering-Cookbook-Second-Edition)

Specifications and documentation used as reference:

* [Vulkan documentation](https://docs.vulkan.org) and [specification](https://github.com/KhronosGroup/Vulkan-Docs)
* [glTF 2.0 specification and extensions](https://github.com/KhronosGroup/glTF)

The files in `environments/` are from [glTF Sample Environments](https://github.com/KhronosGroup/glTF-Sample-Environments) and are unchanged. Its README gives these sources for the original images:

* `field`: https://www.hdri-hub.com/hdrishop/freesamples/freehdri/item/116-hdr-040-field-free
* `doge2`: http://gl.ict.usc.edu/data/highresprobes/
* `neutral`: none given

The sources of the shaders' algorithms are listed under [Algorithms](#algorithms), and the licenses of third-party code are in [ATTRIBUTIONS.md](ATTRIBUTIONS.md).

## Build

Requirements:

* the Vulkan SDK (1.4.x), set up so `VULKAN_SDK` is set and `slangc` is on your `PATH` (e.g. by sourcing the SDK's `setup-env.sh`)
* SDL3, fmt and glm (system packages)
* CMake 3.25 or newer, a C++26 compiler, and Ninja

```bash
git submodule update --init --recursive
cmake --preset debug
cmake --build --preset debug
```

Debug builds go in `build/debug/`. A `release` preset is also available; it builds into `build/release/`.

## Run

From the repository root:

```bash
./build/debug/nienna [path/to/model.gltf]
```

With no arguments it loads the Duck from glTF-Sample-Assets. Each binary loads the shaders its own preset compiled, from `build/<preset>/_autogen/`, so run it from the repository root. `--environment` picks the lighting: `neutral` (the default), `field` or `doge2`. `--background-blur` sets how blurred it looks behind the model, from `0` (sharp) to `1`. `]` cycles debug views, `F6` cycles glTF scenes, `C` cycles cameras. Click to capture the mouse and look around, `Esc` releases it, `W`/`A`/`S`/`D` move and `Q`/`E` go down and up. Run with `--help` to list the arguments and their defaults.

## Profile

The `profile` preset builds with Tracy enabled (`RelWithDebInfo`, into `build/profile/`). Tracy runs on demand, so it records only while a viewer is connected.

```bash
cmake --preset profile && cmake --build --preset profile
./build/profile/nienna path/to/model.gltf
```

The viewer must be built from the same Tracy version as the client (the `third_party/tracy` submodule), since the network protocol changes between releases:

```bash
cmake -G Ninja -B build/tracy-tools/profiler -S third_party/tracy/profiler -DCMAKE_BUILD_TYPE=Release
cmake --build build/tracy-tools/profiler
./build/tracy-tools/profiler/tracy-profiler
```

The command-line tools in `third_party/tracy/capture` and `third_party/tracy/csvexport` build the same way.

## Tools & Libraries

* C++26
* Vulkan 1.4
* VulkanSDK 1.4.363, with the validation layers and Vulkan Configurator
* Vulkan-Hpp RAII bindings
* shaders written in Slang
* SDL3 windowing and event handling
* glTF 2.0 loading with fastgltf
* VulkanMemoryAllocator, with VulkanMemoryAllocator-Hpp C++ bindings
* texture loading with stb_image
* KTX2 environment loading with libktx (KTX-Software)
* glm for math, fmt for formatting
* command-line parsing with CLI11
* profiling with Tracy

Tested on Manjaro KDE Linux 26.1.3 with:

* GCC 16.2.1 with C++26
* CMake 4.4.4
* VulkanSDK 1.4.363.1
* SDL3 3.4.18-1
* fmt 12.2.0-1
* glm 1.0.3-1

## Algorithms

Materials, lights and animation follow the [glTF 2.0 specification and its extensions](https://github.com/KhronosGroup/glTF). Image-based lighting follows the [glTF Sample Renderer](https://github.com/KhronosGroup/glTF-Sample-Renderer).

| Function | Source |
| --- | --- |
| `distributionGgx` | Trowbridge and Reitz 1975; Walter et al. 2007 |
| `visibilitySmithGgx` | Smith 1967; Heitz 2014 |
| `fresnelSchlickWeight` | Schlick 1994 |
| `importanceSampleGgx` | Walter et al. 2007; Karis 2013 |
| `integrateBrdf`, `splitSum` | Karis 2013 |
| `hammersley`, `radicalInverseVdC` | Dammertz; Pharr, Jakob and Humphreys |
| `mapNormalMikkTSpace` | Mikkelsen, MikkTSpace |
| `rangeAttenuation`, `spotAttenuation` | `KHR_lights_punctual` |
| `transformUv` | `KHR_texture_transform` |

References:

* Burley 2012, "Physically Based Shading at Disney"
* Cook and Torrance 1982, "A Reflectance Model for Computer Graphics"
* Dammertz, "Hammersley Points on the Hemisphere": http://holger.dammertz.org/stuff/notes_HammersleyOnHemisphere.html
* Heitz 2014, "Understanding the Masking-Shadowing Function in Microfacet-Based BRDFs"
* Karis 2013, "Real Shading in Unreal Engine 4"
* Mikkelsen, MikkTSpace: https://github.com/mmikk/MikkTSpace
* Pharr, Jakob and Humphreys, "Physically Based Rendering: From Theory to Implementation"
* Schlick 1994, "An Inexpensive BRDF Model for Physically-based Rendering"
* Smith 1967, "Geometrical Shadowing of a Random Rough Surface"
* Torrance and Sparrow 1967, "Theory for Off-Specular Reflection From Roughened Surfaces"
* Trowbridge and Reitz 1975, "Average Irregularity Representation of a Rough Surface for Ray Reflection"
* Walter et al. 2007, "Microfacet Models for Refraction through Rough Surfaces"
