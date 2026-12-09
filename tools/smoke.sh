#!/usr/bin/env bash
set -u

binary=${1:-./build/debug/nienna}
models=third_party/glTF-Sample-Assets/Models

runs=(
    # Renderer, synchronization and swapchain baseline; Sponza and VirtualCity are the heavy scenes.
    "Duck/glTF/Duck.gltf"
    "Sponza/glTF/Sponza.gltf"
    "VirtualCity/glTF/VirtualCity.gltf"

    # GLB, wrap modes, mip filters and matrix nodes, with self-checking texture/sampler pairs.
    "TextureSettingsTest/glTF-Binary/TextureSettingsTest.glb"

    # Opaque and transparent lists, unset sampler filters, normal/occlusion/MR textures.
    "AlphaBlendModeTest/glTF/AlphaBlendModeTest.gltf"

    # Non-power-of-two mip chain and data URIs.
    "BoxTexturedNonPowerOfTwo/glTF-Embedded/BoxTexturedNonPowerOfTwo.gltf"

    # A mesh shared by mirrored nodes (negative determinant).
    "NegativeScaleTest/glTF/NegativeScaleTest.gltf"

    # Generated indices, no material, no normals, default camera.
    "TriangleWithoutIndices/glTF/TriangleWithoutIndices.gltf"
    "SimpleSparseAccessor/glTF/SimpleSparseAccessor.gltf"

    # Perspective and orthographic glTF cameras.
    "Cameras/glTF/Cameras.gltf"

    # defaultScene other than 0.
    "MultipleScenes/glTF/MultipleScenes.gltf"

    # TEXCOORD_1 and emissive.
    "MultiUVTest/glTF/MultiUVTest.gltf"

    # COLOR_0 as vec4 and as vec3.
    "VertexColorTest/glTF/VertexColorTest.gltf"
    "BoxVertexColors/glTF/BoxVertexColors.gltf"

    # A texture without a sampler and a URI with spaces.
    "Box With Spaces/glTF/Box With Spaces.gltf"

    # CLI flags and view modes.
    "Duck/glTF/Duck.gltf|--no-ui"
    "Duck/glTF/Duck.gltf|--view-mode normals"
    "Duck/glTF/Duck.gltf|--view-mode tangents"
    "Duck/glTF/Duck.gltf|--view-mode wireframe"
    "NegativeScaleTest/glTF/NegativeScaleTest.gltf|--view-mode normals"
    "NegativeScaleTest/glTF/NegativeScaleTest.gltf|--view-mode tangents"

    # No scene pass: the frame and UI pass alone.
    "Duck/glTF/Duck.gltf|--null"
)

if [[ ! -x $binary ]]; then
    echo "smoke: $binary not found; build first"
    exit 1
fi

failed=0
for run in "${runs[@]}"; do
    model=${run%%|*}
    flags=
    [[ $run == *"|"* ]] && flags=${run#*|}
    if [[ ! -f $models/$model ]]; then
        echo "FAIL $run: model missing"
        failed=$((failed + 1))
        continue
    fi
    [[ $flags == *--exit-after-frames* ]] || flags="--exit-after-frames 200 $flags"
    output=$(timeout 20 "$binary" "$models/$model" ${flags} 2>&1)
    status=$?
    problems=$(grep -E "Validation |messageIDName|SYNC-HAZARD" <<<"$output" \
        | grep -vE "CURRENT-VALIDATION-ENABLED|Current Validation Enabled:|VALIDATION-SETTINGS|^- Both GPU Assisted Validation|WARNING-Setting-Limit-Adjusted|^Warning: \{ Validation \}:")
    grep -qx "  - Synchronization" <<<"$output" || problems+="${problems:+$'\n'}syncval not enabled"
    if [[ $status -ne 0 || -n $problems ]]; then
        echo "FAIL $run: exit $status"
        [[ -n $problems ]] && head -5 <<<"$problems"
        failed=$((failed + 1))
    fi
done

echo "smoke: $((${#runs[@]} - failed))/${#runs[@]} passed"
[[ $failed -eq 0 ]]
