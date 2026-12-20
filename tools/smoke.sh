#!/usr/bin/env bash
set -u

binary=${1:-./build/debug/nienna}
models=third_party/glTF-Sample-Assets/Models

runs=(
    # Heavy forward scene: many textures and materials, alpha mask, overlapping frames.
    "Sponza/glTF/Sponza.gltf"

    # GLB, sampler wrap and mip variants, matrix nodes.
    "TextureSettingsTest/glTF-Binary/TextureSettingsTest.glb"

    # Mip blits with odd sizes, data URIs.
    "BoxTexturedNonPowerOfTwo/glTF-Embedded/BoxTexturedNonPowerOfTwo.gltf"

    # Opaque and transparent lists, blend pipeline.
    "AlphaBlendModeTest/glTF/AlphaBlendModeTest.gltf"

    # Generated indices, no material, no normals, default camera.
    "TriangleWithoutIndices/glTF/TriangleWithoutIndices.gltf"

    # Node rotation animation, LINEAR.
    "AnimatedTriangle/glTF/AnimatedTriangle.gltf"
    "AnimatedCube/glTF/AnimatedCube.gltf"

    # Translation and rotation, LINEAR, on separate nodes; the rotation starts at 1.25 s.
    "BoxAnimated/glTF/BoxAnimated.gltf"

    # STEP, LINEAR and CUBICSPLINE on translation, rotation and scale, one animation per cube, all playing at once.
    "InterpolationTest/glTF/InterpolationTest.gltf"

    # Morph targets with animated weights.
    "AnimatedMorphCube/glTF/AnimatedMorphCube.gltf"

    # Morph targets on a primitive without normals (generated flat normal deltas).
    "SimpleMorph/glTF/SimpleMorph.gltf"

    # Many morph targets on one primitive.
    "MorphStressTest/glTF/MorphStressTest.gltf"

    # Morph targets on several primitives of one mesh.
    "MorphPrimitivesTest/glTF/MorphPrimitivesTest.gltf"

    # Smallest skin: two joints, animated.
    "SimpleSkin/glTF/SimpleSkin.gltf"

    # Skinned mesh with several animations.
    "Fox/glTF/Fox.gltf"

    # Skinned mesh; the node's own transform does not apply to it.
    "CesiumMan/glTF/CesiumMan.gltf"

    # Skinned mesh with uint16 joint indices.
    "BrainStem/glTF/BrainStem.gltf"

    # Skinned mesh; the node's own transform does not apply to it.
    "RiggedFigure/glTF/RiggedFigure.gltf"

    # Several skins; one mesh used by several nodes with different skins.
    "RecursiveSkeletons/glTF/RecursiveSkeletons.gltf"

    # Frame without the UI pass; wireframe is the only view mode with its own pipeline state.
    "Duck/glTF/Duck.gltf|--no-ui --view-mode wireframe"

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
