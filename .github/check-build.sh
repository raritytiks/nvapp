#!/bin/bash
# What the "Build and test" check does. Needs no NVIDIA card.
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-build-check}

group() { echo "::group::$1"; }
end() { echo "::endgroup::"; }

group "Build"
cmake -S . -B "$out" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$out" --target all uishots layertest cutouttest cudatest
test -f "$out/libVkLayer_nvapp32.so" # the layer for games with 32 bits
DESTDIR="$PWD/$out/package" cmake --install "$out"
end

group "Unit tests"
ctest --test-dir "$out" --output-on-failure
end

group "Unit tests with memory checks"
cmake -S . -B "$out/memory" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
cmake --build "$out/memory" --target unittest
# The tests start these. They cannot be built with memory checks, because the
# C++ library is linked into them.
cp "$out/nvapp-run" "$out"/*.so "$out/memory/"
QT_QPA_PLATFORM=offscreen ASAN_OPTIONS=detect_leaks=0 "$out/memory/unittest"
end

export HOME=$PWD/$out/home XDG_RUNTIME_DIR=$PWD/$out/run
mkdir -p "$HOME" "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"

group "Draw every page"
for theme in dark light; do
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software "$out/uishots" "$out/pages" $theme
done
end

# Mesa's software renderer stands in for the graphics card
group "Run the layer with a limit of 50 FPS"
mkdir -p "$out/layer.d"
cat > "$out/layer.d/nvapp.json" <<END
{"file_format_version": "1.2.1", "layer": {"name": "VK_LAYER_NVAPP_game_settings", "type": "GLOBAL",
 "library_path": "$PWD/$out/libVkLayer_nvapp.so", "api_version": "1.4.0", "implementation_version": "1",
 "description": "test", "disable_environment": {"DISABLE_NVAPP": "1"}}}
END
export VK_IMPLICIT_LAYER_PATH=$PWD/$out/layer.d NVAPP_LAYER_CONFIG=$PWD/$out/layer.conf
fps() {
    local text
    text=$(timeout 60 "$out/layertest" 200 1 2) || return
    echo "$text" >&2
    sed -n 's/^\([0-9]*\).* fps.*/\1/p' <<<"$text"
}
echo "without the layer:"
free=$(DISABLE_NVAPP=1 fps)
for mode in off on; do
    printf '[global]\nlow_latency=%s\nfps_limit=50\n' $mode > "$NVAPP_LAYER_CONFIG"
    echo "low latency $mode:"
    limited=$(fps)
    # A slow computer may stay below the limit, but nothing may go above it
    [ "$limited" -gt 0 ] && [ "$limited" -le 51 ] || { echo "::error::the limit of 50 FPS gave $limited"; exit 1; }
done
[ "$free" -gt 51 ] || echo "::warning::this computer is too slow to test the limit"
end
