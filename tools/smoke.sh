#!/usr/bin/env bash
set -u

binary=${1:-./build/debug/nienna}
models=third_party/glTF-Sample-Assets/Models

runs=(
    "Duck/glTF/Duck.gltf"
    "Sponza/glTF/Sponza.gltf"
    "VirtualCity/glTF/VirtualCity.gltf"
    "TextureSettingsTest/glTF-Binary/TextureSettingsTest.glb"
    "AlphaBlendModeTest/glTF/AlphaBlendModeTest.gltf"
    "BoxTexturedNonPowerOfTwo/glTF-Embedded/BoxTexturedNonPowerOfTwo.gltf"
    "NegativeScaleTest/glTF/NegativeScaleTest.gltf"
    "TriangleWithoutIndices/glTF/TriangleWithoutIndices.gltf"
    "SimpleSparseAccessor/glTF/SimpleSparseAccessor.gltf"
    "Cameras/glTF/Cameras.gltf"
    "MultipleScenes/glTF/MultipleScenes.gltf"
    "MultiUVTest/glTF/MultiUVTest.gltf"
    "VertexColorTest/glTF/VertexColorTest.gltf"
    "BoxVertexColors/glTF/BoxVertexColors.gltf"
    "Box With Spaces/glTF/Box With Spaces.gltf"
    "Duck/glTF/Duck.gltf|--no-ui"
    "Duck/glTF/Duck.gltf|--view-mode normals"
    "Duck/glTF/Duck.gltf|--view-mode tangents"
    "Duck/glTF/Duck.gltf|--view-mode wireframe"
    "NegativeScaleTest/glTF/NegativeScaleTest.gltf|--view-mode normals"
    "NegativeScaleTest/glTF/NegativeScaleTest.gltf|--view-mode tangents"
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
    output=$(timeout 20 "$binary" --exit-after-frames 200 "$models/$model" ${flags} 2>&1)
    status=$?
    problems=$(grep -E "Validation Error|SYNC-HAZARD" <<<"$output")
    if [[ $status -ne 0 || -n $problems ]]; then
        echo "FAIL $run: exit $status"
        [[ -n $problems ]] && head -5 <<<"$problems"
        failed=$((failed + 1))
    fi
done

echo "smoke: $((${#runs[@]} - failed))/${#runs[@]} passed"
[[ $failed -eq 0 ]]
