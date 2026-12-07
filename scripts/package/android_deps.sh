#!/bin/sh
# Build Android arm64-v8a runtime dependencies (libSDL3.so and libssbu_glslang.so) using the Android NDK.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
NDK="${ANDROID_NDK:-$ROOT/deps/android-ndk}"
TOOLCHAIN="$NDK/build/cmake/android.toolchain.cmake"
API=29
ABI=arm64-v8a
CC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android${API}-clang"
CXX="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android${API}-clang++"
STRIP="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip"

SDL_SRC="$ROOT/deps/SDL3-src"
GLSL_SRC="$ROOT/deps/glslang-src"
OUT="$ROOT/deps/android"
JOBS=$(nproc 2>/dev/null || echo 8)

mkdir -p "$OUT/SDL3" "$OUT/build"

echo "=== Building SDL3 for Android ($ABI, android-$API) ==="
cmake -S "$SDL_SRC" -B "$OUT/build/sdl3" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
    -DANDROID_ABI="$ABI" \
    -DANDROID_PLATFORM="android-$API" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$OUT/SDL3" \
    -DSDL_SHARED=ON -DSDL_STATIC=OFF \
    -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF \
    -DSDL_VULKAN=ON
cmake --build "$OUT/build/sdl3" -j "$JOBS"
cmake --install "$OUT/build/sdl3"
cp -f "$OUT/SDL3/lib/libSDL3.so" "$OUT/libSDL3.so"

echo "=== Building glslang + libssbu_glslang.so for Android ($ABI, android-$API) ==="
cmake -S "$GLSL_SRC" -B "$OUT/build/glslang" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
    -DANDROID_ABI="$ABI" \
    -DANDROID_PLATFORM="android-$API" \
    -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_SHARED_LIBS=OFF \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DENABLE_OPT=OFF -DENABLE_HLSL=OFF -DENABLE_SPVREMAPPER=OFF \
    -DENABLE_GLSLANG_BINARIES=OFF -DGLSLANG_TESTS=OFF
cmake --build "$OUT/build/glslang" --target glslang SPIRV glslang-default-resource-limits -j "$JOBS"

"$CC" -c -fPIC -O2 -I"$GLSL_SRC" "$ROOT/runtime/vk_glslang_shim.c" -o "$OUT/build/glslang/vk_glslang_shim.o"
LIBS=$(find "$OUT/build/glslang" -name 'lib*.a' | tr '\n' ' ')
"$CXX" -shared -fPIC -O2 -Wl,-z,max-page-size=16384 \
    "$OUT/build/glslang/vk_glslang_shim.o" \
    -Wl,--start-group $LIBS -Wl,--end-group \
    -static-libstdc++ -lm -ldl -llog \
    -o "$OUT/libssbu_glslang.so"

"$STRIP" --strip-unneeded "$OUT/libSDL3.so" "$OUT/libssbu_glslang.so"
ls -lh "$OUT/libSDL3.so" "$OUT/libssbu_glslang.so"
echo "=== Android dependencies built successfully ==="
