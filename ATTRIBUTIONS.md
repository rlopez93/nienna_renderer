# Attributions

Libraries in `third_party/` carry their own licenses.

## Third-party code

* **glTF Sample Renderer**: https://github.com/KhronosGroup/glTF-Sample-Renderer. `integrateBrdf` and `importanceSampleGgx` in `shaders/brdf_table.slang`, translated to Slang and simplified. [Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0). Khronos credits https://bruop.github.io/ibl for some of this code.
* **Khronos PBR Neutral tone mapper**: https://github.com/KhronosGroup/ToneMapping. `toneMapPbrNeutral` in `shaders/common.slang`, translated to Slang. Copyright 2024 The Khronos Group, Inc. [Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0).
* **nvpro_core2** by NVIDIA: https://github.com/nvpro-samples/nvpro_core2. The distance fit in `addDefaultCameraInstance` in `src/SceneInstance.cpp`, adapted from `CameraManipulator::fit`. Copyright (c) 2018-2026, NVIDIA CORPORATION. [Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0).
* **3D Graphics Rendering Cookbook, 2nd edition**: https://github.com/PacktPublishing/3D-Graphics-Rendering-Cookbook-Second-Edition. The cube tables in `shaders/background.slang`. MIT License, below.
* **"Hammersley Points on the Hemisphere"** by Holger Dammertz: http://holger.dammertz.org/stuff/notes_HammersleyOnHemisphere.html. `radicalInverseVdC` and `hammersley` in `shaders/brdf_table.slang`, translated to Slang. [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/).

## MIT License (3D Graphics Rendering Cookbook)

> Copyright (c) 2024 Packt
>
> Permission is hereby granted, free of charge, to any person obtaining a copy
> of this software and associated documentation files (the "Software"), to deal
> in the Software without restriction, including without limitation the rights
> to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
> copies of the Software, and to permit persons to whom the Software is
> furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all
> copies or substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
> IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
> FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
> AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
> LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
> OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
> SOFTWARE.
