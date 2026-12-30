# Nienna

WIP C++26 real-time 3D renderer and glTF 2.0 viewer targeting Vulkan 1.4

## Features

* physically based glTF 2.0 rendering, with image-based and punctual lighting
* Vulkan 1.4 with shader objects, a descriptor heap and dynamic rendering
* morph targets and skinning in a compute shader
* puts triangles on screen
  * many of them, in fact

## Rendered with Nienna

Assets from KhronosGroup/glTF-Sample-Assets:
<img width="800" height="600" alt="Damaged helmet lit by the field environment" src="https://github.com/user-attachments/assets/388fe432-b327-4e49-a41f-0536e43e1ce2" />

<img width="800" height="600" alt="Toy Car lit by the doge2 environment" src="https://github.com/user-attachments/assets/18b7fa98-739d-4711-b844-00808e790be3" />

<img width="260" height="195" alt="Duck, shaded" src="https://github.com/user-attachments/assets/e6c2b55b-7985-4df0-b3ae-1360239aa163" />
<img width="260" height="195" alt="Duck, normals view" src="https://github.com/user-attachments/assets/3fa8f838-234f-4e48-8e9c-781ff6fcc8e0" />
<img width="260" height="195" alt="Duck, wireframe view" src="https://github.com/user-attachments/assets/553264a6-f45a-4761-85fb-08594ab3feed" />

<img width="800" height="600" alt="Cesium Man walking, a skinned mesh animation" src="https://github.com/user-attachments/assets/9e35f874-99cd-42da-9dbe-e450d1821bca" />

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

## Built with

C++26, Vulkan 1.4 and Slang, with SDL3, fastgltf, Dear ImGui and Tracy.

## Building and running

nienna builds with CMake presets (`debug`, `release` and `profile`) and GCC, and compiles its Slang shaders to SPIR-V as part of the build. It needs the Vulkan SDK, SDL3, fmt and glm; the other libraries are git submodules.

```bash
git submodule update --init --recursive
cmake --preset release && cmake --build --preset release
./build/release/nienna path/to/model.gltf
```

It needs a GPU and driver with recent Vulkan extensions, including `VK_EXT_descriptor_heap` and `VK_EXT_shader_object`. The `profile` preset adds CPU and GPU profiling with Tracy.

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

The files in `environments/` are from [glTF Sample Environments](https://github.com/KhronosGroup/glTF-Sample-Environments). Its README gives these sources for the original images:

* `field`: https://www.hdri-hub.com/hdrishop/freesamples/freehdri/item/116-hdr-040-field-free
* `doge2`: http://gl.ict.usc.edu/data/highresprobes/
* `neutral`: none given

The sources of the shaders' algorithms are listed under [Algorithms](#algorithms), and the licenses of third-party code are in [ATTRIBUTIONS.md](ATTRIBUTIONS.md).
