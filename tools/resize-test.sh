#!/usr/bin/env bash
# Resizes the window a few times and checks every swapchain recreation (KDE Wayland, needs kdotool).
set -u

binary=${1:-./build/debug/nienna}
model=${2:-third_party/glTF-Sample-Assets/Models/Duck/glTF/Duck.gltf}
kdotool=${KDOTOOL:-$HOME/.cargo/bin/kdotool}
log=$(mktemp)

"$binary" "$model" --exit-after-frames 30000 >"$log" 2>&1 &
pid=$!

id=""
for _ in $(seq 1 50); do
    id=$("$kdotool" search --name "Vulkan \+ SDL3" 2>/dev/null | head -1)
    [[ -n $id ]] && break
    sleep 0.2
done

if [[ -z $id ]]; then
    echo "resize: window not found"
    kill "$pid" 2>/dev/null
    exit 1
fi

for size in "1024 768" "640 480" "1300 900" "900 500"; do
    sleep 0.7
    "$kdotool" windowsize "$id" $size
done

wait "$pid"
status=$?

# Expect startup, one redundant recreation at the startup size, and one per resize.
created=$(grep -c "swapchain extent" "$log")
mismatched=$(grep "swapchain extent" "$log" | grep -vE "extent: ([0-9]+x[0-9]+) \(framebuffer \1\)")
problems=$(grep -E "Validation Error|SYNC-HAZARD|Assert" "$log")
grep -qx "  - Synchronization" "$log" || problems+="${problems:+$'\n'}syncval not enabled"

echo "resize: exit $status, $created swapchain creations (expected 6)"
[[ -n $mismatched ]] && echo "extent differs from framebuffer:" && echo "$mismatched"
[[ -n $problems ]] && head -5 <<<"$problems"
rm -f "$log"
[[ $status -eq 0 && $created -eq 6 && -z $mismatched && -z $problems ]]
